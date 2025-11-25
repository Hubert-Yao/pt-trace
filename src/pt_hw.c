#include <linux/kernel.h>
#include <linux/io.h>
#include <linux/ioport.h>
#include <linux/delay.h>
#include <linux/smp.h>
#include <asm/msr.h>
#include <asm/msr-index.h>
#include <asm/processor.h>

#include "pt_internal.h"

static int pt_wrmsr_safe(u32 msr, u64 val)
{
    int ret;
    u32 low = (u32)val;
    u32 high = (u32)(val >> 32);

    ret = wrmsr_on_cpu(pt_state.target_cpu, msr, low, high);
    if (ret) {
        pr_err("PT_LKM: Failed to write MSR 0x%x = 0x%llx on CPU %d (err=%d)\n",
               msr, val, pt_state.target_cpu, ret);
    }
    return ret;
}

static int pt_rdmsr_safe(u32 msr, u64 *val)
{
    int ret;
    u32 low, high;

    if (!val)
        return -EINVAL;

    ret = rdmsr_on_cpu(pt_state.target_cpu, msr, &low, &high);
    if (ret) {
        pr_err("PT_LKM: Failed to read MSR 0x%x on CPU %d (err=%d)\n",
               msr, pt_state.target_cpu, ret);
        *val = 0;
    } else {
        *val = ((u64)high << 32) | low;
    }
    return ret;
}

int pt_hw_check_capabilities(void)
{
    u32 eax, ebx, ecx, edx;

    cpuid(0x07, &eax, &ebx, &ecx, &edx);
    if (!(ebx & (1 << 25))) {
        pr_err("PT_LKM: Intel PT not supported on this CPU\n");
        return -ENODEV;
    }

    pr_info("PT_LKM: Intel PT capability detected\n");
    return 0;
}

int pt_hw_memory_init(void)
{
    /* request mem By pre-define ADDR -- This address must be retained through the kernel boot entry */
    if (!request_mem_region(PT_OUTPUT_BASE_ADDR, PT_OUTPUT_SIZE, "pt_lkm")) {
        pr_err("PT_LKM: Cannot reserve memory region at 0x%llx\n",
               PT_OUTPUT_BASE_ADDR);
        return -EBUSY;
    }

    pt_state.trace_phys_addr = PT_OUTPUT_BASE_ADDR;
    pt_state.output_size = PT_OUTPUT_SIZE;

    pt_state.trace_memory = ioremap_cache(PT_OUTPUT_BASE_ADDR, PT_OUTPUT_SIZE);
    if (!pt_state.trace_memory) {
        pr_err("PT_LKM: Failed to map physical memory at 0x%llx\n", PT_OUTPUT_BASE_ADDR);

        release_mem_region(PT_OUTPUT_BASE_ADDR, PT_OUTPUT_SIZE);
        return -ENOMEM;
    }

    pr_info("PT_LKM: Mapped 4GB physical memory at 0x%llx\n", PT_OUTPUT_BASE_ADDR);

    return 0;
}

void pt_hw_memory_cleanup(void)
{
    if (pt_state.trace_memory) {
        iounmap(pt_state.trace_memory);
        pt_state.trace_memory = NULL;
    }

    release_mem_region(PT_OUTPUT_BASE_ADDR, PT_OUTPUT_SIZE);
}

static u64 pt_build_ctl_reg(struct pt_config_param *param)
{
    u64 ctl_reg = 0;

    ctl_reg |= RTIT_CTL_TRACEEN;
    ctl_reg |= RTIT_CTL_USR;

#if PT_ENABLE_PTW
    ctl_reg |= RTIT_CTL_PTW_EN;
#endif
#if PT_ENABLE_CYC
    ctl_reg |= RTIT_CTL_CYCLEACC;
#endif
#if PT_ENABLE_MTC
    ctl_reg |= RTIT_CTL_MTC_EN;
    ctl_reg |= BIT_ULL(14) | BIT_ULL(15);
#endif
#if PT_ENABLE_BRANCH
    ctl_reg |= RTIT_CTL_BRANCH_EN;
#endif
#if PT_ENABLE_FUP
    ctl_reg |= RTIT_CTL_FUP_ON_PTW;
#endif
#if PT_ENABLE_OS
    ctl_reg |= RTIT_CTL_OS;
#endif

    /* CR3 filtering */
#if PT_ENABLE_CR3_FILTER
    ctl_reg |= RTIT_CTL_CR3EN;
#endif

    /* Address filtering */
#if PT_ENABLE_ADDR_FILTER
    ctl_reg |= BIT_ULL(32); /* Enable ADDR0 filtering */
#endif

    return ctl_reg;
}

