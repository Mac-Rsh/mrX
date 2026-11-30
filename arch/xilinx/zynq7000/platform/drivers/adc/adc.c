/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/platform/mr_platform.h>
#if defined(MR_USE_DRIVER_ADC)
#include <mrX/drivers/adc/mr_adc.h>
#include <mrX/port/mr_port_clock.h>
#include <mrX/libc/mr_string.h>

/* HardTree compatible */
#define MR_HT_COMPAT                    xlnx_zynq7000_xadc
#if MR_HT_HAS_DRIVER()
#include "xparameters.h"
#include "xadcps.h"

/* Driver ADC operations */
static mr_err_t xadc_channel_configure(const mr_driver_t *drv,
                                       mr_uint32_t channel,
                                       const mr_adc_config_t *config);
static mr_err_t xadc_channel_configuration(const mr_driver_t *drv,
                                           mr_uint32_t channel,
                                           mr_adc_config_t *config);
static mr_ssize_t xadc_read(const mr_driver_t *drv, mr_adc_seq_t *seq);
MR_UNUSED static const mr_adc_ops_t __xadc_ops = {
    .channel_configure = xadc_channel_configure,
    .channel_configuration = xadc_channel_configuration,
    .read = xadc_read,
};

/* XADC channel and clock definition */
#define XADC_INPUTS                     (0xffff0000U | (1U << XADCPS_CH_VPVN))
#define XADC_MONITORS                                                          \
    ((1U << XADCPS_CH_TEMP) | (1U << XADCPS_CH_VCCINT)                         \
     | (1U << XADCPS_CH_VCCAUX) | (1U << XADCPS_CH_VCCPINT)                    \
     | (1U << XADCPS_CH_VCCPAUX) | (1U << XADCPS_CH_VCCPDRO))
#define XADC_TARGET_HZ                  (1000000U)
#define XADC_RESOLUTION                 (12U)
#define XADC_SETTLE_CYCLES              (128U)

/* XADC private type */
typedef struct xadc_priv {
    mr_uint32_t device_id, dclk_hz;
    mr_uint32_t channels;
    mr_uint32_t differential;
    XAdcPs adc;
} xadc_priv_t;

static mr_err_t xadc_init(xadc_priv_t *priv) {
    XAdcPs_Config *hw;

    /* Check ADC state */
    if (priv->adc.IsReady == XIL_COMPONENT_IS_READY) {
        return 0;
    }

    /* Check parameter */
    if ((priv->device_id > MR_UINT16_MAX) || (priv->dclk_hz == 0U)
        || (priv->dclk_hz > XADC_TARGET_HZ * XADCPS_CFR2_CD_MAX)) {
        return -MR_EINVAL;
    }

    /* Check ADC resources */
    hw = XAdcPs_LookupConfig((mr_uint16_t)priv->device_id);
    if (!hw) {
        return -MR_ENODEV;
    }

    /* Init ADC */
    if (XAdcPs_CfgInitialize(&priv->adc, hw, hw->BaseAddress) != XST_SUCCESS) {
        return -MR_EIO;
    }
    return 0;
}

static mr_err_t xadc_channel_configure(const mr_driver_t *drv,
                                       mr_uint32_t channel,
                                       const mr_adc_config_t *config) {
    xadc_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t bit;

    /* Check parameter */
    if ((channel >= 32U) || ((priv->channels & (1U << channel)) == 0U)) {
        return -MR_EINVAL;
    }
    if ((config->ref != MR_ADC_REF_INTERNAL)
        || (config->gain != MR_ADC_GAIN_1)) {
        return -MR_ENOSYS;
    }
    bit = 1U << channel;
    if ((XADC_MONITORS & bit) && (config->diff != MR_ADC_DIFF_SINGLE)) {
        return -MR_ENOSYS;
    }

    /* Save channel configuration */
    if (config->diff == MR_ADC_DIFF_DIFF) {
        priv->differential |= bit;
    } else {
        priv->differential &= ~bit;
    }
    return 0;
}

static mr_err_t xadc_channel_configuration(const mr_driver_t *drv,
                                           mr_uint32_t channel,
                                           mr_adc_config_t *config) {
    const xadc_priv_t *priv = MR_DRIVER_PRIV(drv);

    /* Check parameter */
    if ((channel >= 32U) || ((priv->channels & (1U << channel)) == 0U)) {
        return -MR_EINVAL;
    }

    /* Get channel configuration */
    config->diff = (priv->differential & (1U << channel)) ? MR_ADC_DIFF_DIFF
                                                          : MR_ADC_DIFF_SINGLE;
    config->ref = MR_ADC_REF_INTERNAL;
    config->gain = MR_ADC_GAIN_1;
    return 0;
}

