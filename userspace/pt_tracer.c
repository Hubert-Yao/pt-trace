/*
 * pt_tracer.c - Intel PT Tracer (Launch Mode)
 *
 * 功能：启动目标程序并收集其 Intel PT trace 数据
 *
 * 用法：
 *   sudo ./pt_tracer <program> [args...]
 *
 * 例如：
 *   sudo ./pt_tracer /bin/ls -la
 *   sudo ./pt_tracer ./my_program arg1 arg2
 *
 * 工作流程：
 *   1. Fork 子进程
 *   2. 子进程暂停 (SIGSTOP)，设置 CPU 亲和性到 CPU 4
 *   3. 父进程配置 PT (ENABLE IOCTL)
 *   4. 父进程 mmap PT buffer
 *   5. 父进程唤醒子进程 (SIGCONT)
 *   6. 子进程 execve 目标程序
 *   7. 父进程轮询收集 PT 数据
 *   8. 子进程退出后，父进程收集剩余数据并清理
 *
 * 输出文件：
 *   - pt_trace_<pid>_<timestamp>.dat  (原始 PT 数据)
 *
 * 注意：
 *   - 需要 root 权限
 *   - 目标程序强制运行在 CPU 4 上
 *   - 阶段 1 版本，不支持 ring buffer 环绕处理
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sched.h>

#include "../include/pt_ioctl.h"

/* Configs */
#define DEVICE_PATH "/dev/pt_trace"
#define PT_BUFFER_SIZE (4ULL * 1024 * 1024 * 1024)  /* 4GB */
#define TARGET_CPU 4
#define POLL_INTERVAL_US 100000  /* 100ms */

/* Global State */
struct tracer_state {
    pid_t target_pid;
    int pt_fd;          // file description
    void *mmap_buffer;
    FILE *output_file;
    char output_filename[256];
    uint64_t total_bytes;
};

static struct tracer_state g_state;
static volatile sig_atomic_t g_interrupted = 0;

/* Signal handler */
static void signal_handler(int signum)
{
    (void)signum;
    g_interrupted = 1;
}

/* Generate OUTPUT file's name */
static void generate_filename(const char *program_name)
{
    time_t now = time(NULL);
    struct tm *tm_info = localtime(&now);

    /* Extract basename from path */
    const char *basename = strrchr(program_name, '/');
    basename = basename ? basename + 1 : program_name;

    snprintf(g_state.output_filename, sizeof(g_state.output_filename),
             "pt_trace_%s_%04d%02d%02d_%02d%02d%02d.dat",
             basename,
             tm_info->tm_year + 1900,
             tm_info->tm_mon + 1,
             tm_info->tm_mday,
             tm_info->tm_hour,
             tm_info->tm_min,
             tm_info->tm_sec);
}

/* Fork and launch the target program */
static pid_t fork_and_launch_target(const char *program, char *argv[]) {
    pid_t pid = fork();

    if (pid < 0) {
        perror("fork failed");
        exit(EXIT_FAILURE);
    }

    /* Child process */
    if (pid == 0) {
        /* 1. Set CPU affinity to CPU 4 */
        cpu_set_t cpuset;
        CPU_ZERO(&cpuset);
        CPU_SET(TARGET_CPU, &cpuset);

        if (sched_setaffinity(0, sizeof(cpu_set_t), &cpuset) < 0) {
            perror("sched_setaffinity failed in child");
            exit(EXIT_FAILURE);
        }

        /* 2. Pause child process by itself
         *   Just Waiting for PT configuration
         */
        raise(SIGSTOP);

        /* 3. Run target program by child process */
        execvp(program, argv);

        /* If reach here -> execvp failure */
        perror("execvp failed");
        exit(EXIT_FAILURE);
    }

    /* Parent process */
    printf("[PT Tracer] Target process forked: PID %d\n", pid);
    printf("[PT Tracer] Process bound to CPU %d\n", TARGET_CPU);

    /* Waiting for child process pause */
    int status;
    waitpid(pid, &status, WUNTRACED);

    if (!WIFSTOPPED(status)) {
        fprintf(stderr, "Error: Child process did not stop as expected\n");
        exit(EXIT_FAILURE);
    }

    printf("[PT Tracer] Target process stopped, ready for PT configuration\n");

    return pid;
}

/* Setup and strat PT Tracing */
static int setup_pt_tracing(pid_t target_pid) {
    int fd;
    struct pt_config_param param;
    int ret;

    /* Open Device based on PyPeriscope_LKM */
    printf("[PT Tracer] Opening %s...\n", DEVICE_PATH);
    fd = open(DEVICE_PATH, O_RDWR);
    if (fd < 0) {
        perror("Failed to open PT device");
        return -1;
    }

    /* Configuration PT Trace */
    memset(&param, 0, sizeof(param));
    param.target_pid = target_pid;
    param.target_cpu = TARGET_CPU;
    /* CR3 - Just set zero, Now Disable CR3 Filter */
    param.filter_cr3 = 0;

    /* Booting PT tracing */
    printf("[PT Tracer] Enabling PT tracing...\n");
    ret = ioctl(fd, PT_IOC_ENABLE, &param);
    if (ret < 0) {
        perror("Failed to enable PT tracing");
        close(fd);
        return -1;
    }

    printf("[PT Tracer] PT tracing enabled successfully\n");

    return fd;
}

