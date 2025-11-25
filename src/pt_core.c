#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/init.h>

#include "pt_internal.h"

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Hubert-Yao@NJU");
MODULE_DESCRIPTION("PT-Trace - Intel Processor Trace Kernel Module");
MODULE_VERSION("1.0");

/* Global state instance */
struct pt_lkm_state pt_state;

static int __init pt_core_init(void)
{
    int ret = 0;

    pr_info("PT_LKM: Initializing PT-Trace v1.0\n");

    memset(&pt_state, 0, sizeof(pt_state));

    /* Check HW capability */
    ret = pt_hw_check_capabilities();
    if (ret)
        return ret;

    /* Allocate physical memory for PT output (early, to ensure contiguous) */
    ret = pt_hw_memory_init();
    if (ret)
        return ret;

    /* Register char device */
    ret = pt_device_init();
    if (ret) {
        pt_hw_memory_cleanup();
        return ret;
    }

    pr_info("PT_LKM: Module loaded successfully. Ready for user space control.\n");
    return 0;
}

static void __exit pt_core_exit(void)
{
    pr_info("PT_LKM: Cleaning up module\n");

    pt_device_cleanup();
    pt_hw_memory_cleanup();
}

module_init(pt_core_init);
module_exit(pt_core_exit);
