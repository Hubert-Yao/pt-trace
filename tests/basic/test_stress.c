#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <time.h>
#include <stdint.h>

__attribute__((noinline)) void tag_if(void) {
    asm volatile("");
}

__attribute__((noinline)) void tag_else(void) {
    asm volatile("");
}

__attribute__((noinline))
int pick(int x) {
    volatile int y = x;
    void (*fp)(void);

    if (y == 42) {
        fp = tag_if;
    } else {
        fp = tag_else;
    }

    fp();  // Indirect call - generates TIP packet
    return (fp == tag_if);
}

int main(int argc, char* argv[]) {
    if (argc != 2) {
        printf("Usage: %s <number>\n", argv[0]);
        return 1;
    }

    int input = atoi(argv[1]);
    printf("=== PT Stress Test (5 seconds) ===\n");
    printf("PID: %d\n", getpid());
    printf("Input: %d\n", input);
    printf("Function addresses:\n");
    printf("  tag_if:   %p\n", (void*)tag_if);
    printf("  tag_else: %p\n", (void*)tag_else);
    printf("  main:     %p\n", (void*)main);
    printf("\nStarting stress test...\n");
    fflush(stdout);

    time_t start_time = time(NULL);
    uint64_t iteration_count = 0;

    /* Run for 5 seconds */
    while (time(NULL) - start_time < 5) {
        pick(input);
        iteration_count++;

        /* Print progress every second */
        if (iteration_count % 10000000 == 0) {
            printf(".");
            fflush(stdout);
        }
    }

    printf("\n\n=== Test Results ===\n");
    printf("Completed %llu iterations in 5 seconds\n",
           (unsigned long long)iteration_count);
    printf("Average rate: %llu iterations/sec\n",
           (unsigned long long)(iteration_count / 5));
    printf("Expected PT packets: ~%llu (branch packets)\n",
           (unsigned long long)iteration_count);

    return 0;
}
