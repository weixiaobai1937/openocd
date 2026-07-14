// SPDX-License-Identifier: GPL-2.0-or-later

#ifdef HAVE_CONFIG_H
#include "config.h"
#endif

#include "imp.h"
#include <helper/time_support.h>
#include <helper/bits.h>
#include <target/cortex_m.h>
#include "acm32p4.h"

/* Profile tables from FlashCfg.h */
static const struct acm32p4_hw_profile acm32p4_profile_spi1_pe = {
	.name = "spi1_pe",
	.flash_base = 0x60000000UL,
	.spi_base = ACM32P4_SPI1_BASE,
	.spi_clk_en_reg = ACM32P4_RCC_BASE + ACM32P4_RCC_AHB1ENR,
	.spi_clk_en_bit = 10, /* BIT10 SPI1 */
	.spi_rst_reg = ACM32P4_RCC_BASE + ACM32P4_RCC_AHB1RSTR,
	.spi_rst_bit = 10,
	.gpio_clk_en_reg = ACM32P4_RCC_BASE + ACM32P4_RCC_AHB2ENR,
	.gpio_clk_en_mask = (1U << 4), /* GPIOE */
	.cs   = { ACM32P4_GPIOE_BASE, 13, 3 },
	.mosi = { ACM32P4_GPIOE_BASE, 11, 3 },
	.sck  = { ACM32P4_GPIOE_BASE, 12, 3 },
	.hold = { ACM32P4_GPIOE_BASE, 14, 3 },
	.wp   = { ACM32P4_GPIOE_BASE, 15, 3 },
	.miso = { ACM32P4_GPIOE_BASE, 10, 3 },
};

/* SPI7: AHB3PERIPH_BASE (0x52000000) + 0x5000 from ACM32H5.h */
#define ACM32P4_SPI7_BASE 0x52005000UL

static const struct acm32p4_hw_profile acm32p4_profile_spi7_ph = {
	.name = "spi7_ph",
	.flash_base = 0x08000000UL,
	.spi_base = ACM32P4_SPI7_BASE,
	.spi_clk_en_reg = ACM32P4_RCC_BASE + ACM32P4_RCC_AHB3ENR,
	.spi_clk_en_bit = 0,
	.spi_rst_reg = ACM32P4_RCC_BASE + ACM32P4_RCC_AHB3RSTR,
	.spi_rst_bit = 0,
	.gpio_clk_en_reg = ACM32P4_RCC_BASE + ACM32P4_RCC_AHB2ENR,
	.gpio_clk_en_mask = (1U << 7), /* GPIOH */
	.cs   = { ACM32P4_GPIOH_BASE, 7, 7 },
	.mosi = { ACM32P4_GPIOH_BASE, 2, 7 },
	.sck  = { ACM32P4_GPIOH_BASE, 3, 7 },
	.hold = { ACM32P4_GPIOH_BASE, 4, 7 },
	.wp   = { ACM32P4_GPIOH_BASE, 5, 7 },
	.miso = { ACM32P4_GPIOH_BASE, 6, 7 },
};

static const struct acm32p4_hw_profile *acm32p4_find_profile(const char *name)
{
	if (!name || !strcmp(name, "spi1_pe"))
		return &acm32p4_profile_spi1_pe;
	if (!strcmp(name, "spi7_ph"))
		return &acm32p4_profile_spi7_ph;
	return NULL;
}

static void acm32p4_apply_profile(struct acm32p4_flash_bank *info,
				  const struct acm32p4_hw_profile *p)
{
	info->profile = p;
	info->spi_base = p->spi_base;
	info->flash_base = p->flash_base;
	info->cs = p->cs;
	info->sck = p->sck;
	info->mosi = p->mosi;
	info->miso = p->miso;
	info->hold = p->hold;
	info->wp = p->wp;
	info->spi_clk_en_reg = p->spi_clk_en_reg;
	info->spi_clk_en_bit = p->spi_clk_en_bit;
	info->spi_rst_reg = p->spi_rst_reg;
	info->spi_rst_bit = p->spi_rst_bit;
	info->gpio_clk_en_reg = p->gpio_clk_en_reg;
	info->gpio_clk_en_mask = p->gpio_clk_en_mask;
}

FLASH_BANK_COMMAND_HANDLER(acm32p4_flash_bank_command)
{
	struct acm32p4_flash_bank *info;
	const struct acm32p4_hw_profile *profile;
	const char *pname = "spi1_pe";

	if (CMD_ARGC < 6)
		return ERROR_COMMAND_SYNTAX_ERROR;
	if (CMD_ARGC >= 7)
		pname = CMD_ARGV[6];

	profile = acm32p4_find_profile(pname);
	if (!profile) {
		LOG_ERROR("acm32p4: unknown profile '%s' (use spi1_pe or spi7_ph)", pname);
		return ERROR_COMMAND_SYNTAX_ERROR;
	}

	info = calloc(1, sizeof(*info));
	if (!info)
		return ERROR_FAIL;

	acm32p4_apply_profile(info, profile);
	/* bank->base from command may be 0; use profile default if so */
	if (bank->base == 0)
		bank->base = profile->flash_base;
	info->flash_base = bank->base;
	bank->driver_priv = info;
	return ERROR_OK;
}

/* Stubs for Task 1 — real logic in later tasks */
static int acm32p4_erase(struct flash_bank *bank, unsigned int first, unsigned int last)
{
	(void)bank; (void)first; (void)last;
	LOG_ERROR("acm32p4: erase not implemented yet");
	return ERROR_FLASH_OPER_UNSUPPORTED;
}

static int acm32p4_write(struct flash_bank *bank, const uint8_t *buffer,
			 uint32_t offset, uint32_t count)
{
	(void)bank; (void)buffer; (void)offset; (void)count;
	LOG_ERROR("acm32p4: write not implemented yet");
	return ERROR_FLASH_OPER_UNSUPPORTED;
}

static int acm32p4_probe(struct flash_bank *bank)
{
	(void)bank;
	LOG_ERROR("acm32p4: probe not implemented yet");
	return ERROR_FLASH_OPER_UNSUPPORTED;
}

static int acm32p4_auto_probe(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	if (info->probed)
		return ERROR_OK;
	return acm32p4_probe(bank);
}

static int get_acm32p4_info(struct flash_bank *bank, struct command_invocation *cmd)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	command_print(cmd, "ACM32P4 SPI NOR profile=%s probed=%s JEDEC=0x%08" PRIx32,
		      info->profile ? info->profile->name : "?",
		      info->probed ? "yes" : "no",
		      info->jedec_id);
	return ERROR_OK;
}

const struct flash_driver acm32p4_flash = {
	.name = "acm32p4",
	.usage = "flash bank <name> acm32p4 <base> <size> 0 0 <target> [spi1_pe|spi7_ph]",
	.flash_bank_command = acm32p4_flash_bank_command,
	.erase = acm32p4_erase,
	.write = acm32p4_write,
	.read = default_flash_read,
	.probe = acm32p4_probe,
	.auto_probe = acm32p4_auto_probe,
	.erase_check = default_flash_blank_check,
	.info = get_acm32p4_info,
	.free_driver_priv = default_flash_free_driver_priv,
};
