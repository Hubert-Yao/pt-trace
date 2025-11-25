/*
 * test_ioctl_basic.c
 *
 * 测试目标：验证 PT LKM 的基本 IOCTL 接口功能
 *
 * 测试内容：
 * 1. 打开 /dev/pt_trace 设备文件
 * 2. 测试 PT_IOC_GET_SIZE 命令 - 获取 PT buffer 大小
 * 3. 验证返回的大小是否正确（应该是 4GB = 0x100000000）
 *
 * 注意：
 * - 此测试不需要启用 PT tracing
 * - 此测试不访问硬件 MSR，只测试设备驱动层
 * - 需要 root 权限运行（访问 /dev/pt_trace）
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
#include "../include/pt_ioctl.h"

#define DEVICE_PATH "/dev/pt_trace"
#define EXPECTED_SIZE (4ULL * 1024 * 1024 * 1024)  /* 4GB */

int main(void)
{
    int fd;
    uint64_t buffer_size;
    int ret;

    printf("=== PT LKM IOCTL Basic Test ===\n\n");

    /* 步骤 1: 打开设备文件 */
    printf("[1] Opening device: %s\n", DEVICE_PATH);
    fd = open(DEVICE_PATH, O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "    ✗ Failed to open device: %s\n", strerror(errno));
        fprintf(stderr, "    Hint: Make sure the module is loaded and you have root permission\n");
        return EXIT_FAILURE;
    }
    printf("    ✓ Device opened successfully (fd=%d)\n\n", fd);

    /* 步骤 2: 测试 PT_IOC_GET_SIZE - 获取 buffer 大小 */
    printf("[2] Testing PT_IOC_GET_SIZE...\n");
    ret = ioctl(fd, PT_IOC_GET_SIZE, &buffer_size);
    if (ret < 0) {
        fprintf(stderr, "    ✗ ioctl(PT_IOC_GET_SIZE) failed: %s\n", strerror(errno));
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    ✓ ioctl succeeded\n");
    printf("    Returned buffer size: 0x%llx (%llu bytes)\n",
           (unsigned long long)buffer_size,
           (unsigned long long)buffer_size);

    /* 步骤 3: 验证返回值 */
    printf("\n[3] Verifying buffer size...\n");
    printf("    Expected: 0x%llx (4GB)\n", (unsigned long long)EXPECTED_SIZE);
    printf("    Got:      0x%llx\n", (unsigned long long)buffer_size);

    if (buffer_size == EXPECTED_SIZE) {
        printf("    ✓ Buffer size matches expected value\n");
    } else {
        fprintf(stderr, "    ✗ Buffer size mismatch!\n");
        close(fd);
        return EXIT_FAILURE;
    }

    /* 清理 */
    close(fd);
    printf("\n=== All tests PASSED ===\n");
    return EXIT_SUCCESS;
}
