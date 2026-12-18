#ifndef FW_ARCH_H
#define FW_ARCH_H

#include <stdint.h>

#ifdef FW_TARGET_STM32F4

typedef volatile uint32_t fw_atomic_u32_t;

static inline void fw_dmb(void) {
#if defined(__arm__) || defined(__thumb__)
    __asm__ volatile ("dmb 0xF" ::: "memory");
#else
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#endif
}

static inline void fw_atomic_init(fw_atomic_u32_t *obj, uint32_t val) {
    *obj = val;
}

static inline uint32_t fw_atomic_load_relaxed(const fw_atomic_u32_t *obj) {
    return *obj;
}

static inline uint32_t fw_atomic_load_acq(const fw_atomic_u32_t *obj) {
    uint32_t v = *obj;
    fw_dmb();
    return v;
}

static inline void fw_atomic_store_rel(fw_atomic_u32_t *obj, uint32_t val) {
    fw_dmb();
    *obj = val;
}

static inline uint32_t fw_irq_save(void) {
#if defined(__arm__) || defined(__thumb__)
    uint32_t primask;
    __asm__ volatile ("mrs %0, primask" : "=r"(primask));
    __asm__ volatile ("cpsid i" ::: "memory");
    return primask;
#else
    return 0U;
#endif
}

static inline void fw_irq_restore(uint32_t key) {
#if defined(__arm__) || defined(__thumb__)
    __asm__ volatile ("msr primask, %0" :: "r"(key) : "memory");
#else
    (void)key;
#endif
}

#else /* FW_HOST_HIL */

#include <stdatomic.h>

typedef _Atomic uint32_t fw_atomic_u32_t;

static inline void fw_dmb(void) {
    atomic_thread_fence(memory_order_seq_cst);
}

static inline void fw_atomic_init(fw_atomic_u32_t *obj, uint32_t val) {
    atomic_init(obj, val);
}

static inline uint32_t fw_atomic_load_relaxed(const fw_atomic_u32_t *obj) {
    return atomic_load_explicit(obj, memory_order_relaxed);
}

static inline uint32_t fw_atomic_load_acq(const fw_atomic_u32_t *obj) {
    return atomic_load_explicit(obj, memory_order_acquire);
}

static inline void fw_atomic_store_rel(fw_atomic_u32_t *obj, uint32_t val) {
    atomic_store_explicit(obj, val, memory_order_release);
}

static inline uint32_t fw_irq_save(void) {
    return 0U;
}

static inline void fw_irq_restore(uint32_t key) {
    (void)key;
}

#endif

#if defined(__ELF__)
#define FW_NOINIT __attribute__((section(".noinit")))
#else
#define FW_NOINIT
#endif

#endif /* FW_ARCH_H */
