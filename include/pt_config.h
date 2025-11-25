#ifndef PT_CONFIG_H
#define PT_CONFIG_H

/* ===================================================================
 * PyPeriscope LKM - Intel PT Tracer Static Configuration
 *
 * Edit these values and recompile to change PT behavior
 * ================================================================= */

/* PT Tracing Features - Enable (1) or Disable (0) */
#define PT_ENABLE_PTW       0    /* Page Table Walk packets */
#define PT_ENABLE_CYC       0    /* Cycle count packets */
#define PT_ENABLE_MTC       0    /* Mini Time Counter packets */
#define PT_ENABLE_BRANCH    1    /* Branch packets */
#define PT_ENABLE_FUP       0    /* FUP on PTW (can be noisy) */
#define PT_ENABLE_OS        0    /* Kernel space tracing (dangerous) */

/* CR3 Filtering */
#define PT_ENABLE_CR3_FILTER 1   /* Enable process-level filtering (dynamic via tracepoint) */

/* Address Filtering */
#define PT_ENABLE_ADDR_FILTER 1  /* Enable address range filtering (dynamic via tracepoint) */
/* Note: PT_FILTER_ADDR_A/B are now ignored - addresses detected dynamically at execve */

/* Hardware Configuration */
#define PT_OUTPUT_BASE_ADDR  0xC00000000ULL          /* 48GB physical address */
#define PT_OUTPUT_SIZE       (4ULL * 1024 * 1024 * 1024)  /* 4GB PT hardware buffer */
#define PT_TARGET_CPU        4                        /* Target CPU for PT operations */

#endif /* PT_CONFIG_H */