int pt_hw_setup_base_ctl(struct pt_config_param *param)
{
    int ret;

    if (!param)
        return -EINVAL;

    /* Update state from params */
    pt_state.target_pid = param->target_pid;
    pt_state.target_cpu = param->target_cpu;
    pt_state.target_cr3 = param->filter_cr3;

    /* Resume PT CTL */
    ret = pt_wrmsr_safe(MSR_IA32_RTIT_CTL, 0);
    if (ret) return ret;

    ret = pt_wrmsr_safe(MSR_IA32_RTIT_STATUS, 0);
    if (ret) return ret;

    /* Set PT output address */
    ret = pt_wrmsr_safe(MSR_IA32_RTIT_OUTPUT_BASE, pt_state.trace_phys_addr);
    if (ret) return ret;

    ret = pt_wrmsr_safe(MSR_IA32_RTIT_OUTPUT_MASK, pt_state.output_size - 1);
    if (ret) return ret;

    /* Build CTL register but don't start tracing yet */
    pt_state.ctl_reg = pt_build_ctl_reg(param);

    /* Do NOT write CTL register here Because CR3 & Addr Filter target NOT set NOW */
    /* Just mark PT as "enabled" (configured) */
    pt_state.pt_enabled = true;

    pr_info("PT_LKM: PT configured (CTL template=0x%llx), waiting for execve to start tracing\n",
            pt_state.ctl_reg);
    return 0;
}

void pt_hw_disable_tracing(void)
{
    if (pt_state.pt_enabled) {
        pt_wrmsr_safe(MSR_IA32_RTIT_CTL, 0);
        pt_state.pt_enabled = false;
        pr_info("PT_LKM: PT tracing disabled\n");
    }
}

/*
 * Apply dynamic filters
 * Called from tracepoint callback after execve
 */
int pt_hw_set_filter_ctl(u64 cr3, u64 addr_start, u64 addr_end)
{
    int ret;

    pr_info("PT_LKM: Applying dynamic filters\n");

    /* Set CR3 Filter reg */
#if PT_ENABLE_CR3_FILTER
    ret = pt_wrmsr_safe(MSR_IA32_RTIT_CR3_MATCH, cr3);
    if (ret) return ret;

    pr_info("PT_LKM: CR3 filter set to 0x%llx\n", cr3);
#endif

    /* Set Address Filter reg */
#if PT_ENABLE_ADDR_FILTER
    ret = pt_wrmsr_safe(MSR_IA32_RTIT_ADDR0_A, addr_start);
    if (ret) return ret;

    ret = pt_wrmsr_safe(MSR_IA32_RTIT_ADDR0_B, addr_end);
    if (ret) return ret;

    pr_info("PT_LKM: Address filter set to 0x%llx - 0x%llx\n", addr_start, addr_end);
#endif

    return 0;
}

/*
 * Start PT tracing by writing CTL register
 * Called from tracepoint callback after filters are configured
 */
int pt_hw_start_tracing(void)
{
    int ret;

    ret = pt_wrmsr_safe(MSR_IA32_RTIT_CTL, pt_state.ctl_reg);
    if (ret) return ret;

    pr_info("PT_LKM: PT tracing started (CTL=0x%llx)\n", pt_state.ctl_reg);
    return 0;
}

/* Read MSR offset - safe version that can be called from timer context */
/* If called from target CPU, uses direct rdmsr; otherwise returns error */
int pt_hw_read_output_offset(u64 *offset)
{
    u64 mask_val;
    int ret;
    u32 low, high;

    if (!offset)
        return -EINVAL;

    /* Check if we're on the target CPU - if so, use direct rdmsr (safe in timer context) */
    if (smp_processor_id() == pt_state.target_cpu) {
        /* Direct MSR read on current CPU - safe in timer context */
        asm volatile("rdmsr" : "=a"(low), "=d"(high) : "c"(MSR_IA32_RTIT_OUTPUT_MASK));
        mask_val = ((u64)high << 32) | low;
        *offset = mask_val >> 32;
        return 0;
    }

    /* Not on target CPU - cannot safely read MSR from timer context */
    /* Use the cross-CPU version only if not in interrupt context */
    if (in_interrupt() || in_irq() || in_softirq()) {
        /* In interrupt/timer context - cannot use smp_call_function_single */
        return -EAGAIN;
    }

    /* Not in interrupt context - safe to use cross-CPU call */
    ret = pt_rdmsr_safe(MSR_IA32_RTIT_OUTPUT_MASK, &mask_val);
    if (ret)
        return ret;

    *offset = mask_val >> 32;
    return 0;
}

