#ifndef STM32F4_REGS_H
#define STM32F4_REGS_H

#include <stdint.h>

#ifdef FW_TARGET_STM32F4
typedef uint32_t fw_reg_addr_t;
#else
/* Host HIL runs on 64-bit platforms where buffer addresses exceed 32 bits. */
typedef uintptr_t fw_reg_addr_t;
#endif

typedef struct {
    volatile uint32_t SR;
    volatile uint32_t DR;
    volatile uint32_t BRR;
    volatile uint32_t CR1;
    volatile uint32_t CR2;
    volatile uint32_t CR3;
    volatile uint32_t GTPR;
} USART_TypeDef;

typedef struct {
    volatile uint32_t      CR;
    volatile uint32_t      NDTR;
    volatile fw_reg_addr_t PAR;
    volatile fw_reg_addr_t M0AR;
    volatile fw_reg_addr_t M1AR;
    volatile uint32_t      FCR;
} DMA_Stream_TypeDef;

typedef struct {
    volatile uint32_t LISR;
    volatile uint32_t HISR;
    volatile uint32_t LIFCR;
    volatile uint32_t HIFCR;
} DMA_TypeDef;

typedef struct {
    volatile uint32_t CR1;
    volatile uint32_t CR2;
    volatile uint32_t SR;
    volatile uint32_t DR;
    volatile uint32_t CRCPR;
    volatile uint32_t RXCRCR;
    volatile uint32_t TXCRCR;
    volatile uint32_t I2SCFGR;
    volatile uint32_t I2SPR;
} SPI_TypeDef;

typedef struct {
    volatile uint32_t KR;
    volatile uint32_t PR;
    volatile uint32_t RLR;
    volatile uint32_t SR;
} IWDG_TypeDef;

typedef struct {
    volatile uint32_t CTRL;
    volatile uint32_t CYCCNT;
} DWT_TypeDef;

typedef struct {
    volatile uint32_t CR;
    volatile uint32_t PLLCFGR;
    volatile uint32_t CFGR;
    volatile uint32_t CIR;
    volatile uint32_t AHB1RSTR;
    volatile uint32_t AHB2RSTR;
    volatile uint32_t RESERVED0[2];
    volatile uint32_t APB1RSTR;
    volatile uint32_t APB2RSTR;
    volatile uint32_t RESERVED1[2];
    volatile uint32_t AHB1ENR;
    volatile uint32_t AHB2ENR;
    volatile uint32_t RESERVED2[2];
    volatile uint32_t APB1ENR;
    volatile uint32_t APB2ENR;
    volatile uint32_t RESERVED3[10];
    volatile uint32_t CSR;
} RCC_TypeDef;

/* USART1 bit definitions (RM0383) */
#define USART_SR_PE        (1U << 0)
#define USART_SR_FE        (1U << 1)
#define USART_SR_NE        (1U << 2)
#define USART_SR_ORE       (1U << 3)
#define USART_SR_IDLE      (1U << 4)
#define USART_SR_RXNE      (1U << 5)
#define USART_SR_TC        (1U << 6)
#define USART_SR_TXE       (1U << 7)

#define USART_CR1_IDLEIE   (1U << 4)
#define USART_CR1_RE       (1U << 2)
#define USART_CR1_TE       (1U << 3)
#define USART_CR1_UE       (1U << 13)
#define USART_CR3_DMAR     (1U << 6)
#define USART_CR3_DMAT     (1U << 7)

/* DMA2 Stream / Flag definitions */
#define DMA_SxCR_EN        (1U << 0)
#define DMA_SxCR_TEIE      (1U << 2)
#define DMA_SxCR_HTIE      (1U << 3)
#define DMA_SxCR_TCIE      (1U << 4)
#define DMA_SxCR_DIR_P2M   (0U << 6)
#define DMA_SxCR_DIR_M2P   (1U << 6)
#define DMA_SxCR_CIRC      (1U << 8)
#define DMA_SxCR_MINC      (1U << 10)
#define DMA_SxCR_CHSEL_4   (4U << 25)