/* mmap PT buffer */
static void *map_pt_buffer(int fd) {
    void *buffer;

    printf("[PT Tracer] Mapping PT buffer (4GB)...\n");
    buffer = mmap(NULL, PT_BUFFER_SIZE, PROT_READ, MAP_SHARED, fd, 0);

    if (buffer == MAP_FAILED) {
        perror("mmap failed");
        return NULL;
    }

    printf("[PT Tracer] Buffer mapped at %p\n", buffer);
    return buffer;
}

/* Open output file */
static FILE *open_output_file(void) {
    FILE *f = fopen(g_state.output_filename, "wb");
    if (!f) {
        perror("Failed to open output file");
        return NULL;
    }

    printf("[PT Tracer] Output file: %s\n", g_state.output_filename);
    return f;
}

/* ! Collect trace data function */
static void collect_trace_data(void) {
    uint64_t last_offset = 0;
    int target_exited = 0;
    int wraparound_count = 0;
    const uint64_t BUFFER_SIZE = PT_BUFFER_SIZE;

    printf("[PT Tracer] Starting data collection (polling every %d ms)...\n",
           POLL_INTERVAL_US / 1000);

    while (!g_interrupted && !target_exited) {
        /* check target process status */
        int status;
        pid_t result = waitpid(g_state.target_pid, &status, WNOHANG);

        if (result == g_state.target_pid) {
            /* if target process exited */
            if (WIFEXITED(status)) {
                printf("[PT Tracer] Target process exited with status %d\n",
                       WEXITSTATUS(status));
            } else if (WIFSIGNALED(status)) {
                printf("[PT Tracer] Target process killed by signal %d\n",
                       WTERMSIG(status));
            }
            /* set flag to stop while loop */
            target_exited = 1;
            break;
        } else if (result < 0 && errno != EINTR) {
            perror("waitpid failed");
            break;
        }

        /* read current offset */
        uint64_t current_offset;
        int ret = ioctl(g_state.pt_fd, PT_IOC_GET_OFFSET, &current_offset);
        if (ret < 0) {
            perror("Failed to get offset");
            break;
        }

        /* Handle ring buffer wraparound */
        if (current_offset < last_offset) {
            wraparound_count++;
            printf("[WARNING] Ring buffer wraparound #%d detected\n", wraparound_count);
            printf("  Last offset: %.2f GB, Current offset: %.2f MB\n",
                   last_offset / (1024.0 * 1024.0 * 1024.0),
                   current_offset / (1024.0 * 1024.0));

            /* Write tail segment: [last_offset, BUFFER_SIZE) */
            uint64_t tail_bytes = BUFFER_SIZE - last_offset;
            if (tail_bytes > 0) {
                size_t written = fwrite(
                    (uint8_t *)g_state.mmap_buffer + last_offset,
                    1,
                    tail_bytes,
                    g_state.output_file
                );

                if (written != tail_bytes) {
                    fprintf(stderr, "ERROR: Failed to write tail segment (%zu/%llu bytes)\n",
                            written, (unsigned long long)tail_bytes);
                    break;
                }

                g_state.total_bytes += tail_bytes;
                printf("[PT Tracer] Collected %llu bytes (tail segment)\n",
                       (unsigned long long)tail_bytes);
            }

            /* Reset offset, next iteration will handle head segment */
            last_offset = 0;
        }

        /* Handle normal case (including head segment after wraparound) */
        if (current_offset > last_offset) {
            uint64_t new_bytes = current_offset - last_offset;

            /* write to file */
            size_t written = fwrite(
                (uint8_t *)g_state.mmap_buffer + last_offset,
                1,
                new_bytes,
                g_state.output_file
            );

            if (written != new_bytes) {
                fprintf(stderr, "ERROR: Failed to write data (%zu/%llu bytes)\n",
                        written, (unsigned long long)new_bytes);
                break;
            }

            g_state.total_bytes += new_bytes;
            last_offset = current_offset;

            printf("[PT Tracer] Collected %llu bytes (total: %llu bytes)\n",
                   (unsigned long long)new_bytes,
                   (unsigned long long)g_state.total_bytes);
        }

        /* wait for next collect */
        usleep(POLL_INTERVAL_US);
    }

    /* Collect final data after target exits */
    if (!g_interrupted) {
        printf("[PT Tracer] Collecting final data...\n");
        sleep(1);  /* Wait for PT hardware to finish writing */

        uint64_t final_offset;
        if (ioctl(g_state.pt_fd, PT_IOC_GET_OFFSET, &final_offset) == 0) {
            /* Handle potential wraparound in final collection */
            if (final_offset < last_offset) {
                wraparound_count++;
                printf("[WARNING] Final wraparound detected\n");

                /* Write tail segment */
                uint64_t tail_bytes = BUFFER_SIZE - last_offset;
                if (tail_bytes > 0) {
                    size_t written = fwrite(
                        (uint8_t *)g_state.mmap_buffer + last_offset,
                        1,
                        tail_bytes,
                        g_state.output_file
                    );
                    if (written == tail_bytes) {
                        g_state.total_bytes += tail_bytes;
                    }
                }
                last_offset = 0;
            }

            /* Write remaining data */
            if (final_offset > last_offset) {
                uint64_t remaining = final_offset - last_offset;
                size_t written = fwrite(
                    (uint8_t *)g_state.mmap_buffer + last_offset,
                    1,
                    remaining,
                    g_state.output_file
                );
                if (written == remaining) {
                    g_state.total_bytes += remaining;
                    printf("[PT Tracer] Collected final %llu bytes\n",
                           (unsigned long long)remaining);
                }
            }
        }
    }

    /* Print statistics */
    if (wraparound_count > 0) {
        printf("\n[INFO] Ring buffer statistics:\n");
        printf("  Total wraparounds: %d\n", wraparound_count);
        printf("  True total size: %.2f GB\n",
               g_state.total_bytes / (1024.0 * 1024.0 * 1024.0));
    }
}

