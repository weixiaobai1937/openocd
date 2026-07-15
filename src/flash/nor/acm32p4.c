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
	/* Default profile: SPI7 + PH2-PH7 (board wiring) */
	if (!name || !strcmp(name, "spi7_ph"))
		return &acm32p4_profile_spi7_ph;
	if (!strcmp(name, "spi1_pe"))
		return &acm32p4_profile_spi1_pe;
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
	const char *pname = "spi7_ph";

	if (CMD_ARGC < 6)
		return ERROR_COMMAND_SYNTAX_ERROR;
	if (CMD_ARGC >= 7)
		pname = CMD_ARGV[6];

	profile = acm32p4_find_profile(pname);
	if (!profile) {
		LOG_ERROR("acm32p4: unknown profile '%s' (use spi7_ph or spi1_pe)", pname);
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

/* ---- MMIO helpers (host-side via DAP) ---- */

static int acm32p4_read32(struct target *t, uint32_t addr, uint32_t *v)
{
	return target_read_u32(t, addr, v);
}

static int acm32p4_write32(struct target *t, uint32_t addr, uint32_t v)
{
	return target_write_u32(t, addr, v);
}

static int acm32p4_rmw32(struct target *t, uint32_t addr, uint32_t clear, uint32_t set)
{
	uint32_t v;
	int r = acm32p4_read32(t, addr, &v);

	if (r != ERROR_OK)
		return r;
	v = (v & ~clear) | set;
	return acm32p4_write32(t, addr, v);
}

static int acm32p4_cs_select(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	uint32_t bit = 1U << info->cs.pin;

	return acm32p4_rmw32(bank->target, info->cs.gpio_base + ACM32P4_GPIO_ODATA, bit, 0);
}

static int acm32p4_cs_release(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	uint32_t bit = 1U << info->cs.pin;

	return acm32p4_rmw32(bank->target, info->cs.gpio_base + ACM32P4_GPIO_ODATA, 0, bit);
}

/* pin < 8: AF0/DS0; pin >= 8: AF1/DS1 — matches FlashPrg.c CFG_PIN_AF */
static int acm32p4_cfg_pin_af(struct target *t, const struct acm32p4_pin *p, uint32_t pull)
{
	uint32_t base = p->gpio_base;
	uint32_t pin = p->pin;
	uint32_t af = p->af;
	int r;

	if (pin < 8) {
		r = acm32p4_rmw32(t, base + ACM32P4_GPIO_AF0,
				  0xFU << (pin * 4), af << (pin * 4));
		if (r != ERROR_OK)
			return r;
		r = acm32p4_rmw32(t, base + ACM32P4_GPIO_DS0,
				  0xFU << (pin * 4),
				  ACM32P4_GPIO_DRIVE_LEVEL2 << (pin * 4));
		if (r != ERROR_OK)
			return r;
	} else {
		uint32_t p8 = pin - 8;

		r = acm32p4_rmw32(t, base + ACM32P4_GPIO_AF1,
				  0xFU << (p8 * 4), af << (p8 * 4));
		if (r != ERROR_OK)
			return r;
		r = acm32p4_rmw32(t, base + ACM32P4_GPIO_DS1,
				  0xFU << (p8 * 4),
				  ACM32P4_GPIO_DRIVE_LEVEL2 << (p8 * 4));
		if (r != ERROR_OK)
			return r;
	}

	r = acm32p4_rmw32(t, base + ACM32P4_GPIO_MD,
			  0x3U << (pin * 2), ACM32P4_GPIO_MODE_AF_PP << (pin * 2));
	if (r != ERROR_OK)
		return r;
	return acm32p4_rmw32(t, base + ACM32P4_GPIO_PUPD,
			     0x3U << (pin * 2), pull << (pin * 2));
}

/* ---- SPI byte transfer (hardware CS0 inside; software CS via ODATA) ---- */

/* Best-effort: clear TX/RX enable, HW CS0, and sticky status after failed xfer. */
static void acm32p4_spi_xfer_abort(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	struct target *t = bank->target;
	uint32_t spi = info->spi_base;

	(void)acm32p4_rmw32(t, spi + ACM32P4_SPI_TX_CTL, ACM32P4_SPI_TX_CTL_EN, 0);
	(void)acm32p4_rmw32(t, spi + ACM32P4_SPI_RX_CTL, ACM32P4_SPI_RX_CTL_EN, 0);
	(void)acm32p4_rmw32(t, spi + ACM32P4_SPI_CS, ACM32P4_SPI_CS_CS0, 0);
	(void)acm32p4_write32(t, spi + ACM32P4_SPI_STATUS,
			      ACM32P4_SPI_STATUS_TX_BATCH | ACM32P4_SPI_STATUS_RX_BATCH |
			      ACM32P4_SPI_STATUS_BATCH);
}

static int acm32p4_spi_write(struct flash_bank *bank, const uint8_t *buf, uint32_t size)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	struct target *t = bank->target;
	uint32_t spi = info->spi_base;
	uint32_t status;
	int64_t deadline;
	int r;
	bool armed = false;

	r = acm32p4_write32(t, spi + ACM32P4_SPI_STATUS, ACM32P4_SPI_STATUS_TX_BATCH);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_write32(t, spi + ACM32P4_SPI_STATUS, ACM32P4_SPI_STATUS_BATCH);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_TX_CTL, 0, ACM32P4_SPI_TX_CTL_FIFO_RST);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_TX_CTL, ACM32P4_SPI_TX_CTL_FIFO_RST, 0);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_write32(t, spi + ACM32P4_SPI_BATCH, size);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_TX_CTL, 0, ACM32P4_SPI_TX_CTL_EN);
	if (r != ERROR_OK)
		return r;
	armed = true;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_CS, 0, ACM32P4_SPI_CS_CS0);
	if (r != ERROR_OK)
		goto fail;

	for (uint32_t i = 0; i < size; i++) {
		deadline = timeval_ms() + ACM32P4_SPI_XFER_TIMEOUT_MS;
		while (1) {
			r = acm32p4_read32(t, spi + ACM32P4_SPI_STATUS, &status);
			if (r != ERROR_OK)
				goto fail;
			if (!(status & ACM32P4_SPI_STATUS_TX_FULL))
				break;
			if (timeval_ms() >= deadline) {
				r = ERROR_TARGET_TIMEOUT;
				goto fail;
			}
		}
		r = acm32p4_write32(t, spi + ACM32P4_SPI_DAT, buf[i]);
		if (r != ERROR_OK)
			goto fail;
	}

	deadline = timeval_ms() + ACM32P4_SPI_XFER_TIMEOUT_MS;
	while (1) {
		r = acm32p4_read32(t, spi + ACM32P4_SPI_STATUS, &status);
		if (r != ERROR_OK)
			goto fail;
		if (status & ACM32P4_SPI_STATUS_TX_BATCH)
			break;
		if (timeval_ms() >= deadline) {
			r = ERROR_TARGET_TIMEOUT;
			goto fail;
		}
	}

	r = acm32p4_write32(t, spi + ACM32P4_SPI_STATUS, ACM32P4_SPI_STATUS_TX_BATCH);
	if (r != ERROR_OK)
		goto fail;
	r = acm32p4_write32(t, spi + ACM32P4_SPI_STATUS, ACM32P4_SPI_STATUS_BATCH);
	if (r != ERROR_OK)
		goto fail;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_TX_CTL, ACM32P4_SPI_TX_CTL_EN, 0);
	if (r != ERROR_OK)
		goto fail;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_CS, ACM32P4_SPI_CS_CS0, 0);
	if (r != ERROR_OK)
		goto fail;
	return ERROR_OK;

