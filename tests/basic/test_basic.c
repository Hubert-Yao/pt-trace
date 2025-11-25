#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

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
    printf("=== PyPeriscope LKM Test ===\n");
    printf("PID: %d\n", getpid());
    printf("Testing with input: %d\n", input);
    printf("Starting 100 iterations...\n");

    int total_result = 0;
    for (int i = 0; i < 100; i++) {
        int result = pick(input);
        total_result += result;
        if (i % 20 == 0) {
            printf("Completed %d iterations\n", i);
        }
    }

    printf("Total result: %d\n", total_result);
    printf("Function addresses:\n");
    printf("  tag_if:   %p\n", (void*)tag_if);
    printf("  tag_else: %p\n", (void*)tag_else);

    return 0;
}
