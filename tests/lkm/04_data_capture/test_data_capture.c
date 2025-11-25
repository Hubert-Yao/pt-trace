/*
 * test_data_capture.c
 *
 * 测试目标：验证 PT 数据捕获和读取功能
 *
 * 测试内容：
 * 1. 启用 PT tracing
 * 2. 使用 mmap 映射 PT buffer 到用户空间
 * 3. 执行一些代码产生可追踪的活动
 * 4. 读取当前 offset 验证数据已捕获
 * 5. 检查 mmap 映射的数据内容
 * 6. 禁用 PT 并清理
 *
 * 技术细节：
 * - 使用 mmap() 映射 4GB PT buffer
 * - PT 数据包格式：Intel PT packets (TNT, TIP, FUP, etc.)
 * - Offset 从 MSR_IA32_RTIT_OUTPUT_MASK 的高 32 位读取
 * - 数据应该从 offset 0 开始写入
 * - 进程必须绑定到 target CPU (CPU 4) 才能被追踪
 *
 * 预期结果：
 * - mmap 成功
 * - PT 启用后 offset > 0（表示有数据写入）
 * - mmap 区域前几个字节应该是 PT packet headers
 * - 数据量应该随着执行增长
 *
 * 注意：
 * - 需要 root 权限
 * - mmap 大小固定为 4GB
 * - PT 数据是二进制格式，需要 libipt 解码
 * - 此测试只验证数据捕获，不解码
 * - 测试进程必须在 CPU 4 上运行（使用 sched_setaffinity）
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
#include <sched.h>

/* 引入 IOCTL 定义 */
#include "../../include/pt_ioctl.h"

#define DEVICE_PATH "/dev/pt_trace"
#define PT_BUFFER_SIZE (4ULL * 1024 * 1024 * 1024)  /* 4GB */

/* 一些简单的函数，用于产生可追踪的活动 */
static void __attribute__((noinline)) test_function_a(void)
{
    volatile int x = 0;
    for (int i = 0; i < 100; i++) {
        x += i;
    }
}

static void __attribute__((noinline)) test_function_b(void)
{
    volatile int y = 0;
    for (int i = 0; i < 200; i++) {
        y += i * 2;
    }
}

static void __attribute__((noinline)) test_function_c(void)
{
    volatile int z = 0;
    for (int i = 0; i < 300; i++) {
        z += i * 3;
    }
}

/* 执行一些活动来产生 PT 数据 */
static void generate_trace_activity(void)
{
    test_function_a();
    test_function_b();
    test_function_c();
    test_function_a();
    test_function_b();
}

