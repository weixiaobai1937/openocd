// SPDX-License-Identifier: GPL-2.0-or-later

#ifndef OPENOCD_FLASH_NOR_ACM32P4_H
#define OPENOCD_FLASH_NOR_ACM32P4_H

#include <helper/types.h>
#include <stdbool.h>

/* Memory map (from ACM32H5.h naming legacy; chip is ACM32P4) */
#define ACM32P4_SRAM_BASE           0x20010000UL
#define ACM32P4_RCC_BASE            0x40021000UL
#define ACM32P4_RCC_PROTECT_REG     0x40021090UL
#define ACM32P4_SPI1_BASE           0x40030000UL
#define ACM32P4_GPIOE_BASE          0x48001000UL
#define ACM32P4_GPIOH_BASE          0x48001C00UL
#define ACM32P4_DEFAULT_FLASH_BASE  0x60000000UL

/* RCC offsets relative to ACM32P4_RCC_BASE */
#define ACM32P4_RCC_RCR             0x00
#define ACM32P4_RCC_AHB1RSTR        0x08
#define ACM32P4_RCC_AHB3RSTR        0x10
#define ACM32P4_RCC_CCR1            0x28
#define ACM32P4_RCC_CCR2            0x2C
#define ACM32P4_RCC_AHB1ENR         0x38
#define ACM32P4_RCC_AHB2ENR         0x3C
#define ACM32P4_RCC_AHB3ENR         0x40
#define ACM32P4_RCC_APB1ENR2        0x48
#define ACM32P4_RCC_APB2ENR         0x4C
#define ACM32P4_RCC_RC64MCR         0x58

/* SPI register offsets */
#define ACM32P4_SPI_DAT             0x00
#define ACM32P4_SPI_BAUD            0x04
#define ACM32P4_SPI_CTL             0x08
#define ACM32P4_SPI_TX_CTL          0x0C
#define ACM32P4_SPI_RX_CTL          0x10
#define ACM32P4_SPI_IE              0x14
#define ACM32P4_SPI_STATUS          0x18
#define ACM32P4_SPI_BATCH           0x20
#define ACM32P4_SPI_CS              0x24
#define ACM32P4_SPI_MEMO_ACC        0x2C
#define ACM32P4_SPI_CMD             0x30
#define ACM32P4_SPI_ALTER_BYTE      0x34

/* SPI bits */
#define ACM32P4_SPI_CTL_MST_MODE    (1U << 0)
#define ACM32P4_SPI_CTL_CPHA        (1U << 2)
#define ACM32P4_SPI_CTL_CPOL        (1U << 3)
#define ACM32P4_SPI_CTL_LSB_FIRST   (1U << 4)
#define ACM32P4_SPI_CTL_X_MODE      ((1U << 6) | (1U << 5))
#define ACM32P4_SPI_CTL_IO_MODE     (1U << 7)
#define ACM32P4_SPI_TX_CTL_EN       (1U << 0)
#define ACM32P4_SPI_TX_CTL_FIFO_RST (1U << 1)
#define ACM32P4_SPI_RX_CTL_EN       (1U << 0)
#define ACM32P4_SPI_STATUS_RX_EMPTY (1U << 4)
#define ACM32P4_SPI_STATUS_TX_FULL  (1U << 3)
#define ACM32P4_SPI_STATUS_BATCH    (1U << 1)
#define ACM32P4_SPI_STATUS_TX_BATCH (1U << 14)
#define ACM32P4_SPI_STATUS_RX_BATCH (1U << 15)
#define ACM32P4_SPI_CS_CS0          (1U << 0)
#define ACM32P4_SPI_XIP_EN          (1U << 0)

/* GPIO offsets */
#define ACM32P4_GPIO_MD             0x00
#define ACM32P4_GPIO_OTYP           0x04
#define ACM32P4_GPIO_PUPD           0x08
#define ACM32P4_GPIO_ODATA          0x10
#define ACM32P4_GPIO_AF0            0x18
#define ACM32P4_GPIO_AF1            0x1C
#define ACM32P4_GPIO_DS0            0x20
#define ACM32P4_GPIO_DS1            0x24