/* Stream 2 lives in LISR / LIFCR bits [21:16] */
#define DMA_LISR_HTIF2     (1U << 20)
#define DMA_LISR_TCIF2     (1U << 21)
#define DMA_LIFCR_CHTIF2   (1U << 20)
#define DMA_LIFCR_CTCIF2   (1U << 21)
#define DMA_LIFCR_ALL2     (0x3DU << 16)

/* Stream 7 lives in HISR / HIFCR bits [27:22] */
#define DMA_HISR_HTIF7     (1U << 26)
#define DMA_HISR_TCIF7     (1U << 27)
#define DMA_HIFCR_CHTIF7   (1U << 26)
#define DMA_HIFCR_CTCIF7   (1U << 27)
#define DMA_HIFCR_ALL7     (0x3DU << 22)

/* SPI3 bit definitions */
#define SPI_CR1_MSTR       (1U << 2)
#define SPI_CR1_BR_DIV8    (2U << 3)
#define SPI_CR1_SPE        (1U << 6)
#define SPI_CR1_SSI        (1U << 8)
#define SPI_CR1_SSM        (1U << 9)
#define SPI_SR_TXE         (1U << 1)
#define SPI_SR_BSY         (1U << 7)

/* IWDG keys & prescalers */
#define IWDG_KR_RELOAD     0x0000AAAAU
#define IWDG_KR_UNLOCK     0x00005555U
#define IWDG_KR_START      0x0000CCCCU

/* DWT control */
#define DWT_CTRL_CYCCNTENA (1U << 0)

/* RCC clock enables */
#define RCC_AHB1ENR_DMA2EN (1U << 22)
#define RCC_APB1ENR_SPI3EN (1U << 15)
#define RCC_APB2ENR_USART1EN (1U << 4)
#define RCC_CSR_IWDGRSTF   (1U << 29)
#define RCC_CSR_RMVF       (1U << 24)

#ifdef FW_TARGET_STM32F4

#define RCC          ((RCC_TypeDef *)(uintptr_t)0x40023800UL)
#define DMA2         ((DMA_TypeDef *)(uintptr_t)0x40026400UL)
#define DMA2_Stream2 ((DMA_Stream_TypeDef *)(uintptr_t)0x40026440UL)
#define DMA2_Stream7 ((DMA_Stream_TypeDef *)(uintptr_t)0x400264B8UL)
#define USART1       ((USART_TypeDef *)(uintptr_t)0x40011000UL)
#define SPI3         ((SPI_TypeDef *)(uintptr_t)0x40003C00UL)
#define IWDG         ((IWDG_TypeDef *)(uintptr_t)0x40003000UL)
#define DWT          ((DWT_TypeDef *)(uintptr_t)0xE0001000UL)

#else

extern RCC_TypeDef        hil_rcc_regs;
extern DMA_TypeDef        hil_dma2_regs;
extern DMA_Stream_TypeDef hil_dma2_s2_regs;
extern DMA_Stream_TypeDef hil_dma2_s7_regs;
extern USART_TypeDef      hil_usart1_regs;
extern SPI_TypeDef        hil_spi3_regs;
extern IWDG_TypeDef       hil_iwdg_regs;
extern DWT_TypeDef        hil_dwt_regs;

#define RCC          (&hil_rcc_regs)
#define DMA2         (&hil_dma2_regs)
#define DMA2_Stream2 (&hil_dma2_s2_regs)
#define DMA2_Stream7 (&hil_dma2_s7_regs)
#define USART1       (&hil_usart1_regs)
#define SPI3         (&hil_spi3_regs)
#define IWDG         (&hil_iwdg_regs)
#define DWT          (&hil_dwt_regs)

#endif

#endif /* STM32F4_REGS_H */