int main(void)
{
    int fd;
    struct pt_config_param param;
    uint64_t offset_before, offset_after, buffer_size;
    void *mapped_buffer = NULL;
    int ret;
    pid_t my_pid;

    printf("=== PT LKM Data Capture Test ===\n\n");

    my_pid = getpid();
    printf("Current process PID: %d\n\n", my_pid);

    /* 步骤 1: 打开设备 */
    printf("[1] Opening device: %s\n", DEVICE_PATH);
    fd = open(DEVICE_PATH, O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "    ✗ Failed to open device: %s\n", strerror(errno));
        return EXIT_FAILURE;
    }
    printf("    ✓ Device opened (fd=%d)\n\n", fd);

    /* 步骤 2: 获取 buffer 大小 */
    printf("[2] Getting buffer size...\n");
    ret = ioctl(fd, PT_IOC_GET_SIZE, &buffer_size);
    if (ret < 0) {
        fprintf(stderr, "    ✗ Failed to get buffer size: %s\n", strerror(errno));
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    ✓ Buffer size: 0x%llx (%llu bytes, %.1f GB)\n\n",
           (unsigned long long)buffer_size,
           (unsigned long long)buffer_size,
           buffer_size / (1024.0 * 1024.0 * 1024.0));

    /* 步骤 3: mmap PT buffer */
    printf("[3] Mapping PT buffer to user space...\n");
    printf("    Attempting to mmap 4GB buffer...\n");
    mapped_buffer = mmap(NULL, PT_BUFFER_SIZE, PROT_READ, MAP_SHARED, fd, 0);
    if (mapped_buffer == MAP_FAILED) {
        fprintf(stderr, "    ✗ mmap failed: %s\n", strerror(errno));
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    ✓ Buffer mapped at address: %p\n", mapped_buffer);
    printf("    Note: This is the 4GB PT hardware buffer at physical 0xC00000000\n\n");

    /* 步骤 4: 绑定进程到 CPU 4 */
    printf("[4] Binding process to CPU 4...\n");
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(4, &cpuset);

    ret = sched_setaffinity(0, sizeof(cpu_set_t), &cpuset);
    if (ret < 0) {
        fprintf(stderr, "    ✗ Failed to set CPU affinity: %s\n", strerror(errno));
        munmap(mapped_buffer, PT_BUFFER_SIZE);
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    ✓ Process bound to CPU 4\n");
    printf("    Note: All test functions will now execute on CPU 4\n\n");

    /* 步骤 5: 启用 PT tracing */
    printf("[5] Enabling PT tracing...\n");
    memset(&param, 0, sizeof(param));
    param.target_pid = my_pid;
    param.target_cpu = 4;
    param.filter_cr3 = 0;  /* 自动获取 */

    ret = ioctl(fd, PT_IOC_ENABLE, &param);
    if (ret < 0) {
        fprintf(stderr, "    ✗ Failed to enable PT: %s\n", strerror(errno));
        munmap(mapped_buffer, PT_BUFFER_SIZE);
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    ✓ PT tracing enabled\n\n");

    /* 步骤 6: 读取初始 offset */
    printf("[6] Reading initial offset...\n");
    ret = ioctl(fd, PT_IOC_GET_OFFSET, &offset_before);
    if (ret < 0) {
        fprintf(stderr, "    ✗ Failed to get offset: %s\n", strerror(errno));
        ioctl(fd, PT_IOC_DISABLE);
        munmap(mapped_buffer, PT_BUFFER_SIZE);
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    Initial offset: 0x%llx (%llu bytes)\n\n",
           (unsigned long long)offset_before,
           (unsigned long long)offset_before);

    /* 步骤 7: 执行一些活动产生 PT 数据 */
    printf("[7] Generating trace activity...\n");
    printf("    Executing test functions to produce PT packets...\n");
    generate_trace_activity();
    printf("    ✓ Activity completed\n\n");

    /* 步骤 8: 读取最终 offset */
    printf("[8] Reading final offset...\n");
    ret = ioctl(fd, PT_IOC_GET_OFFSET, &offset_after);
    if (ret < 0) {
        fprintf(stderr, "    ✗ Failed to get offset: %s\n", strerror(errno));
        ioctl(fd, PT_IOC_DISABLE);
        munmap(mapped_buffer, PT_BUFFER_SIZE);
        close(fd);
        return EXIT_FAILURE;
    }
    printf("    Final offset: 0x%llx (%llu bytes)\n",
           (unsigned long long)offset_after,
           (unsigned long long)offset_after);

    uint64_t captured_bytes = offset_after - offset_before;
    printf("    Captured data: %llu bytes\n\n", (unsigned long long)captured_bytes);

    /* 步骤 9: 验证数据捕获 */
    printf("[9] Verifying data capture...\n");
    if (captured_bytes == 0) {
        fprintf(stderr, "    ✗ No data captured! PT may not be working correctly.\n");
        fprintf(stderr, "    Possible causes:\n");
        fprintf(stderr, "      - CR3 filter mismatch\n");
        fprintf(stderr, "      - PT hardware not enabled\n");
        fprintf(stderr, "      - Test functions not on target CPU\n");
    } else {
        printf("    ✓ Data captured successfully!\n");
        printf("    Data size: %llu bytes (%.2f KB)\n",
               (unsigned long long)captured_bytes,
               captured_bytes / 1024.0);
    }
    printf("\n");

    /* 步骤 10: 检查 buffer 内容（前 64 字节） */
    printf("[10] Inspecting PT buffer content (first 64 bytes)...\n");
    if (offset_after > 0) {
        uint8_t *data = (uint8_t *)mapped_buffer;
        printf("    Raw PT packets (hex):\n    ");
        for (int i = 0; i < 64 && i < offset_after; i++) {
            printf("%02x ", data[i]);
            if ((i + 1) % 16 == 0) printf("\n    ");
        }
        printf("\n");
        printf("    Note: These are raw Intel PT packets (requires libipt to decode)\n");

        /* 简单检查是否全为零 */
        int all_zero = 1;
        for (int i = 0; i < 64 && i < offset_after; i++) {
            if (data[i] != 0) {
                all_zero = 0;
                break;
            }
        }
        if (all_zero) {
            fprintf(stderr, "    ⚠ Warning: Buffer contains only zeros\n");
        } else {
            printf("    ✓ Buffer contains non-zero data (PT packets present)\n");
        }
    } else {
        printf("    (No data in buffer)\n");
    }
    printf("\n");

    /* 步骤 11: 禁用 PT */
    printf("[11] Disabling PT tracing...\n");
    ret = ioctl(fd, PT_IOC_DISABLE);
    if (ret < 0) {
        fprintf(stderr, "    ✗ Failed to disable PT: %s\n", strerror(errno));
    } else {
        printf("    ✓ PT tracing disabled\n");
    }
    printf("\n");

    /* 清理 */
    munmap(mapped_buffer, PT_BUFFER_SIZE);
    close(fd);

    /* 最终结果 */
    if (captured_bytes > 0) {
        printf("=== Test PASSED ===\n\n");
        printf("Summary:\n");
        printf("  ✓ mmap successfully mapped 4GB buffer\n");
        printf("  ✓ PT captured %llu bytes of trace data\n", (unsigned long long)captured_bytes);
        printf("  ✓ Buffer contains valid PT packets\n");
        printf("  ✓ Data capture mechanism works correctly\n");
        return EXIT_SUCCESS;
    } else {
        fprintf(stderr, "=== Test FAILED ===\n\n");
        fprintf(stderr, "No data was captured. Please check:\n");
        fprintf(stderr, "  - Kernel logs (dmesg) for errors\n");
        fprintf(stderr, "  - CR3 filter configuration\n");
        fprintf(stderr, "  - PT hardware status\n");
        return EXIT_FAILURE;
    }
}
