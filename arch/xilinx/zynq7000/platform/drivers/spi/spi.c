/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#if defined(MR_USE_DRIVER_SPI)
#include <mrX/drivers/spi/mr_spi.h>

/* HardTree compatible */
#define MR_HT_COMPAT                    xlnx_zynq7000_spi
#if MR_HT_HAS_DRIVER()
#include "xparameters.h"
#include "xspips.h"

/* Driver SPI operations */
static mr_err_t spi_configure(const mr_driver_t *drv, mr_uint32_t cs,
                              const mr_spi_config_t *config);
static mr_err_t spi_configuration(const mr_driver_t *drv, mr_uint32_t cs,
                                  mr_spi_config_t *config);
static mr_ssize_t spi_transfer(const mr_driver_t *drv, mr_uint32_t cs,
                               const mr_spi_msg_t *msgs, mr_size_t num);
MR_UNUSED static const mr_spi_ops_t __spi_ops = {
    .configure = spi_configure,
    .configuration = spi_configuration,
    .transfer = spi_transfer,
};

/* SPI controller definition */
#define SPI_CS_COUNT                    (3U)
#define SPI_NO_SELECT                   XSPIPS_CR_SSCTRL_MASK
#define SPI_POLL_LIMIT                  (1000000U)

/* SPI private type */
typedef struct spi_priv {
    mr_uint32_t device_id;
    mr_spi_config_t configs[SPI_CS_COUNT];
    mr_uint32_t prescalers[SPI_CS_COUNT];
} spi_priv_t;

static const XSpiPs_Config *spi_lookup(const spi_priv_t *priv) {
    /* Check parameter */
    if (priv->device_id > MR_UINT16_MAX) {
        return MR_NULL;
    }

    /* Lookup SPI config */
    return XSpiPs_LookupConfig((mr_uint16_t)priv->device_id);
}

static mr_err_t spi_configure(const mr_driver_t *drv, mr_uint32_t cs,
                              const mr_spi_config_t *config) {
    spi_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t prescaler, rate;
    const XSpiPs_Config *hw;

    /* Check parameter */
    if (cs >= SPI_CS_COUNT) {
        return -MR_EINVAL;
    }
    if ((config->clock_rate != 0U)
        && ((config->role != MR_SPI_ROLE_MASTER) || (config->data_bits != 8U)
            || (config->bit_order != MR_SPI_BIT_ORDER_MSB))) {
        return -MR_ENOSYS;
    }

    /* Check SPI resources */
    hw = spi_lookup(priv);
    if ((!hw) || (hw->InputClockHz == 0U)) {
        return -MR_ENODEV;
    }

    /* Find SPI prescaler */
    prescaler = 1U;
    rate = 0U;
    if (config->clock_rate != 0U) {
        for (; prescaler <= XSPIPS_CR_PRESC_MAXIMUM; prescaler++) {
            rate = hw->InputClockHz >> (prescaler + 1U);
            if (rate <= config->clock_rate) {
                break;
            }
        }
        if ((prescaler > XSPIPS_CR_PRESC_MAXIMUM) || (rate == 0U)) {
            return -MR_EINVAL;
        }
    }

    /* Save SPI configuration */
    priv->configs[cs] = *config;
    priv->configs[cs].clock_rate = rate;
    priv->prescalers[cs] = prescaler;
    return 0;
}

static mr_err_t spi_configuration(const mr_driver_t *drv, mr_uint32_t cs,
                                  mr_spi_config_t *config) {
    const spi_priv_t *priv = MR_DRIVER_PRIV(drv);

    /* Check parameter */
    if (cs >= SPI_CS_COUNT) {
        return -MR_EINVAL;
    }

    /* Get SPI configuration */
    *config = priv->configs[cs];
    return 0;
}

static mr_err_t spi_exchange(mr_uint32_t base, mr_uint32_t control,
                             mr_uint8_t tx, mr_uint8_t *rx) {
    mr_uint32_t i, status;

    /* Exchange one frame */
    XSpiPs_WriteReg(base, XSPIPS_TXD_OFFSET, tx);
    XSpiPs_WriteReg(base, XSPIPS_CR_OFFSET, control | XSPIPS_CR_MANSTRT_MASK);
    for (i = 0U; i < SPI_POLL_LIMIT; i++) {
        status = XSpiPs_ReadReg(base, XSPIPS_SR_OFFSET);
        if (status & (XSPIPS_IXR_MODF_MASK | XSPIPS_IXR_RXOVR_MASK)) {
            return -MR_EIO;
        }
        if (status & XSPIPS_IXR_RXNEMPTY_MASK) {
            *rx = (mr_uint8_t)XSpiPs_ReadReg(base, XSPIPS_RXD_OFFSET);
            return 0;
        }
    }
    return -MR_ETIMEDOUT;
}

