#ifndef PT_INTERNAL_H
#define PT_INTERNAL_H

#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/fs.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/sched.h>

#include "pt_config.h"
#include "pt_ioctl.h"

struct pt_lkm_state {
    /* Hardware Resources */
    void __iomem *trace_memory;   /* PT Output buffer (physically contiguous) */
    unsigned long trace_phys_addr; /* Physical address for configuration */
    u64 output_size;              /* Size of the hardware buffer */

    /* PT Status */
    bool pt_enabled;
    u64 ctl_reg;                /* MSR_IA32_RTIT_CTL */

    /* Target Info */
    int target_pid;
    int target_cpu;
    u64 target_cr3;

    /* Device Management */
    dev_t dev_num;
    struct cdev cdev;
    struct class *class;
    struct device *device;
    struct mutex lock;            /* Protects state changes */
};

extern struct pt_lkm_state pt_state;

/* Hardware functions (pt_hw.c) */
int pt_hw_check_capabilities(void);
int pt_hw_memory_init(void);
void pt_hw_memory_cleanup(void);
int pt_hw_setup_base_ctl(struct pt_config_param *param);
void pt_hw_disable_tracing(void);
int pt_hw_read_output_offset(u64 *offset);
int pt_hw_set_filter_ctl(u64 cr3, u64 addr_start, u64 addr_end);
int pt_hw_start_tracing(void);

/* Device functions (pt_device.c) */
int pt_device_init(void);
void pt_device_cleanup(void);

/* Tracepoint functions (pt_tracepoint.c) */
int pt_tracepoint_register(void);
void pt_tracepoint_unregister(void);

#endif /* PT_INTERNAL_H */