/* Clean up resource */
static void cleanup(void)
{
    printf("[PT Tracer] Cleaning up...\n");

    if (g_state.output_file) {
        fclose(g_state.output_file);
        printf("[PT Tracer] Output file closed\n");
    }

    if (g_state.pt_fd >= 0) {
        ioctl(g_state.pt_fd, PT_IOC_DISABLE);
        printf("[PT Tracer] PT tracing disabled\n");
    }

    if (g_state.mmap_buffer && g_state.mmap_buffer != MAP_FAILED) {
        munmap(g_state.mmap_buffer, PT_BUFFER_SIZE);
        printf("[PT Tracer] Buffer unmapped\n");
    }

    if (g_state.pt_fd >= 0) {
        close(g_state.pt_fd);
    }

    printf("\n=== Trace Summary ===\n");
    printf("Target PID:    %d\n", g_state.target_pid);
    printf("Target CPU:    %d\n", TARGET_CPU);
    printf("Total bytes:   %llu (%.2f MB)\n",
           (unsigned long long)g_state.total_bytes,
           g_state.total_bytes / (1024.0 * 1024.0));
    printf("Output file:   %s\n", g_state.output_filename);
}

int main(int argc, char *argv[])
{
    /* Check argc & give usage */
    if (argc < 2) {
        fprintf(stderr, "Usage: %s <program> [args...]\n", argv[0]);
        fprintf(stderr, "\n");
        fprintf(stderr, "Example:\n");
        fprintf(stderr, "  sudo %s /bin/ls -la\n", argv[0]);
        fprintf(stderr, "  sudo %s ./my_program arg1 arg2\n", argv[0]);
        return EXIT_FAILURE;
    }

    /* check root */
    if (geteuid() != 0) {
        fprintf(stderr, "Error: This program must be run as root\n");
        return EXIT_FAILURE;
    }

    /* State init */
    memset(&g_state, 0, sizeof(g_state));
    g_state.pt_fd = -1;

    /* Set signal handler */
    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    printf("=== Intel PT Tracer (Launch Mode) ===\n");
    printf("Target program: %s\n", argv[1]);
    printf("Target CPU: %d\n\n", TARGET_CPU);

    /* Generate OUTPUT file's name */
    generate_filename(argv[1]);

    /* 1. Fork and launch target program */
    g_state.target_pid = fork_and_launch_target(argv[1], &argv[1]);

    /* 2. Setup PT and start tracing */
    g_state.pt_fd = setup_pt_tracing(g_state.target_pid);
    if (g_state.pt_fd < 0) {
        kill(g_state.target_pid, SIGKILL);
        return EXIT_FAILURE;
    }

    /* 3. mmap PT buffer */
    g_state.mmap_buffer = map_pt_buffer(g_state.pt_fd);
    if (!g_state.mmap_buffer) {
        cleanup();
        kill(g_state.target_pid, SIGKILL);
        return EXIT_FAILURE;
    }

    /* 4. Open output file */
    g_state.output_file = open_output_file();
    if (!g_state.output_file) {
        cleanup();
        kill(g_state.target_pid, SIGKILL);
        return EXIT_FAILURE;
    }

    /* 5. Wake up child process */
    printf("[PT Tracer] Resuming target process...\n\n");
    kill(g_state.target_pid, SIGCONT);

    /* 6. Collect trace data */
    collect_trace_data();

    /* 7. clean up */
    cleanup();
    printf("\n=== Trace completed successfully ===\n");

    return EXIT_SUCCESS;
}