static mr_err_t spi_message(mr_uint32_t base, mr_uint32_t control,
                            const mr_spi_msg_t *msg) {
    const mr_uint8_t *tx = msg->tx_buf;
    mr_uint8_t *rx = msg->rx_buf;
    mr_uint8_t tx_byte, byte;
    mr_size_t i, size;
    mr_err_t ret;

    /* Transfer frames */
    size = (msg->tx_len > msg->rx_len) ? msg->tx_len : msg->rx_len;
    for (i = 0U; i < size; i++) {
        tx_byte = (tx && (i < msg->tx_len)) ? tx[i] : 0xffU;
        ret = spi_exchange(base, control, tx_byte, &byte);
        if (ret != 0) {
            return ret;
        }
        if (rx && (i < msg->rx_len)) {
            rx[i] = byte;
        }
    }
    return 0;
}

static mr_ssize_t spi_transfer(const mr_driver_t *drv, mr_uint32_t cs,
                               const mr_spi_msg_t *msgs, mr_size_t num) {
    const spi_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t base, control, select;
    const XSpiPs_Config *hw;
    mr_err_t ret;
    mr_size_t i;

    /* Check parameter */
    if ((cs >= SPI_CS_COUNT) || (num > (mr_size_t)MR_SSIZE_MAX)
        || ((!msgs) && (num != 0U))) {
        return -MR_EINVAL;
    }
    if (num == 0U) {
        return 0;
    }

    /* Check SPI resources */
    hw = spi_lookup(priv);
    if ((!hw) || (priv->configs[cs].clock_rate == 0U)) {
        return -MR_ENODEV;
    }

    /* Build transfer control */
    select = SPI_NO_SELECT & ~(1U << (XSPIPS_CR_SSCTRL_SHIFT + cs));
    control = XSPIPS_CR_MSTREN_MASK | XSPIPS_CR_MANSTRTEN_MASK
            | XSPIPS_CR_SSFORCE_MASK
            | (priv->prescalers[cs] << XSPIPS_CR_PRESC_SHIFT);
    if (priv->configs[cs].mode & 1U) {
        control |= XSPIPS_CR_CPHA_MASK;
    }
    if (priv->configs[cs].mode & 2U) {
        control |= XSPIPS_CR_CPOL_MASK;
    }

    /* Init SPI with all chips deselected */
    base = hw->BaseAddress;
    XSpiPs_WriteReg(base, XSPIPS_ER_OFFSET, 0U);
    XSpiPs_WriteReg(base, XSPIPS_IDR_OFFSET, XSPIPS_IXR_DISABLE_ALL_MASK);
    XSpiPs_WriteReg(base, XSPIPS_CR_OFFSET, control | SPI_NO_SELECT);
    XSpiPs_WriteReg(base, XSPIPS_RXWR_OFFSET, 1U);

    /* Drain the full RX FIFO as in the BSP reset sequence (CR#910231) */
    for (i = 0U; i < XSPIPS_FIFO_DEPTH; i++) {
        XSpiPs_ReadReg(base, XSPIPS_RXD_OFFSET);
    }
    XSpiPs_WriteReg(base, XSPIPS_SR_OFFSET, XSPIPS_IXR_WR_TO_CLR_MASK);
    if (XSpiPs_ReadReg(base, XSPIPS_SR_OFFSET) & XSPIPS_IXR_RXNEMPTY_MASK) {
        return -MR_EIO;
    }

    /* Hold CS across message array */
    XSpiPs_WriteReg(base, XSPIPS_ER_OFFSET, XSPIPS_ER_ENABLE_MASK);
    XSpiPs_WriteReg(base, XSPIPS_CR_OFFSET, control | select);

    /* Transfer messages */
    for (i = 0U; i < num; i++) {
        ret = spi_message(base, control | select, &msgs[i]);
        if (ret != 0) {
            break;
        }
    }

    /* Deselect chip */
    XSpiPs_WriteReg(base, XSPIPS_CR_OFFSET, control | SPI_NO_SELECT);
    XSpiPs_WriteReg(base, XSPIPS_ER_OFFSET, 0U);
    if (ret != 0) {
        XSpiPs_ResetHw(base);
    }

    /* Return transferred messages */
    return (ret == 0) ? (mr_ssize_t)num : ret;
}

/* Instance install */
#define ZYNQ_SPI_INSTALL(_id, _ops)                                            \
    static spi_priv_t MR_CAT(__spi_priv_, _id) = {                             \
        .device_id = MR_HT_DRIVER_PROP(_id, xlnx_device_id),                   \
    };                                                                         \
    MR_HT_SPI_INSTALL(_id, &MR_CAT(__spi_priv_, _id), _ops)
MR_HT_DRIVER_FOREACH(ZYNQ_SPI_INSTALL, &__spi_ops);
#endif /* MR_HT_HAS_DRIVER() */
#endif /* defined(MR_USE_DRIVER_SPI) */