fail:
	if (armed)
		acm32p4_spi_xfer_abort(bank);
	return r;
}

static int acm32p4_spi_read(struct flash_bank *bank, uint8_t *buf, uint32_t size)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	struct target *t = bank->target;
	uint32_t spi = info->spi_base;
	uint32_t status;
	int64_t deadline;
	int r;
	bool armed = false;

	r = acm32p4_write32(t, spi + ACM32P4_SPI_STATUS, ACM32P4_SPI_STATUS_RX_BATCH);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_write32(t, spi + ACM32P4_SPI_STATUS, ACM32P4_SPI_STATUS_BATCH);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_write32(t, spi + ACM32P4_SPI_BATCH, size);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_RX_CTL, 0, ACM32P4_SPI_RX_CTL_EN);
	if (r != ERROR_OK)
		return r;
	armed = true;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_CS, 0, ACM32P4_SPI_CS_CS0);
	if (r != ERROR_OK)
		goto fail;

	for (uint32_t i = 0; i < size; i++) {
		deadline = timeval_ms() + ACM32P4_SPI_XFER_TIMEOUT_MS;
		while (1) {
			r = acm32p4_read32(t, spi + ACM32P4_SPI_STATUS, &status);
			if (r != ERROR_OK)
				goto fail;
			if (!(status & ACM32P4_SPI_STATUS_RX_EMPTY))
				break;
			if (timeval_ms() >= deadline) {
				r = ERROR_TARGET_TIMEOUT;
				goto fail;
			}
		}
		r = acm32p4_read32(t, spi + ACM32P4_SPI_DAT, &status);
		if (r != ERROR_OK)
			goto fail;
		buf[i] = (uint8_t)status;
	}

	deadline = timeval_ms() + ACM32P4_SPI_XFER_TIMEOUT_MS;
	while (1) {
		r = acm32p4_read32(t, spi + ACM32P4_SPI_STATUS, &status);
		if (r != ERROR_OK)
			goto fail;
		if (status & ACM32P4_SPI_STATUS_RX_BATCH)
			break;
		if (timeval_ms() >= deadline) {
			r = ERROR_TARGET_TIMEOUT;
			goto fail;
		}
	}

	r = acm32p4_write32(t, spi + ACM32P4_SPI_STATUS, ACM32P4_SPI_STATUS_RX_BATCH);
	if (r != ERROR_OK)
		goto fail;
	r = acm32p4_write32(t, spi + ACM32P4_SPI_STATUS, ACM32P4_SPI_STATUS_BATCH);
	if (r != ERROR_OK)
		goto fail;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_RX_CTL, ACM32P4_SPI_RX_CTL_EN, 0);
	if (r != ERROR_OK)
		goto fail;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_CS, ACM32P4_SPI_CS_CS0, 0);
	if (r != ERROR_OK)
		goto fail;
	return ERROR_OK;

