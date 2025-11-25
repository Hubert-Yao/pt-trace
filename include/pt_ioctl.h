#ifndef PT_IOCTL_H
#define PT_IOCTL_H

#include <linux/ioctl.h>
#include <linux/types.h>

#define PT_IOC_MAGIC 'p'

/* Configuration structure passed from user space */
struct pt_config_param {
    int target_pid;
    int target_cpu;
    __u64 filter_cr3;      /* 0 to disable CR3 filtering */
    __u64 filter_addr_a;   /* 0 to disable address filtering */
    __u64 filter_addr_b;
};

/* Commands */
#define PT_IOC_ENABLE      _IOW(PT_IOC_MAGIC, 1, struct pt_config_param)
#define PT_IOC_DISABLE     _IO(PT_IOC_MAGIC, 2)
#define PT_IOC_GET_OFFSET  _IOR(PT_IOC_MAGIC, 3, __u64)
#define PT_IOC_GET_SIZE    _IOR(PT_IOC_MAGIC, 4, __u64)

#endif /* PT_IOCTL_H */

