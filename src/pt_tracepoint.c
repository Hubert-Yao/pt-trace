/*
 * pt_tracepoint.c - Intel PT Dynamic Filter via Tracepoint
 *
 * Uses sched_process_exec tracepoint to detect target process execve
 * and dynamically configure PT filters based on the new address space.
 */

#include <linux/kernel.h>
#include <linux/tracepoint.h>
#include <linux/sched.h>
#include <linux/mm.h>
#include <linux/binfmts.h>
#include <linux/mm_types.h>
#include <linux/maple_tree.h>
#include <linux/workqueue.h>

#include "pt_internal.h"

/* Tracepoint function pointer */
static struct tracepoint *tp_sched_process_exec = NULL;

/* Work structure for deferred unregister */
static struct work_struct unregister_work;

/* Forward declaration */
static void pt_exec_probe(void *data, struct task_struct *task,
                          pid_t old_pid, struct linux_binprm *bprm);

/*
 * Work function: unregister tracepoint in safe context
 */
static void unregister_work_func(struct work_struct *work)
{
    if (tp_sched_process_exec) {
        tracepoint_probe_unregister(tp_sched_process_exec, pt_exec_probe, NULL);
        tp_sched_process_exec = NULL;
        pr_info("PT_LKM: Tracepoint unregistered via workqueue\n");
    }
}


/*
 * Tracepoint callback: called when any process completes execve
 */
static void pt_exec_probe(void *data, struct task_struct *task,
                          pid_t old_pid, struct linux_binprm *bprm)
{
    u64 cr3;
    u64 code_start, code_end;
    struct mm_struct *mm;
    struct vm_area_struct *vma;
    struct file *exe_file;
    char *path_buf = NULL;
    char *path = NULL;
    int ret;

    /* Only process our target PID */
    if (task->pid != pt_state.target_pid) {
        return;
    }

    pr_info("PT_LKM: [Tracepoint] Caught execve for target PID %d (%s)\n",
            task->pid, bprm->filename);

    /* 1. Get new CR3 (page table physical address) */
    mm = task->mm;
    if (!mm) {
        pr_err("PT_LKM: [Tracepoint] task->mm is NULL!\n");
        return;
    }

    cr3 = __pa(mm->pgd);
    pr_info("PT_LKM: [Tracepoint] New CR3 = 0x%llx\n", cr3);

    /* 2. Scan mm for executable segments using VMA iterator */
    exe_file = bprm->file; /* Main binary file being exec'd */
    code_start = ULONG_MAX;
    code_end = 0;

    /*
     * Use mmap_read_lock instead of trylock:
     * - exec tracepoint is in process context with shallow stack
     * - trylock failure would cause sporadic PT startup failures
     */
    mmap_read_lock(mm);

    /* Allocate path buffer once for all iterations */
    path_buf = kmalloc(PATH_MAX, GFP_KERNEL);

    /*
     * Iterate over all VMAs using VMA iterator.
     * Note: VMA_ITERATOR is a macro that declares a variable, so we need a new
     * scope block to comply with C89 variable declaration rules (all declarations
     * must be at the beginning of a block).
     */
    {
        VMA_ITERATOR(vmi, mm, 0);
        for_each_vma(vmi, vma) {
        /*
         * Find executable-only segments from the main binary:
         * - VM_EXEC: executable
         * - !VM_WRITE: not writable (exclude W+X segments like JIT areas)
         * - vm_file matches exe_file: from main binary (not libc/ld.so)
         */
        if ((vma->vm_flags & VM_EXEC) &&
            !(vma->vm_flags & VM_WRITE) &&
            vma->vm_file) {
            /* Match by file pointer - more reliable than path string matching */
            if (vma->vm_file == exe_file) {
                /* Update code range */
                if (vma->vm_start < code_start)
                    code_start = vma->vm_start;
                if (vma->vm_end > code_end)
                    code_end = vma->vm_end;

                /* Debug: print segment info with path */
                if (path_buf) {
                    path = d_path(&vma->vm_file->f_path, path_buf, PATH_MAX);
                    if (!IS_ERR(path)) {
                        pr_info("PT_LKM: [Tracepoint] Found code segment: 0x%lx-0x%lx (%s)\n",
                                vma->vm_start, vma->vm_end, path);
                    }
                }
            }
        }
        }
    }

    mmap_read_unlock(mm);

    /* Cleanup path buffer */
    if (path_buf)
        kfree(path_buf);

    /* Check if we found any executable segments */
    if (code_start == ULONG_MAX) {
        pr_err("PT_LKM: [Tracepoint] No executable segments found for main binary\n");
        return;
    }

    pr_info("PT_LKM: [Tracepoint] Code range: 0x%llx - 0x%llx (size: %llu KB)\n",
            code_start, code_end, (code_end - code_start) / 1024);

    /* 3. Apply filters */
    ret = pt_hw_set_filter_ctl(cr3, code_start, code_end);
    if (ret) {
        pr_err("PT_LKM: [Tracepoint] Failed to Apply Filters: %d\n", ret);
        return;
    }

    /* 4. Start PT Tracing */
    ret = pt_hw_start_tracing();
    if (ret) {
        pr_err("PT_LKM: [Tracepoint] Failed to start PT tracing: %d\n", ret);
        return;
    }

    pr_info("PT_LKM: [Tracepoint] PT tracing started successfully\n");

    /* 5. Schedule deferred unregister via workqueue (safe context) */
    schedule_work(&unregister_work);
    pr_info("PT_LKM: [Tracepoint] Scheduled deferred unregister\n");
}

/*
 * Tracepoint lookup callback
 */
static void tp_lookup_callback(struct tracepoint *tp, void *priv)
{
    if (!strcmp(tp->name, "sched_process_exec")) {
        tp_sched_process_exec = tp;
    }
}

/*
 * Register sched_process_exec tracepoint
 */
int pt_tracepoint_register(void)
{
    int ret;

    pr_info("PT_LKM: Registering tracepoint for PID %d\n", pt_state.target_pid);

    /* Initialize work struct for deferred unregister */
    INIT_WORK(&unregister_work, unregister_work_func);

    /* Lookup tracepoint by iterating all kernel tracepoints */
    for_each_kernel_tracepoint(tp_lookup_callback, NULL);

    if (!tp_sched_process_exec) {
        pr_err("PT_LKM: Failed to find tracepoint 'sched_process_exec'\n");
        return -ENOENT;
    }

    /* Register probe */
    ret = tracepoint_probe_register(tp_sched_process_exec, pt_exec_probe, NULL);
    if (ret) {
        pr_err("PT_LKM: Failed to register tracepoint probe: %d\n", ret);
        return ret;
    }

    pr_info("PT_LKM: Tracepoint registered successfully\n");
    return 0;
}

/*
 * Force unregister tracepoint (cleanup)
 * Called when PT is disabled or device is closed
 */
void pt_tracepoint_unregister(void)
{
    /* Cancel any pending work (will wait until work completes if running) */
    cancel_work_sync(&unregister_work);

    /* Force unregister if still registered */
    if (tp_sched_process_exec) {
        tracepoint_probe_unregister(tp_sched_process_exec, pt_exec_probe, NULL);
        tp_sched_process_exec = NULL;
        pr_info("PT_LKM: Tracepoint force unregistered\n");
    }
}