fail:
	if (armed)
		acm32p4_spi_xfer_abort(bank);
	return r;
}

/* ---- NOR command helpers ---- */

static int acm32p4_spi_cmd(struct flash_bank *bank, uint8_t cmd)
{
	int r = acm32p4_cs_select(bank);

	if (r != ERROR_OK)
		return r;
	r = acm32p4_spi_write(bank, &cmd, 1);
	if (r != ERROR_OK) {
		(void)acm32p4_cs_release(bank);
		return r;
	}
	return acm32p4_cs_release(bank);
}

/* addr is 24-bit offset relative to flash device, NOT system base.
 * Leaves software CS asserted on success; caller must acm32p4_cs_release().
 * On xfer error, software CS is released here.
 */
static int acm32p4_spi_cmd_addr(struct flash_bank *bank, uint8_t cmd, uint32_t addr)
{
	uint8_t buf[4];
	int r;

	buf[0] = cmd;
	buf[1] = (uint8_t)(addr >> 16);
	buf[2] = (uint8_t)(addr >> 8);
	buf[3] = (uint8_t)addr;
	r = acm32p4_cs_select(bank);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_spi_write(bank, buf, 4);
	if (r != ERROR_OK) {
		(void)acm32p4_cs_release(bank);
		return r;
	}
	return ERROR_OK;
}

static int acm32p4_nor_wren(struct flash_bank *bank)
{
	return acm32p4_spi_cmd(bank, ACM32P4_CMD_WREN);
}

static int acm32p4_nor_read_sr(struct flash_bank *bank, uint8_t idx, uint8_t *val)
{
	uint8_t cmd;
	int r;

	switch (idx) {
	case 1:
		cmd = ACM32P4_CMD_RDSR1;
		break;
	case 2:
		cmd = ACM32P4_CMD_RDSR2;
		break;
	default:
		*val = 0xFF;
		return ERROR_FAIL;
	}

	r = acm32p4_cs_select(bank);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_spi_write(bank, &cmd, 1);
	if (r != ERROR_OK)
		goto fail;
	r = acm32p4_spi_read(bank, val, 1);
	if (r != ERROR_OK)
		goto fail;
	return acm32p4_cs_release(bank);

fail:
	(void)acm32p4_cs_release(bank);
	return r;
}

static int acm32p4_nor_wait_busy(struct flash_bank *bank, int timeout_ms)
{
	int64_t deadline = timeval_ms() + timeout_ms;
	uint8_t sr;
	int r;

	while (1) {
		r = acm32p4_nor_read_sr(bank, 1, &sr);
		if (r != ERROR_OK)
			return r;
		if (!(sr & ACM32P4_SR1_WIP))
			return ERROR_OK;
		if (timeval_ms() >= deadline)
			return ERROR_TARGET_TIMEOUT;
	}
}

static int acm32p4_nor_write_reg(struct flash_bank *bank, uint8_t cmd,
				 const uint8_t *data, uint32_t len)
{
	int r = acm32p4_nor_wren(bank);

	if (r != ERROR_OK)
		return r;
	r = acm32p4_cs_select(bank);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_spi_write(bank, &cmd, 1);
	if (r != ERROR_OK)
		goto fail;
	r = acm32p4_spi_write(bank, data, len);
	if (r != ERROR_OK)
		goto fail;
	return acm32p4_cs_release(bank);

fail:
	(void)acm32p4_cs_release(bank);
	return r;
}

static int acm32p4_nor_read_id(struct flash_bank *bank, uint8_t id[3])
{
	uint8_t cmd = ACM32P4_CMD_RDID;
	int r;

	r = acm32p4_cs_select(bank);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_spi_write(bank, &cmd, 1);
	if (r != ERROR_OK)
		goto fail;
	r = acm32p4_spi_read(bank, id, 3);
	if (r != ERROR_OK)
		goto fail;
	return acm32p4_cs_release(bank);

fail:
	(void)acm32p4_cs_release(bank);
	return r;
}

