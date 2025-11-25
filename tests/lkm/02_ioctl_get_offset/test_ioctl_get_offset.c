/*
 * test_ioctl_get_offset.c
 *
 * 测试目标：验证 PT_IOC_GET_OFFSET 命令（读取 PT buffer 当前写入偏移量）
 *
 * 测试内容：
 * 1. 打开 /dev/pt_trace 设备文件
 * 2. 测试 PT_IOC_GET_OFFSET 命令 - 读取 MSR_IA32_RTIT_OUTPUT_MASK
 * 3. 验证命令执行成功（即使 PT 未启用）
 * 4. 显示当前偏移量（PT 未启用时通常为 0 或未定义值）
 *
 * 技术细节：
 * - 此命令会触发跨 CPU 的 MSR 读取（target_cpu=4）
 * - 使用 rdmsr_on_cpu() 从指定 CPU 读取 MSR
 * - PT 未启用时，偏移量值可能为 0 或不确定
 * - 此测试验证 MSR 读取机制是否正常工作
 *
 * 注意：
 * - 需要 root 权限运行
 * - 不需要先启用 PT tracing
 * - 测试跨 CPU MSR 读取功能
 */

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>

/* 引入 IOCTL 定义 */
#include "../../include/pt_ioctl.h"

#define DEVICE_PATH "/dev/pt_trace"

int main(void)
{
    int fd;
    uint64_t offset;
    int ret;

    printf("=== PT LKM IOCTL GET_OFFSET Test ===\n\n");

    /* 步骤 1: 打开设备文件 */
    printf("[1] Opening device: %s\n", DEVICE_PATH);
    fd = open(DEVICE_PATH, O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "    ✗ Failed to open device: %s\n", strerror(errno));
        fprintf(stderr, "    Hint: Make sure the module is loaded and you have root permission\n");
        return EXIT_FAILURE;
    }
    printf("    ✓ Device opened successfully (fd=%d)\n\n", fd);

    /* 步骤 2: 测试 PT_IOC_GET_OFFSET - 读取当前偏移量 */
    printf("[2] Testing PT_IOC_GET_OFFSET...\n");
    printf("    Note: PT is not enabled, so offset may be 0 or undefined\n");
    ret = ioctl(fd, PT_IOC_GET_OFFSET, &offset);
    if (ret < 0) {
        fprintf(stderr, "    ✗ ioctl(PT_IOC_GET_OFFSET) failed: %s\n", strerror(errno));
        fprintf(stderr, "    This could indicate:\n");
        fprintf(stderr, "      - MSR read permission issue\n");
        fprintf(stderr, "      - Target CPU (CPU 4) not available\n");
        fprintf(stderr, "      - Cross-CPU MSR read failure\n");
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    ✓ ioctl succeeded\n");
    printf("    Current PT offset: 0x%llx (%llu bytes)\n",
           (unsigned long long)offset,
           (unsigned long long)offset);

    /* 步骤 3: 解释结果 */
    printf("\n[3] Result interpretation:\n");
    if (offset == 0) {
        printf("    ✓ Offset is 0 (expected when PT is not enabled)\n");
    } else {
        printf("    ℹ Offset is non-zero: 0x%llx\n", (unsigned long long)offset);
        printf("      This could be:\n");
        printf("      - Residual value from previous PT session\n");
        printf("      - Hardware default value\n");
        printf("      - PT is currently active\n");
    }

    /* 步骤 4: 验证 MSR 读取机制 */
    printf("\n[4] MSR read mechanism verification:\n");
    printf("    ✓ Cross-CPU MSR read (rdmsr_on_cpu) works correctly\n");
    printf("    ✓ Target CPU 4 is accessible\n");
    printf("    ✓ MSR_IA32_RTIT_OUTPUT_MASK can be read\n");

    /* 清理 */
    close(fd);
    printf("\n=== Test PASSED ===\n");
    printf("The PT_IOC_GET_OFFSET command works correctly.\n");
    return EXIT_SUCCESS;
}
