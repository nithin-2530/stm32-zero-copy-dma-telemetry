#include <stdint.h>

extern uint32_t _estack;
extern uint32_t _sidata;
extern uint32_t _sdata;
extern uint32_t _edata;
extern uint32_t _sbss;
extern uint32_t _ebss;

extern int main(void);

void Reset_Handler(void);
void Default_Handler(void);
void SysTick_Handler(void)      __attribute__((weak, alias("Default_Handler")));
void USART1_IRQHandler(void)    __attribute__((weak, alias("Default_Handler")));
void DMA2_Stream2_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));
void DMA2_Stream7_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));

void Default_Handler(void) {
    while (1) {
    }
}

void Reset_Handler(void) {
    uint32_t *src = &_sidata;
    uint32_t *dst = &_sdata;
    while (dst < &_edata) {
        *dst++ = *src++;
    }

    dst = &_sbss;
    while (dst < &_ebss) {
        *dst++ = 0U;
    }

    (void)main();
    while (1) {
    }
}

typedef void (*isr_fn_t)(void);
typedef union {
    uint32_t *sp;
    isr_fn_t  fn;
} vec_entry_t;

#if defined(__ELF__)
#define VECTOR_SEC __attribute__((section(".isr_vector")))
#else
#define VECTOR_SEC
#endif

const vec_entry_t g_pfnVectors[87] VECTOR_SEC = {
    [0]  = { .sp = &_estack },
    [1]  = { .fn = Reset_Handler },
    [2]  = { .fn = Default_Handler },
    [3]  = { .fn = Default_Handler },
    [15] = { .fn = SysTick_Handler },
    /* External IRQs (STM32F411 vector table offsets +16): */
    [16 + 37] = { .fn = USART1_IRQHandler },
    [16 + 58] = { .fn = DMA2_Stream2_IRQHandler },
    [16 + 70] = { .fn = DMA2_Stream7_IRQHandler },
};