static int acm32p4_nor_reset(struct flash_bank *bank)
{
	int r = acm32p4_spi_cmd(bank, ACM32P4_CMD_RSTEN);

	if (r != ERROR_OK)
		return r;
	return acm32p4_spi_cmd(bank, ACM32P4_CMD_RST);
}

/* Dual strategy from FlashPrg.c: 0x31 write SR2, then 0x01 write SR1+SR2.
 * QE failure returns ERROR_OK with info->quad_ok = false.
 * Fall through to strategy 2 only on timeout or QE still clear.
 */
static int acm32p4_nor_quad_enable(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	uint8_t sr2, qe, buf[2];
	int r;

	info->quad_ok = false;

	r = acm32p4_nor_read_sr(bank, 2, &sr2);
	if (r != ERROR_OK)
		return r;
	if (sr2 == 0xFF)
		return ERROR_OK;
	if (sr2 & ACM32P4_SR2_QE) {
		info->quad_ok = true;
		return ERROR_OK;
	}

	qe = ACM32P4_SR2_QE;
	r = acm32p4_nor_write_reg(bank, ACM32P4_CMD_WRSR2, &qe, 1);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_nor_wait_busy(bank, ACM32P4_NOR_BUSY_TIMEOUT_MS);
	if (r == ERROR_OK) {
		r = acm32p4_nor_read_sr(bank, 2, &sr2);
		if (r != ERROR_OK)
			return r;
		if (sr2 & ACM32P4_SR2_QE) {
			info->quad_ok = true;
			return ERROR_OK;
		}
		/* QE still clear — try strategy 2 */
	} else if (r != ERROR_TARGET_TIMEOUT) {
		/* Unrelated transfer/read error: do not fall through */
		return r;
	}
	/* timeout or QE clear → strategy 2 */

	r = acm32p4_nor_read_sr(bank, 1, &buf[0]);
	if (r != ERROR_OK)
		return r;
	buf[1] = ACM32P4_SR2_QE;
	r = acm32p4_nor_write_reg(bank, ACM32P4_CMD_WRSR, buf, 2);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_nor_wait_busy(bank, ACM32P4_NOR_BUSY_TIMEOUT_MS);
	if (r != ERROR_OK)
		return ERROR_OK;
	r = acm32p4_nor_read_sr(bank, 2, &sr2);
	if (r != ERROR_OK)
		return r;
	if (sr2 & ACM32P4_SR2_QE)
		info->quad_ok = true;
	return ERROR_OK;
}

/* ---- XIP helpers (optional; used by probe / restore later) ---- */

static int acm32p4_xip_setup(struct flash_bank *bank, uint8_t cmd, uint32_t memo_acc)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	struct target *t = bank->target;
	uint32_t pin = info->cs.pin;
	uint32_t md_pos = pin * 2;
	int r;

	r = acm32p4_rmw32(t, info->cs.gpio_base + ACM32P4_GPIO_MD,
			  0x3U << md_pos, ACM32P4_GPIO_MODE_AF_PP << md_pos);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_write32(t, info->spi_base + ACM32P4_SPI_CMD, cmd);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_write32(t, info->spi_base + ACM32P4_SPI_ALTER_BYTE, 0);
	if (r != ERROR_OK)
		return r;
	/* two-step XIP enable required by hardware */
	r = acm32p4_write32(t, info->spi_base + ACM32P4_SPI_MEMO_ACC, memo_acc);
	if (r != ERROR_OK)
		return r;
	return acm32p4_rmw32(t, info->spi_base + ACM32P4_SPI_MEMO_ACC, 0, ACM32P4_SPI_XIP_EN);
}

static int acm32p4_xip_disable(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	struct target *t = bank->target;
	uint32_t pin = info->cs.pin;
	uint32_t md_pos = pin * 2;
	int r;

	r = acm32p4_rmw32(t, info->spi_base + ACM32P4_SPI_MEMO_ACC, ACM32P4_SPI_XIP_EN, 0);
	if (r != ERROR_OK)
		return r;
	return acm32p4_rmw32(t, info->cs.gpio_base + ACM32P4_GPIO_MD,
			     0x3U << md_pos, ACM32P4_GPIO_MODE_OUT_PP << md_pos);
}

