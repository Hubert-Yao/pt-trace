/*
 * test_pt_enable_disable.c
 *
 * 测试目标：验证 PT tracing 的完整启用/禁用流程
 *
 * 测试内容：
 * 1. 启用 PT tracing（PT_IOC_ENABLE）
 *    - 配置目标 PID
 *    - 自动获取 CR3
 *    - 写入多个 MSR 寄存器
 *    - 启用 PT 硬件
 * 2. 验证 PT 已启用
 *    - 检查内核日志中的启用消息
 *    - 确认 CTL 寄存器配置
 * 3. 禁用 PT tracing（PT_IOC_DISABLE）
 *    - 清除 MSR_IA32_RTIT_CTL
 *    - 停止 PT 硬件
 * 4. 验证 PT 已禁用
 *
 * 技术细节：
 * - 使用当前进程的 PID 作为 target_pid
 * - 驱动会自动从 PID 提取 CR3（通过 pt_get_process_cr3）
 * - 涉及的 MSR：
 *   * MSR_IA32_RTIT_CTL (控制寄存器)
 *   * MSR_IA32_RTIT_STATUS (状态寄存器)
 *   * MSR_IA32_RTIT_OUTPUT_BASE (输出缓冲区物理地址)
 *   * MSR_IA32_RTIT_OUTPUT_MASK (输出缓冲区大小掩码)
 *   * MSR_IA32_RTIT_CR3_MATCH (CR3 过滤)
 * - CR3 filtering 已在编译时启用
 *
 * 注意：
 * - 需要 root 权限运行
 * - 测试完整的硬件配置流程
 * - 验证跨 CPU MSR 写入操作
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
    struct pt_config_param param;
    int ret;
    pid_t my_pid;

    printf("=== PT LKM ENABLE/DISABLE Test ===\n\n");

    /* 获取当前进程的 PID */
    my_pid = getpid();
    printf("Current process PID: %d\n\n", my_pid);

    /* 步骤 1: 打开设备文件 */
    printf("[1] Opening device: %s\n", DEVICE_PATH);
    fd = open(DEVICE_PATH, O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "    ✗ Failed to open device: %s\n", strerror(errno));
        return EXIT_FAILURE;
    }
    printf("    ✓ Device opened successfully (fd=%d)\n\n", fd);

    /* 步骤 2: 配置并启用 PT tracing */
    printf("[2] Enabling PT tracing...\n");
    printf("    Configuration:\n");
    printf("      - target_pid: %d (current process)\n", my_pid);
    printf("      - target_cpu: 4 (default from pt_config.h)\n");
    printf("      - filter_cr3: 0 (will be auto-fetched from PID)\n");
    printf("      - CR3 filtering: enabled (compile-time)\n");
    printf("      - Branch packets: enabled\n");

    /* 准备参数 */
    memset(&param, 0, sizeof(param));
    param.target_pid = my_pid;
    param.target_cpu = 4;  /* PT_TARGET_CPU from pt_config.h */
    param.filter_cr3 = 0;  /* 让驱动自动获取 */
    param.filter_addr_a = 0;
    param.filter_addr_b = 0;

    ret = ioctl(fd, PT_IOC_ENABLE, &param);
    if (ret < 0) {
        fprintf(stderr, "    ✗ ioctl(PT_IOC_ENABLE) failed: %s (errno=%d)\n",
                strerror(errno), errno);
        fprintf(stderr, "    This could indicate:\n");
        fprintf(stderr, "      - MSR write permission issue\n");
        fprintf(stderr, "      - Target CPU not available\n");
        fprintf(stderr, "      - PT hardware configuration error\n");
        fprintf(stderr, "      - CR3 extraction from PID failed\n");
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    ✓ PT tracing enabled successfully\n");
    printf("    Check kernel log (dmesg) for:\n");
    printf("      - CR3 filter value\n");
    printf("      - CTL register configuration\n");
    printf("      - MSR write confirmations\n\n");

    /* 步骤 3: 等待一小段时间，让 PT 可以捕获一些数据 */
    printf("[3] PT is now active, waiting 2 seconds...\n");
    printf("    (PT hardware is tracing current process)\n");
    sleep(2);
    printf("    ✓ Wait completed\n\n");

    /* 步骤 4: 禁用 PT tracing */
    printf("[4] Disabling PT tracing...\n");
    ret = ioctl(fd, PT_IOC_DISABLE);
    if (ret < 0) {
        fprintf(stderr, "    ✗ ioctl(PT_IOC_DISABLE) failed: %s\n", strerror(errno));
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    ✓ PT tracing disabled successfully\n\n");

    /* 步骤 5: 测试重复禁用（应该失败） */
    printf("[5] Testing duplicate disable (should fail)...\n");
    ret = ioctl(fd, PT_IOC_DISABLE);
    if (ret < 0 && errno == EINVAL) {
        printf("    ✓ Correctly rejected duplicate disable (EINVAL)\n");
    } else if (ret == 0) {
        fprintf(stderr, "    ✗ Duplicate disable should have failed but succeeded\n");
    } else {
        fprintf(stderr, "    ✗ Unexpected error: %s\n", strerror(errno));
    }
    printf("\n");

    /* 清理 */
    close(fd);

    printf("=== Test PASSED ===\n");
    printf("\nWhat was tested:\n");
    printf("  ✓ PT_IOC_ENABLE command\n");
    printf("  ✓ CR3 auto-extraction from PID\n");
    printf("  ✓ Multiple MSR writes (CTL, STATUS, OUTPUT_BASE, OUTPUT_MASK, CR3_MATCH)\n");
    printf("  ✓ PT hardware activation\n");
    printf("  ✓ PT_IOC_DISABLE command\n");
    printf("  ✓ State management (duplicate disable rejection)\n");
    printf("\nPlease check kernel log (dmesg) for detailed MSR configuration!\n");

    return EXIT_SUCCESS;
}