static mr_ssize_t xadc_read(const mr_driver_t *drv, mr_adc_seq_t *seq) {
    xadc_priv_t *priv = MR_DRIVER_PRIV(drv);
    mr_uint32_t div, us, channel, bit;
    mr_uint64_t numerator;
    mr_uint16_t sample;
    mr_uint8_t *buf;
    mr_size_t count;
    mr_err_t ret;

    /* Check sequence */
    if ((seq->channels == 0U) || (seq->size == 0U)) {
        return 0;
    }
    if ((seq->resolution != XADC_RESOLUTION) || (seq->oversample != 0U)) {
        return -MR_ENOSYS;
    }

    if ((seq->channels & ~priv->channels) != 0U) {
        return -MR_EINVAL;
    }

    /* Check sequence buffer */
    if (seq->size < sizeof(sample)) {
        return 0;
    }
    if ((!seq->buf) || (seq->size > (mr_size_t)MR_SSIZE_MAX)) {
        return -MR_EINVAL;
    }

    /* Init ADC */
    ret = xadc_init(priv);
    if (ret != 0) {
        return ret;
    }

    /* Configure ADC clock */
    div = (priv->dclk_hz + XADC_TARGET_HZ - 1U) / XADC_TARGET_HZ;
    if (div < XADCPS_CFR2_CD_MIN) {
        div = XADCPS_CFR2_CD_MIN;
    }
    numerator = (mr_uint64_t)div * XADC_SETTLE_CYCLES * 1000000U;
    numerator += priv->dclk_hz - 1U;
    us = (mr_uint32_t)(numerator / priv->dclk_hz);
    XAdcPs_SetAdcClkDivisor(&priv->adc, (mr_uint8_t)div);
    XAdcPs_SetAvg(&priv->adc, XADCPS_AVG_0_SAMPLES);

    /* Read channel sequence */
    XAdcPs_SetSequencerMode(&priv->adc, XADCPS_SEQ_MODE_SINGCHAN);
    buf = seq->buf;
    count = 0U;
    while ((seq->size - count) >= sizeof(sample)) {
        for (channel = 0U; channel < 32U; channel++) {
            bit = 1U << channel;
            if (!(seq->channels & bit)) {
                continue;
            }
            if (XAdcPs_SetSingleChParams(&priv->adc, (mr_uint8_t)channel,
                                         (XADC_INPUTS & bit) != 0U, 0,
                                         (priv->differential & bit) != 0U)
                != XST_SUCCESS) {
                ret = -MR_EIO;
                goto _exit;
            }

            /* Wait for previous and current conversion to settle */
            mr_port_clock_busy_wait(us);
            sample = XAdcPs_GetAdcData(&priv->adc, (mr_uint8_t)channel) >> 4U;
            mr_memcpy(&buf[count], &sample, sizeof(sample));
            count += sizeof(sample);
            if ((seq->size - count) < sizeof(sample)) {
                break;
            }
        }
    }
_exit:
    /* Restore safe sequencer mode */
    XAdcPs_SetSequencerMode(&priv->adc, XADCPS_SEQ_MODE_SAFE);
    return (count != 0U) ? (mr_ssize_t)count : ret;
}

/* Instance install */
#define ZYNQ_XADC_CHANNELS(_id)                                                \
    (MR_HT_DRIVER_PROP(_id, exist_mask) & (XADC_INPUTS | XADC_MONITORS))
#define ZYNQ_XADC_INSTALL(_id, _ops)                                           \
    static xadc_priv_t MR_CAT(__xadc_priv_, _id) = {                           \
        .device_id = MR_HT_DRIVER_PROP(_id, xlnx_device_id),                   \
        .dclk_hz = MR_HT_DRIVER_PROP(_id, xlnx_dclk_hz),                       \
        .channels = ZYNQ_XADC_CHANNELS(_id),                                   \
    };                                                                         \
    static mr_adc_data_t MR_CAT(__xadc_data_, _id)                             \
        = MR_ADC_DATA_INIT(MR_HT_DRIVER_PROP_OR(_id, ref_internal, 1000U),     \
                           ZYNQ_XADC_CHANNELS(_id));                           \
    MR_HT_DRIVER_INSTALL(_id, MR_DRIVER_CLAZZES_STATIK(adc),                   \
                         MR_DRIVER_TYPE_ADC, &MR_CAT(__xadc_data_, _id),       \
                         &MR_CAT(__xadc_priv_, _id), _ops)
MR_HT_DRIVER_FOREACH(ZYNQ_XADC_INSTALL, &__xadc_ops);
#endif /* MR_HT_HAS_DRIVER() */
#endif /* defined(MR_USE_DRIVER_ADC) */