/* Host-side Init sequence aligned with FlashPrg.c Init (no forced XIP at end). */
static int acm32p4_hw_init(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	struct target *t = bank->target;
	uint32_t spi = info->spi_base;
	uint32_t rcr, baud, pin, md_pos, pupd_pos, ds_pos, rst_bit;
	uint8_t id[3];
	int r;

	if (t->state != TARGET_HALTED) {
		LOG_ERROR("acm32p4: target not halted");
		return ERROR_TARGET_NOT_HALTED;
	}

	/*
	 * 1) Ensure RC64M oscillator is on.
	 * Do NOT clear CCR1/CCR2: on a live/PLL target that stops the bus.
	 */
	r = acm32p4_rmw32(t, ACM32P4_RCC_BASE + ACM32P4_RCC_RC64MCR, 0, BIT(0));
	if (r != ERROR_OK) {
		LOG_ERROR("acm32p4: failed to enable RC64M");
		return r;
	}
	alive_sleep(1);

	/* 2) Unlock RCR first so AHB*ENR / AHB*RSTR writes take effect */
	r = acm32p4_read32(t, ACM32P4_RCC_BASE + ACM32P4_RCC_RCR, &rcr);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_write32(t, ACM32P4_RCC_BASE + ACM32P4_RCC_RCR,
			    (rcr & 0xFFFFFFF0U) | (0xB5U << 8));
	if (r != ERROR_OK)
		return r;
	/* optional protect key used by some ACM32 series */
	(void)acm32p4_write32(t, ACM32P4_RCC_PROTECT_REG, 0x51A5);
	alive_sleep(1);

	/* 3) SPI + GPIO clocks before reset pulse */
	r = acm32p4_rmw32(t, info->spi_clk_en_reg, 0, 1U << info->spi_clk_en_bit);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, info->gpio_clk_en_reg, 0, info->gpio_clk_en_mask);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, ACM32P4_RCC_BASE + ACM32P4_RCC_APB2ENR, 0, BIT(0));
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, ACM32P4_RCC_BASE + ACM32P4_RCC_APB1ENR2, 0, BIT(6));
	if (r != ERROR_OK)
		return r;
	alive_sleep(1);

	/*
	 * 4) SPI reset pulse — ACM32 polarity matches FlashPrg.c SPI_INST_RST:
	 * clear bit, delay, set bit, delay. Final state has the bit SET
	 * (observed on HW: SPI7 is usable when AHB3RSTR bit0=1; clearing it
	 * makes SPI MMIO read as zero).
	 */
	rst_bit = 1U << info->spi_rst_bit;
	r = acm32p4_rmw32(t, info->spi_rst_reg, rst_bit, 0);
	if (r != ERROR_OK)
		return r;
	alive_sleep(1);
	r = acm32p4_rmw32(t, info->spi_rst_reg, 0, rst_bit);
	if (r != ERROR_OK)
		return r;
	alive_sleep(1);

	/* 5) pin AF: SCK pulldown, others pullup */
	r = acm32p4_cfg_pin_af(t, &info->mosi, ACM32P4_GPIO_PULLUP);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_cfg_pin_af(t, &info->sck, ACM32P4_GPIO_PULLDOWN);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_cfg_pin_af(t, &info->hold, ACM32P4_GPIO_PULLUP);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_cfg_pin_af(t, &info->wp, ACM32P4_GPIO_PULLUP);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_cfg_pin_af(t, &info->miso, ACM32P4_GPIO_PULLUP);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_cfg_pin_af(t, &info->cs, ACM32P4_GPIO_PULLUP);
	if (r != ERROR_OK)
		return r;

	/* 6) SPI master / mode0 / single-wire / MSB / baud=4 / IE=0 */
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_CTL, 0,
			  ACM32P4_SPI_CTL_IO_MODE | ACM32P4_SPI_CTL_MST_MODE);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_CTL,
			  ACM32P4_SPI_CTL_LSB_FIRST | ACM32P4_SPI_CTL_CPOL |
			  ACM32P4_SPI_CTL_CPHA | ACM32P4_SPI_CTL_X_MODE, 0);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_read32(t, spi + ACM32P4_SPI_BAUD, &baud);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_write32(t, spi + ACM32P4_SPI_BAUD, (baud & ~0xFFFFU) | 4);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_write32(t, spi + ACM32P4_SPI_IE, 0);
	if (r != ERROR_OK)
		return r;

	/* 7) CS as GPIO output + drive + pullup + release */
	pin = info->cs.pin;
	md_pos = pin * 2;
	pupd_pos = pin * 2;
	ds_pos = (pin < 8) ? (pin * 4) : ((pin - 8) * 4);
	r = acm32p4_rmw32(t, info->cs.gpio_base + ACM32P4_GPIO_MD,
			  0x3U << md_pos, ACM32P4_GPIO_MODE_OUT_PP << md_pos);
	if (r != ERROR_OK)
		return r;
	if (pin < 8)
		r = acm32p4_rmw32(t, info->cs.gpio_base + ACM32P4_GPIO_DS0,
				  0xFU << ds_pos, ACM32P4_GPIO_DRIVE_LEVEL2 << ds_pos);
	else
		r = acm32p4_rmw32(t, info->cs.gpio_base + ACM32P4_GPIO_DS1,
				  0xFU << ds_pos, ACM32P4_GPIO_DRIVE_LEVEL2 << ds_pos);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, info->cs.gpio_base + ACM32P4_GPIO_PUPD,
			  0x3U << pupd_pos, ACM32P4_GPIO_PULLUP << pupd_pos);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_rmw32(t, info->cs.gpio_base + ACM32P4_GPIO_OTYP, 1U << pin, 0);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_cs_release(bank);
	if (r != ERROR_OK)
		return r;
	alive_sleep(1);

	/* 8) RX delay 1 HCLK */
	r = acm32p4_rmw32(t, spi + ACM32P4_SPI_RX_CTL, 0, BIT(8));
	if (r != ERROR_OK)
		return r;

	/* 9) exit continuous read → reset → read JEDEC ID */
	r = acm32p4_spi_cmd(bank, ACM32P4_CMD_EXIT_CONT);
	if (r != ERROR_OK)
		return r;
	alive_sleep(1);
	r = acm32p4_nor_reset(bank);
	if (r != ERROR_OK)
		return r;
	alive_sleep(5);

	r = acm32p4_nor_read_id(bank, id);
	if (r != ERROR_OK)
		return r;
	if ((id[0] == 0xFF || id[0] == 0x00) || (id[1] == 0xFF || id[1] == 0x00)) {
		r = acm32p4_spi_cmd(bank, ACM32P4_CMD_WAKE);
		if (r != ERROR_OK)
			return r;
		alive_sleep(1);
		r = acm32p4_nor_read_id(bank, id);
		if (r != ERROR_OK)
			return r;
	}
	info->jedec_id = ((uint32_t)id[0] << 16) | ((uint32_t)id[1] << 8) | id[2];
	LOG_INFO("acm32p4: JEDEC ID 0x%02x%02x%02x (profile %s)",
		 id[0], id[1], id[2],
		 info->profile ? info->profile->name : "?");

	/* 10) QE (non-fatal) — stay in command mode, no XIP */
	r = acm32p4_nor_quad_enable(bank);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_cs_release(bank);
	if (r != ERROR_OK)
		return r;

	/* 11) Match FlashPrg.c Init trailing RCC protect write */
	r = acm32p4_write32(t, ACM32P4_RCC_PROTECT_REG, 0x51A5);
	if (r != ERROR_OK)
		return r;

	info->hw_ready = true;
	return ERROR_OK;
}

