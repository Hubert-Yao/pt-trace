#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/mm.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mutex.h>

#include "pt_internal.h"
#include "pt_ioctl.h"

#define DEVICE_NAME "pt_trace"
#define CLASS_NAME  "pt_trace_class"

static int pt_open(struct inode *inode, struct file *file)
{
    /* Only allow one process to open the device at a time for simplicity */
    if (!mutex_trylock(&pt_state.lock)) {
        return -EBUSY;
    }
    mutex_unlock(&pt_state.lock);

    pr_info("PT_LKM: Device opened\n");
    return 0;
}

static int pt_release(struct inode *inode, struct file *file)
{
    mutex_lock(&pt_state.lock);

    /* Automatically disable tracing if process exits without disabling */
    if (pt_state.pt_enabled) {
        pr_info("PT_LKM: Process closed device while tracing enabled. Disabling...\n");
        pt_hw_disable_tracing();
        /* Cancel any pending work and force unregister */
        pt_tracepoint_unregister();
    }

    mutex_unlock(&pt_state.lock);
    pr_info("PT_LKM: Device closed\n");
    return 0;
}

static int pt_mmap(struct file *file, struct vm_area_struct *vma)
{
    unsigned long size = vma->vm_end - vma->vm_start;
    unsigned long phys_addr = pt_state.trace_phys_addr;

    if (size > pt_state.output_size) {
        pr_warn("PT_LKM: mmap size %lu > buffer size %llu\n", size, pt_state.output_size);
        return -EINVAL;
    }

    /* Remap physical memory to user space */
    /* Note: trace_phys_addr must be page aligned */
    if (remap_pfn_range(vma, vma->vm_start,
                        phys_addr >> PAGE_SHIFT,
                        size, vma->vm_page_prot)) {
        pr_err("PT_LKM: Remap pfn range failed\n");
        return -EAGAIN;
    }

    pr_info("PT_LKM: Mapped physical memory 0x%lx to user space\n", phys_addr);
    return 0;
}

static long pt_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
    int ret = 0;
    struct pt_config_param param;
    u64 offset;

    mutex_lock(&pt_state.lock);

    switch (cmd) {
    case PT_IOC_ENABLE:
        if (pt_state.pt_enabled) {
            ret = -EBUSY;
            break;
        }

        if (copy_from_user(&param, (struct pt_config_param *)arg, sizeof(param))) {
            ret = -EFAULT;
            break;
        }

        /* Configure PT hardware base ctl registers */
        ret = pt_hw_setup_base_ctl(&param);
        if (ret) {
            break;
        }

        /* Register tracepoint to catch CR3 and Addr Filter target and boost PT */
        ret = pt_tracepoint_register();

        if (ret) {
            pr_err("PT_LKM: Failed to register tracepoint, disabling PT\n");
            pt_hw_disable_tracing();
        }
        break;

    case PT_IOC_DISABLE:
        if (!pt_state.pt_enabled) {
            ret = -EINVAL; /* Already disabled */
            break;
        }
        pt_hw_disable_tracing();
        /* Cancel workqueue and cleanup tracepoint */
        pt_tracepoint_unregister();
        break;

    case PT_IOC_GET_OFFSET:
        /* This might need to run on target CPU to be accurate,
           but reading from here gives us a best-effort snapshot */
        ret = pt_hw_read_output_offset(&offset);
        if (ret == 0) {
            if (copy_to_user((u64 *)arg, &offset, sizeof(offset))) {
                ret = -EFAULT;
            }
        }
        break;

    case PT_IOC_GET_SIZE:
        if (copy_to_user((u64 *)arg, &pt_state.output_size, sizeof(u64))) {
            ret = -EFAULT;
        }
        break;

    default:
        ret = -ENOTTY;
    }

    mutex_unlock(&pt_state.lock);
    return ret;
}

static struct file_operations fops = {
    .owner = THIS_MODULE,
    .open = pt_open,
    .release = pt_release,
    .mmap = pt_mmap,
    .unlocked_ioctl = pt_ioctl,
};

int pt_device_init(void)
{
    int ret;
    struct device *dev_ret;

    /* Request dynamic allocation of major number */
    ret = alloc_chrdev_region(&pt_state.dev_num, 0, 1, DEVICE_NAME);
    if (ret < 0) {
        pr_err("PT_LKM: Failed to allocate char device region\n");
        return ret;
    }

    /* Create class */
    pt_state.class = class_create(CLASS_NAME);
    if (IS_ERR(pt_state.class)) {
        unregister_chrdev_region(pt_state.dev_num, 1);
        return PTR_ERR(pt_state.class);
    }

    /* Create device */
    cdev_init(&pt_state.cdev, &fops);
    ret = cdev_add(&pt_state.cdev, pt_state.dev_num, 1);
    if (ret < 0) {
        class_destroy(pt_state.class);
        unregister_chrdev_region(pt_state.dev_num, 1);
        return ret;
    }

    dev_ret = device_create(pt_state.class, NULL, pt_state.dev_num, NULL, DEVICE_NAME);
    if (IS_ERR(dev_ret)) {
        cdev_del(&pt_state.cdev);
        class_destroy(pt_state.class);
        unregister_chrdev_region(pt_state.dev_num, 1);
        return PTR_ERR(dev_ret);
    }

    mutex_init(&pt_state.lock);
    pr_info("PT_LKM: Device registered: /dev/%s (Major: %d)\n",
            DEVICE_NAME, MAJOR(pt_state.dev_num));
    return 0;
}

void pt_device_cleanup(void)
{
    device_destroy(pt_state.class, pt_state.dev_num);
    cdev_del(&pt_state.cdev);
    class_destroy(pt_state.class);
    unregister_chrdev_region(pt_state.dev_num, 1);
    pr_info("PT_LKM: Device unregistered\n");
}