#define ACM32P4_GPIO_MODE_OUT_PP    0x1U
#define ACM32P4_GPIO_MODE_AF_PP     0x2U
#define ACM32P4_GPIO_PULLUP         0x1U
#define ACM32P4_GPIO_PULLDOWN       0x2U
#define ACM32P4_GPIO_DRIVE_LEVEL2   0x2U

/* NOR commands */
#define ACM32P4_CMD_WREN            0x06U
#define ACM32P4_CMD_RDSR1           0x05U
#define ACM32P4_CMD_RDSR2           0x35U
#define ACM32P4_CMD_WRSR            0x01U
#define ACM32P4_CMD_WRSR2           0x31U
#define ACM32P4_CMD_READ            0x03U
#define ACM32P4_CMD_FAST_READ       0x0BU
#define ACM32P4_CMD_QREAD           0xEBU
#define ACM32P4_CMD_PP              0x02U
#define ACM32P4_CMD_SE_4K           0x20U
#define ACM32P4_CMD_BE_32K          0x52U
#define ACM32P4_CMD_RDID            0x9FU
#define ACM32P4_CMD_RSTEN           0x66U
#define ACM32P4_CMD_RST             0x99U
#define ACM32P4_CMD_WAKE            0xABU
#define ACM32P4_CMD_EXIT_CONT       0xFFU

#define ACM32P4_SR1_WIP             0x01U
#define ACM32P4_SR2_QE              0x02U

#define ACM32P4_PAGE_SIZE           256U
#define ACM32P4_SECTOR_4K           0x1000U
#define ACM32P4_BLOCK_32K           0x8000U
#define ACM32P4_FINE_REGION         0x8000U /* first 32KB use 4K erase */

/* XIP MEMO_ACC presets (from FlashPrg.c) */
#define ACM32P4_XIP_QUAD_CFG \
	((2U << 25) | (2U << 23) | (2U << 21) | (2U << 17) | \
	 (3U << 12) | (1U << 11) | (1U << 6) | (1U << 3))
#define ACM32P4_XIP_SINGLE_CFG \
	((2U << 17) | (7U << 12) | (1U << 11) | (1U << 3))

#define ACM32P4_SPI_XFER_TIMEOUT_MS 1000
#define ACM32P4_NOR_BUSY_TIMEOUT_MS 500
#define ACM32P4_SE_4K_TIMEOUT_MS    1000
#define ACM32P4_BE_32K_TIMEOUT_MS   5000
#define ACM32P4_PP_TIMEOUT_MS       1000

struct acm32p4_pin {
	uint32_t gpio_base;
	uint8_t pin;
	uint8_t af;
};

struct acm32p4_hw_profile {
	const char *name;
	uint32_t flash_base;
	uint32_t spi_base;
	uint32_t spi_clk_en_reg;   /* absolute */
	uint32_t spi_clk_en_bit;
	uint32_t spi_rst_reg;      /* absolute */
	uint32_t spi_rst_bit;
	uint32_t gpio_clk_en_reg;  /* absolute */
	uint32_t gpio_clk_en_mask;
	struct acm32p4_pin cs;
	struct acm32p4_pin sck;
	struct acm32p4_pin mosi;
	struct acm32p4_pin miso;
	struct acm32p4_pin hold;
	struct acm32p4_pin wp;
};

struct acm32p4_flash_bank {
	bool probed;
	bool hw_ready;
	bool quad_ok;
	uint32_t jedec_id;
	uint32_t size;
	const struct acm32p4_hw_profile *profile;
	/* copied from profile for runtime use */
	uint32_t spi_base;
	uint32_t flash_base;
	struct acm32p4_pin cs, sck, mosi, miso, hold, wp;
	uint32_t spi_clk_en_reg, spi_clk_en_bit;
	uint32_t spi_rst_reg, spi_rst_bit;
	uint32_t gpio_clk_en_reg, gpio_clk_en_mask;
};

extern const struct flash_driver acm32p4_flash;

#endif /* OPENOCD_FLASH_NOR_ACM32P4_H */