/* JEDEC density byte is power-of-two capacity exponent (e.g. 0x18 => 16 MiB). */
static uint32_t acm32p4_size_from_jedec(uint8_t density)
{
	/* 0x20 would shift by 32 and overflow a 32-bit size field. */
	if (density < 0x10 || density > 0x1F)
		return 0;
	return (uint32_t)1U << density;
}

/* Erase command by device offset — used by Task 4 erase path. */
static uint8_t acm32p4_erase_cmd_for_offset(uint32_t offset)
{
	return (offset < ACM32P4_FINE_REGION) ? ACM32P4_CMD_SE_4K : ACM32P4_CMD_BE_32K;
}

static uint32_t acm32p4_sector_size_for_offset(uint32_t offset)
{
	return (offset < ACM32P4_FINE_REGION) ? ACM32P4_SECTOR_4K : ACM32P4_BLOCK_32K;
}

/* Count mixed sectors: 4K for [0, FINE), then 32K blocks for the rest. */
static unsigned int acm32p4_count_sectors(uint32_t size)
{
	unsigned int n = 0;
	uint32_t off = 0;

	while (off < size) {
		uint32_t ss = acm32p4_sector_size_for_offset(off);

		if (ss > size - off)
			ss = size - off;
		n++;
		off += ss;
	}
	return n;
}

/* Restore XIP after command-mode erase/write (or enable after probe). Non-fatal. */
static void acm32p4_xip_restore(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	struct target *t = bank->target;
	uint8_t first;
	int r;

	alive_sleep(1);

	if (info->quad_ok) {
		r = acm32p4_xip_setup(bank, ACM32P4_CMD_QREAD, ACM32P4_XIP_QUAD_CFG);
		if (r != ERROR_OK) {
			LOG_WARNING("acm32p4: quad XIP setup failed (%d), trying single", r);
		} else {
			alive_sleep(1);
			r = target_read_u8(t, bank->base, &first);
			if (r == ERROR_OK && first != 0x00)
				return;
			LOG_WARNING("acm32p4: quad XIP verify failed, falling back to single");
		}
	}

	r = acm32p4_xip_setup(bank, ACM32P4_CMD_FAST_READ, ACM32P4_XIP_SINGLE_CFG);
	if (r != ERROR_OK) {
		LOG_WARNING("acm32p4: XIP setup failed (%d); SPI command read remains available", r);
		return;
	}
	alive_sleep(1);
	r = target_read_u8(t, bank->base, &first);
	if (r != ERROR_OK || first == 0x00)
		LOG_WARNING("acm32p4: single XIP verify failed; SPI command read remains available");
}

static int acm32p4_probe(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;
	uint8_t id[3];
	uint32_t size, offset;
	unsigned int i, num_sectors;
	int r;

	info->probed = false;

	r = acm32p4_hw_init(bank);
	if (r != ERROR_OK)
		return r;

	r = acm32p4_nor_read_id(bank, id);
	if (r != ERROR_OK)
		return r;

	info->jedec_id = ((uint32_t)id[0] << 16) | ((uint32_t)id[1] << 8) | id[2];

	if ((id[0] == 0x00 || id[0] == 0xFF) || (id[1] == 0x00 || id[1] == 0xFF)) {
		LOG_ERROR("acm32p4: invalid JEDEC ID 0x%02x%02x%02x", id[0], id[1], id[2]);
		return ERROR_FAIL;
	}

	size = acm32p4_size_from_jedec(id[2]);
	if (!size) {
		if (bank->size)
			size = bank->size;
		else {
			size = 0x01000000UL;
			LOG_WARNING("acm32p4: JEDEC density 0x%02x unusable; defaulting size to 16 MiB",
				    id[2]);
		}
	}

	num_sectors = acm32p4_count_sectors(size);
	if (!num_sectors) {
		LOG_ERROR("acm32p4: zero sectors for size %" PRIu32, size);
		return ERROR_FAIL;
	}

	free(bank->sectors);
	bank->sectors = calloc(num_sectors, sizeof(struct flash_sector));
	if (!bank->sectors) {
		bank->num_sectors = 0;
		return ERROR_FAIL;
	}

	offset = 0;
	for (i = 0; i < num_sectors; i++) {
		uint32_t ss = acm32p4_sector_size_for_offset(offset);

		if (ss > size - offset)
			ss = size - offset;
		bank->sectors[i].offset = offset;
		bank->sectors[i].size = ss;
		bank->sectors[i].is_erased = -1;
		bank->sectors[i].is_protected = 0;
		offset += ss;
	}

	bank->num_sectors = num_sectors;
	bank->size = size;
	info->size = size;
	info->probed = true;

	LOG_INFO("ACM32P4 SPI NOR JEDEC 0x%06" PRIx32 " size %" PRIu32,
		 info->jedec_id, size);

	acm32p4_xip_restore(bank);
	return ERROR_OK;
}

static int acm32p4_auto_probe(struct flash_bank *bank)
{
	struct acm32p4_flash_bank *info = bank->driver_priv;

	if (info->probed)
		return ERROR_OK;
	return acm32p4_probe(bank);
}

static int acm32p4_erase_one(struct flash_bank *bank, unsigned int sector)
{
	uint32_t offset = bank->sectors[sector].offset;
	uint8_t cmd = acm32p4_erase_cmd_for_offset(offset);
	int timeout_ms = (cmd == ACM32P4_CMD_BE_32K) ?
		ACM32P4_BE_32K_TIMEOUT_MS : ACM32P4_SE_4K_TIMEOUT_MS;
	int r;

	r = acm32p4_xip_disable(bank);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_nor_wren(bank);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_spi_cmd_addr(bank, cmd, offset);
	if (r != ERROR_OK)
		return r;
	r = acm32p4_cs_release(bank);
	if (r != ERROR_OK)
		return r;
	return acm32p4_nor_wait_busy(bank, timeout_ms);
}

static int acm32p4_erase(struct flash_bank *bank, unsigned int first, unsigned int last)
{
	struct target *target = bank->target;
	int r;

	LOG_DEBUG("acm32p4: erase sectors %u..%u", first, last);

	if (target->state != TARGET_HALTED) {
		LOG_ERROR("acm32p4: target not halted");
		return ERROR_TARGET_NOT_HALTED;
	}

	r = acm32p4_auto_probe(bank);
	if (r != ERROR_OK)
		return r;

	if (last < first || last >= bank->num_sectors) {
		LOG_ERROR("acm32p4: flash sector invalid");
		return ERROR_FLASH_SECTOR_INVALID;
	}

	for (unsigned int sector = first; sector <= last; sector++) {
		if (bank->sectors[sector].is_protected) {
			LOG_ERROR("acm32p4: flash sector %u protected", sector);
			return ERROR_FAIL;
		}
	}

	for (unsigned int sector = first; sector <= last; sector++) {
		r = acm32p4_erase_one(bank, sector);
		if (r != ERROR_OK) {
			LOG_ERROR("acm32p4: sector %u erase failed", sector);
			(void)acm32p4_cs_release(bank);
			acm32p4_xip_restore(bank);
			return r;
		}
		bank->sectors[sector].is_erased = 1;
		keep_alive();
	}

	acm32p4_xip_restore(bank);
	return ERROR_OK;
}

static int acm32p4_write(struct flash_bank *bank, const uint8_t *buffer,
			 uint32_t offset, uint32_t count)
{
	struct target *target = bank->target;
	int r;

	LOG_DEBUG("acm32p4: write offset=0x%08" PRIx32 " count=0x%08" PRIx32,
		  offset, count);

	if (target->state != TARGET_HALTED) {
		LOG_ERROR("acm32p4: target not halted");
		return ERROR_TARGET_NOT_HALTED;
	}

	r = acm32p4_auto_probe(bank);
	if (r != ERROR_OK)
		return r;

	if (count == 0)
		return ERROR_OK;

	if (offset + count > bank->size) {
		LOG_ERROR("acm32p4: write past end of flash");
		return ERROR_FLASH_DST_OUT_OF_BANK;
	}

	for (unsigned int sector = 0; sector < bank->num_sectors; sector++) {
		if ((offset < (bank->sectors[sector].offset + bank->sectors[sector].size))
		    && ((offset + count - 1) >= bank->sectors[sector].offset)
		    && bank->sectors[sector].is_protected) {
			LOG_ERROR("acm32p4: flash sector %u protected", sector);
			return ERROR_FAIL;
		}
	}

	r = acm32p4_xip_disable(bank);
	if (r != ERROR_OK)
		return r;

	while (count > 0) {
		uint32_t page_off = offset % ACM32P4_PAGE_SIZE;
		uint32_t chunk = ACM32P4_PAGE_SIZE - page_off;

		if (chunk > count)
			chunk = count;

		r = acm32p4_nor_wren(bank);
		if (r != ERROR_OK)
			goto fail;
		r = acm32p4_spi_cmd_addr(bank, ACM32P4_CMD_PP, offset);
		if (r != ERROR_OK)
			goto fail;
		r = acm32p4_spi_write(bank, buffer, chunk);
		if (r != ERROR_OK) {
			(void)acm32p4_cs_release(bank);
			goto fail;
		}
		r = acm32p4_cs_release(bank);
		if (r != ERROR_OK)
			goto fail;
		r = acm32p4_nor_wait_busy(bank, ACM32P4_PP_TIMEOUT_MS);
		if (r != ERROR_OK)
			goto fail;

		buffer += chunk;
		offset += chunk;
		count -= chunk;
		keep_alive();
	}

	acm32p4_xip_restore(bank);
	return ERROR_OK;

fail:
	(void)acm32p4_cs_release(bank);
	acm32p4_xip_restore(bank);
	return r;
}

/* SPI READ 0x03 fallback when XIP memory map is unavailable. */
static int acm32p4_spi_read_data(struct flash_bank *bank, uint8_t *buffer,
				 uint32_t offset, uint32_t count)
{
	int r;

	r = acm32p4_xip_disable(bank);
	if (r != ERROR_OK)
		return r;

	while (count > 0) {
		uint32_t chunk = count;

		if (chunk > ACM32P4_PAGE_SIZE)
			chunk = ACM32P4_PAGE_SIZE;

		r = acm32p4_spi_cmd_addr(bank, ACM32P4_CMD_READ, offset);
		if (r != ERROR_OK)
			return r;
		r = acm32p4_spi_read(bank, buffer, chunk);
		if (r != ERROR_OK) {
			(void)acm32p4_cs_release(bank);
			return r;
		}
		r = acm32p4_cs_release(bank);
		if (r != ERROR_OK)
			return r;

		buffer += chunk;
		offset += chunk;
		count -= chunk;
		keep_alive();
	}

	return ERROR_OK;
}

static int acm32p4_read(struct flash_bank *bank, uint8_t *buffer,
			uint32_t offset, uint32_t count)
{
	int r;

	r = acm32p4_auto_probe(bank);
	if (r != ERROR_OK)
		return r;

	if (offset + count > bank->size) {
		LOG_ERROR("acm32p4: read past end of flash");
		return ERROR_FLASH_DST_OUT_OF_BANK;
	}

	/* Prefer XIP memory-mapped read via bank->base */
	r = target_read_buffer(bank->target, bank->base + offset, count, buffer);
	if (r == ERROR_OK)
		return ERROR_OK;

	LOG_DEBUG("acm32p4: XIP read failed (%d), falling back to SPI READ", r);

	r = acm32p4_spi_read_data(bank, buffer, offset, count);
	acm32p4_xip_restore(bank);
	return r;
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
	.usage = "flash bank <name> acm32p4 <base> <size> 0 0 <target> [spi7_ph|spi1_pe]",
	.flash_bank_command = acm32p4_flash_bank_command,
	.erase = acm32p4_erase,
	.write = acm32p4_write,
	.read = acm32p4_read,
	.probe = acm32p4_probe,
	.auto_probe = acm32p4_auto_probe,
	.erase_check = default_flash_blank_check,
	.info = get_acm32p4_info,
	.free_driver_priv = default_flash_free_driver_priv,
};
