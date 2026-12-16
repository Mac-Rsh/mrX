/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2026-11-25        MacRsh        First version
 */

#ifndef __MR_WIN_SIM_H__
#define __MR_WIN_SIM_H__

#include <mrX/mr_config.h>
#include <mrX/libc/mr_errno.h>
#include <mrX/libc/mr_types.h>
#include <mrX/kernel/mr_spinlock.h>
#if defined(MR_USE_DRIVER_UART)
#include <mrX/drivers/uart/mr_uart.h>
#endif /* defined(MR_USE_DRIVER_UART) */
#if defined(MR_USE_DRIVER_FLASH)
#include <mrX/drivers/flash/mr_flash.h>
#include <stdio.h>
#endif /* defined(MR_USE_DRIVER_FLASH) */
#if defined(MR_USE_DRIVER_GPIO)
#include <mrX/drivers/gpio/mr_gpio.h>
#endif /* defined(MR_USE_DRIVER_GPIO) */
#if defined(MR_USE_DRIVER_ADC)
#include <mrX/drivers/adc/mr_adc.h>
#endif /* defined(MR_USE_DRIVER_ADC) */
#if defined(MR_USE_DRIVER_CAN)
#include <mrX/drivers/can/mr_can.h>
#endif /* defined(MR_USE_DRIVER_CAN) */
#if defined(MR_USE_DRIVER_I2C)
#include <mrX/drivers/i2c/mr_i2c.h>
#endif /* defined(MR_USE_DRIVER_I2C) */
#if defined(MR_USE_DRIVER_SPI)
#include <mrX/drivers/spi/mr_spi.h>
#endif /* defined(MR_USE_DRIVER_SPI) */

#ifdef __cplusplus
extern "C" {
#endif /* __cplusplus */

/**
 * @addtogroup Platform-Win-Sim
 * @{
 */

#if defined(MR_USE_DRIVER_UART)
/* UART ring buffer size fallback */
#ifndef MR_CFG_WIN_UART_RX_BUF_SIZE
#define MR_CFG_WIN_UART_RX_BUF_SIZE     (4096U)
#endif /* MR_CFG_WIN_UART_RX_BUF_SIZE */

/* Windows UART simulation backend mode */
typedef enum mr_sim_uart_mode {
    MR_SIM_UART_MODE_STDIO = 0,
    MR_SIM_UART_MODE_TCP = 1,
    MR_SIM_UART_MODE_MEM = 2,
} mr_sim_uart_mode_t;

/* Windows UART simulation configuration */
typedef struct mr_sim_uart_config {
    mr_sim_uart_mode_t mode;
    const char *host;                   /**< IPv4 address; NULL uses loopback */
    mr_uint16_t port;                   /**< TCP port; 0 binds automatically. */
} mr_sim_uart_config_t;

/* Windows UART simulation instance */
typedef struct mr_sim_uart {
    mr_uart_data_t data;
    const mr_driver_t *drv;
    mr_uart_config_t uart_cfg;
    mr_sim_uart_config_t sim_cfg;
    mr_uint32_t event_mask;
    mr_spinlock_t lock;

    /* RX ring and memory-mode TX ring */
    mr_uint8_t rx_buf[MR_CFG_WIN_UART_RX_BUF_SIZE];
    mr_size_t rx_head;
    mr_size_t rx_tail;
    mr_size_t rx_count;
    mr_uint8_t tx_buf[MR_CFG_WIN_UART_RX_BUF_SIZE];
    mr_size_t tx_head;
    mr_size_t tx_tail;
    mr_size_t tx_count;

    /* Host backend state */
    mr_bool_t started;
    volatile LONG running;
    HANDLE thread;
#if defined(MR_USE_WIN_UART_TCP)
    SOCKET listen_sock;
    SOCKET client_sock;
    mr_uint16_t bound_port;
#endif /* defined(MR_USE_WIN_UART_TCP) */
#if defined(MR_USE_DRIVER_UART_STREAM)
    /* Caller-owned stream buffers and byte offsets */
    mr_uint8_t *rx_stream_buf;
    mr_size_t rx_stream_size;
    mr_size_t rx_stream_pos;
    mr_bool_t rx_stream_circular;
    mr_bool_t rx_stream_busy;
    const mr_uint8_t *tx_stream_buf;
    mr_size_t tx_stream_size;
    mr_size_t tx_stream_pos;
    mr_bool_t tx_stream_circular;
    mr_bool_t tx_stream_busy;
#endif /* defined(MR_USE_DRIVER_UART_STREAM) */
} mr_sim_uart_t;

/**
 * @brief This function initializes a simulated UART and starts its backend.
 *
 * @param drv The driver object to initialize.
 * @param sim The caller-owned simulation instance.
 * @param cfg The backend configuration, or MR_NULL for stdio.
 * @return 0 on success, or a negative error code.
 *
 * @note Keep the instance and any configured host string valid until deinit.
 */
extern mr_err_t mr_sim_uart_init(mr_driver_t *drv, mr_sim_uart_t *sim,
                                 const mr_sim_uart_config_t *cfg);

/**
 * @brief This function stops the UART backend and releases the driver.
 *
 * @param drv The simulated UART driver.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_uart_deinit(mr_driver_t *drv);

/**
 * @brief This function injects bytes into the UART receive path.
 *
 * @param drv The simulated UART driver.
 * @param buf The input bytes.
 * @param size The number of bytes to inject.
 * @return The number of bytes accepted, or a negative error code.
 *
 * @note An active RX stream receives the bytes instead of the polling ring.
 */
extern mr_ssize_t mr_sim_uart_rx_push(mr_driver_t *drv, const void *buf,
                                      mr_size_t size);

/**
 * @brief This function drains bytes written to the memory-mode TX ring.
 *
 * @param drv The simulated UART driver.
 * @param buf The destination buffer.
 * @param size The maximum number of bytes to read.
 * @return The number of bytes read, or a negative error code.
 */
extern mr_ssize_t mr_sim_uart_tx_pop(mr_driver_t *drv, void *buf,
                                     mr_size_t size);

#if defined(MR_USE_WIN_UART_TCP)
/**
 * @brief This function gets the TCP listener's bound port.
 *
 * @param drv The simulated UART driver.
 * @return The bound port, or 0 if unavailable.
 */
extern mr_uint16_t mr_sim_uart_tcp_port(mr_driver_t *drv);

/**
 * @brief This function checks whether the TCP UART has an active client.
 *
 * @param drv The simulated UART driver.
 * @return MR_TRUE if connected, otherwise MR_FALSE.
 */
extern mr_bool_t mr_sim_uart_tcp_connected(mr_driver_t *drv);
#endif /* defined(MR_USE_WIN_UART_TCP) */
#endif /* defined(MR_USE_DRIVER_UART) */

#if defined(MR_USE_DRIVER_FLASH)
/**
 * @brief Callback invoked after a simulated FLASH power loss.
 *
 * @param drv The simulated FLASH driver.
 * @param user_data The context supplied when arming the fault.
 *
 * @note The simulator releases its lock before calling this function.
 */
typedef void (*mr_sim_flash_power_loss_cb_t)(mr_driver_t *drv, void *user_data);

/* Windows FLASH simulation configuration */
typedef struct mr_sim_flash_config {
    const char *path;
    mr_uint64_t size;
    mr_uint32_t erase_size;
    mr_uint32_t program_size;
    mr_uint32_t page_size;
    mr_uint8_t erased_byte;
    mr_bool_t strict;
} mr_sim_flash_config_t;

/* Windows FLASH simulation instance */
typedef struct mr_sim_flash {
    mr_flash_data_t data;
    mr_sim_flash_config_t cfg;
    FILE *fp;
    mr_spinlock_t lock;

    /* One-shot power-loss state */
    mr_bool_t power_loss_armed;
    mr_bool_t power_loss_triggered;
    mr_uint32_t power_loss_countdown;
    mr_size_t power_loss_partial;
    mr_sim_flash_power_loss_cb_t power_loss_cb;
    void *power_loss_user_data;
} mr_sim_flash_t;

/**
 * @brief This function initializes a file-backed FLASH driver.
 *
 * @param drv The driver object to initialize.
 * @param sim The caller-owned simulation instance.
 * @param cfg The simulation configuration, or MR_NULL for defaults.
 * @return 0 on success, or a negative error code.
 *
 * @note Keep the instance and any configured path string valid until deinit.
 */
extern mr_err_t mr_sim_flash_init(mr_driver_t *drv, mr_sim_flash_t *sim,
                                  const mr_sim_flash_config_t *cfg);

/**
 * @brief This function closes the backing file and releases the FLASH driver.
 *
 * @param drv The simulated FLASH driver.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_flash_deinit(mr_driver_t *drv);

/**
 * @brief This function fills the simulated FLASH with its erased value.
 *
 * @param drv The simulated FLASH driver.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_flash_reset(mr_driver_t *drv);

/**
 * @brief This function arms a one-shot FLASH power-loss fault.
 *
 * @param drv The simulated FLASH driver.
 * @param op_countdown The number of program/erase operations to skip;
 *                     0 triggers on the next operation.
 * @param partial_bytes The maximum prefix to program or erase on trigger.
 * @param cb The callback to invoke after triggering, or MR_NULL.
 * @param user_data The callback context.
 * @return 0 on success, or a negative error code.
 *
 * @note The interrupted operation returns -MR_EIO if the callback returns.
 */
extern mr_err_t mr_sim_flash_power_loss_arm(mr_driver_t *drv,
                                            mr_uint32_t op_countdown,
                                            mr_size_t partial_bytes,
                                            mr_sim_flash_power_loss_cb_t cb,
                                            void *user_data);

/**
 * @brief This function cancels a pending power-loss fault.
 *
 * @param drv The simulated FLASH driver.
 *
 * @note The latched trigger status is preserved.
 */
extern void mr_sim_flash_power_loss_disarm(mr_driver_t *drv);

/**
 * @brief This function gets the latched power-loss status.
 *
 * @param drv The simulated FLASH driver.
 * @return MR_TRUE if triggered, otherwise MR_FALSE.
 */
extern mr_bool_t mr_sim_flash_power_loss_triggered(mr_driver_t *drv);
#endif /* defined(MR_USE_DRIVER_FLASH) */

#if defined(MR_USE_DRIVER_GPIO)
/* Windows GPIO simulation instance */
typedef struct mr_sim_gpio {
    mr_gpio_data_t data;
    mr_spinlock_t lock;
    mr_gpio_config_t configs[32];
    mr_uint32_t out_mask;
    mr_uint32_t in_mask;
    mr_uint32_t event_enabled_mask;
    mr_waitable_t events[32];
    mr_bool_t events_inited;
} mr_sim_gpio_t;

/**
 * @brief This function initializes a simulated GPIO port.
 *
 * @param drv The driver object to initialize.
 * @param sim The caller-owned simulation instance.
 * @param exist_mask The mask of available pins.
 * @param invert_mask The mask of pins with inverted logical polarity.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_gpio_init(mr_driver_t *drv, mr_sim_gpio_t *sim,
                                 mr_uint32_t exist_mask,
                                 mr_uint32_t invert_mask);

/**
 * @brief This function drives a simulated GPIO input.
 *
 * @param drv The simulated GPIO driver.
 * @param pin The pin number.
 * @param value The raw input level (zero is low, nonzero is high).
 * @return 0 on success, or a negative error code.
 *
 * @note An enabled EXTI event is raised synchronously if the trigger matches.
 */
extern mr_err_t mr_sim_gpio_set(mr_driver_t *drv, mr_uint32_t pin,
                                mr_uint8_t value);

/**
 * @brief This function reads the raw GPIO level for the configured pin mode.
 *
 * @param drv The simulated GPIO driver.
 * @param pin The pin number.
 * @param value The destination for the input level or output latch.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_gpio_get(mr_driver_t *drv, mr_uint32_t pin,
                                mr_uint8_t *value);

/**
 * @brief This function drives all available GPIO inputs in pin order.
 *
 * @param drv The simulated GPIO driver.
 * @param mask The raw input levels.
 * @return 0 on success, or a negative error code.
 *
 * @note EXTI trigger conditions are evaluated separately for each pin.
 */
extern mr_err_t mr_sim_gpio_port_set(mr_driver_t *drv, mr_uint32_t mask);

/**
 * @brief This function reads the raw levels of available GPIO pins.
 *
 * @param drv The simulated GPIO driver.
 * @param mask The destination for the port mask, with unavailable pins cleared.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_gpio_port_get(mr_driver_t *drv, mr_uint32_t *mask);
#endif /* defined(MR_USE_DRIVER_GPIO) */

#if defined(MR_USE_DRIVER_ADC)
/* Windows ADC simulation instance */
typedef struct mr_sim_adc {
    mr_adc_data_t data;
    mr_spinlock_t lock;
    mr_adc_config_t configs[32];
    mr_uint32_t values[32];
    mr_uint32_t event_mask;
#if defined(MR_USE_DRIVER_ADC_STREAM)
    mr_adc_seq_t stream_seq;
    mr_adc_stream_config_t stream_cfg;
    mr_size_t stream_offset;
    mr_bool_t stream_busy;
    mr_bool_t stream_half_sent;
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */
} mr_sim_adc_t;

/**
 * @brief This function initializes a simulated ADC.
 *
 * @param drv The driver object to initialize.
 * @param sim The caller-owned simulation instance.
 * @param ref_internal The internal reference in mV, or 0 for 3300 mV.
 * @param exist_mask The mask of available channels.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_adc_init(mr_driver_t *drv, mr_sim_adc_t *sim,
                                mr_uint16_t ref_internal,
                                mr_uint32_t exist_mask);

/**
 * @brief This function sets the raw value for subsequent ADC samples.
 *
 * @param drv The simulated ADC driver.
 * @param channel The channel number.
 * @param raw The raw value, before masking to a sampling resolution.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_adc_set(mr_driver_t *drv, mr_uint32_t channel,
                               mr_uint32_t raw);

/**
 * @brief This function reads the raw value latched for an ADC channel.
 *
 * @param drv The simulated ADC driver.
 * @param channel The channel number.
 * @param raw The destination for the raw value.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_adc_get(mr_driver_t *drv, mr_uint32_t channel,
                               mr_uint32_t *raw);

/**
 * @brief This function sets an ADC value in millivolts.
 *
 * @param drv The simulated ADC driver.
 * @param channel The channel number.
 * @param mv The nonnegative input voltage in mV.
 * @param resolution The sample width in bits (1 to 32).
 * @return 0 on success, or a negative error code.
 *
 * @note The result is scaled by the internal reference and saturated.
 */
extern mr_err_t mr_sim_adc_set_millivolt(mr_driver_t *drv, mr_uint32_t channel,
                                         mr_int32_t mv, mr_uint8_t resolution);

#if defined(MR_USE_DRIVER_ADC_STREAM)
/**
 * @brief This function advances an active ADC stream by one scan frame.
 *
 * @param drv The simulated ADC driver.
 * @return 0 on success, -MR_EBUSY if inactive, or another negative error code.
 *
 * @note Subscribed half/full events are raised when the frame reaches the
 * corresponding buffer boundary.
 */
extern mr_err_t mr_sim_adc_stream_step(mr_driver_t *drv);
#endif /* defined(MR_USE_DRIVER_ADC_STREAM) */
#endif /* defined(MR_USE_DRIVER_ADC) */

#if defined(MR_USE_DRIVER_CAN)
/* Virtual CAN controller capacity */
#define MR_SIM_CAN_FRAME_MAX            (16U)
#define MR_SIM_CAN_FILTER_MAX           (16U)

/* Windows virtual CAN controller */
typedef struct mr_sim_can {
    mr_can_data_t data;
    mr_spinlock_t lock;
    mr_can_config_t cfg;
    mr_uint32_t events;
    mr_can_filter_t filters[MR_SIM_CAN_FILTER_MAX];
    mr_bool_t filter_used[MR_SIM_CAN_FILTER_MAX];
    mr_can_frame_t rx[MR_SIM_CAN_FRAME_MAX];
    mr_can_frame_t tx[MR_SIM_CAN_FRAME_MAX];
    mr_size_t rx_count;
    mr_size_t tx_count;
} mr_sim_can_t;

/**
 * @brief This function initializes a stopped CAN controller.
 *
 * @param drv The CAN driver.
 * @param sim The simulated controller.
 * @return 0 on success, a negative error code on failure.
 */
extern mr_err_t mr_sim_can_init(mr_driver_t *drv, mr_sim_can_t *sim);

/**
 * @brief This function injects a CAN frame through the receive filters.
 *
 * @param drv The simulated CAN driver.
 * @param frame The incoming frame.
 * @return 1 if accepted, 0 if filtered, a negative error code on failure.
 */
extern mr_ssize_t mr_sim_can_rx_push(mr_driver_t *drv,
                                     const mr_can_frame_t *frame);

/**
 * @brief This function completes the oldest pending CAN transmission.
 *
 * @param drv The simulated CAN driver.
 * @param frame The transmitted frame.
 * @return 1 on success, 0 if empty, a negative error code on failure.
 */
extern mr_ssize_t mr_sim_can_tx_pop(mr_driver_t *drv, mr_can_frame_t *frame);
#endif /* defined(MR_USE_DRIVER_CAN) */

#if defined(MR_USE_DRIVER_I2C)
/* Virtual I2C device table capacity */
#define MR_SIM_I2C_DEV_MAX              (16U)

/**
 * @brief Callback for a segment addressed to a virtual I2C device.
 *
 * @param priv The device context.
 * @param msgs The messages grouped up to STOP or an address change.
 * @param num The number of messages in the segment.
 * @return 0 on success, or a negative error code.
 */
typedef mr_err_t (*mr_sim_i2c_dev_xfer_t)(void *priv, const mr_i2c_msg_t *msgs,
                                          mr_size_t num);

/* Virtual I2C fake device descriptor */
typedef struct mr_sim_i2c_dev {
    mr_uint16_t addr;
    mr_bool_t addr10;
    mr_sim_i2c_dev_xfer_t transfer;
    void *priv;
} mr_sim_i2c_dev_t;

/* Windows virtual I2C bus instance */
typedef struct mr_sim_i2c {
    mr_i2c_data_t data;
    mr_spinlock_t lock;
    mr_i2c_config_t cfg;
    mr_sim_i2c_dev_t devs[MR_SIM_I2C_DEV_MAX];
    mr_bool_t dev_used[MR_SIM_I2C_DEV_MAX];
} mr_sim_i2c_t;

/* Ready-to-use fake I2C EEPROM device */
typedef struct mr_sim_i2c_eeprom {
    mr_uint8_t *mem;
    mr_size_t size;
    mr_uint8_t addr_bytes;
    mr_size_t cursor;
} mr_sim_i2c_eeprom_t;

/**
 * @brief This function initializes a simulated I2C master bus.
 *
 * @param drv The driver object to initialize.
 * @param sim The caller-owned simulation instance.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_i2c_init(mr_driver_t *drv, mr_sim_i2c_t *sim);

/**
 * @brief This function attaches a virtual device to an I2C address.
 *
 * @param drv The simulated I2C driver.
 * @param dev The device descriptor to copy.
 * @return 0 on success, or a negative error code.
 *
 * @note Keep the device context valid for any in-flight transfer.
 */
extern mr_err_t mr_sim_i2c_attach(mr_driver_t *drv,
                                  const mr_sim_i2c_dev_t *dev);

/**
 * @brief This function removes a virtual I2C device from the bus.
 *
 * @param drv The simulated I2C driver.
 * @param addr The device address.
 * @param addr10 MR_TRUE for 10-bit addressing, MR_FALSE for 7-bit addressing.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_i2c_detach(mr_driver_t *drv, mr_uint16_t addr,
                                  mr_bool_t addr10);

/**
 * @brief This function attaches a virtual EEPROM to the I2C bus.
 *
 * @param drv The simulated I2C driver.
 * @param eeprom The caller-owned EEPROM state.
 * @param addr The 7-bit bus address.
 * @param mem The caller-owned backing buffer.
 * @param size The backing buffer size in bytes.
 * @param addr_bytes The number of EEPROM address bytes (1 or 2).
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_i2c_eeprom_attach(mr_driver_t *drv,
                                         mr_sim_i2c_eeprom_t *eeprom,
                                         mr_uint16_t addr, mr_uint8_t *mem,
                                         mr_size_t size, mr_uint8_t addr_bytes);
#endif /* defined(MR_USE_DRIVER_I2C) */

#if defined(MR_USE_DRIVER_SPI)
/* Virtual SPI chip-select table capacity */
#define MR_SIM_SPI_CS_MAX               (16U)

/**
 * @brief Callback for a transfer to a virtual SPI device.
 *
 * @param priv The device context.
 * @param msgs The messages for one transfer on the selected chip select.
 * @param num The number of messages.
 * @return 0 on success, or a negative error code.
 */
typedef mr_err_t (*mr_sim_spi_dev_xfer_t)(void *priv, const mr_spi_msg_t *msgs,
                                          mr_size_t num);

/* Virtual SPI fake device descriptor */
typedef struct mr_sim_spi_dev {
    mr_uint32_t cs;
    mr_sim_spi_dev_xfer_t transfer;
    void *priv;
} mr_sim_spi_dev_t;

/* Windows virtual SPI bus instance */
typedef struct mr_sim_spi {
    mr_spi_data_t data;
    mr_spinlock_t lock;
    mr_uint32_t cs_num;
    mr_spi_config_t configs[MR_SIM_SPI_CS_MAX];
    mr_sim_spi_dev_t devs[MR_SIM_SPI_CS_MAX];
    mr_bool_t dev_used[MR_SIM_SPI_CS_MAX];
} mr_sim_spi_t;

/* Ready-to-use fake SPI EEPROM device (25LCxx / AT25 style) */
typedef struct mr_sim_spi_eeprom {
    mr_uint8_t *mem;
    mr_size_t size;
    mr_uint8_t addr_bytes;
    mr_bool_t write_enable;
} mr_sim_spi_eeprom_t;

/**
 * @brief This function initializes a simulated SPI master bus.
 *
 * @param drv The driver object to initialize.
 * @param sim The caller-owned simulation instance.
 * @param cs_num The number of chip selects, from 1 through MR_SIM_SPI_CS_MAX.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_spi_init(mr_driver_t *drv, mr_sim_spi_t *sim,
                                mr_uint32_t cs_num);

/**
 * @brief This function attaches a virtual SPI device to a chip select.
 *
 * @param drv The simulated SPI driver.
 * @param dev The device descriptor to copy.
 * @return 0 on success, or a negative error code.
 *
 * @note Keep the device context valid for any in-flight transfer.
 */
extern mr_err_t mr_sim_spi_attach(mr_driver_t *drv,
                                  const mr_sim_spi_dev_t *dev);

/**
 * @brief This function removes the virtual device on a SPI chip select.
 *
 * @param drv The simulated SPI driver.
 * @param cs The chip-select number.
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_spi_detach(mr_driver_t *drv, mr_uint32_t cs);

/**
 * @brief This function attaches a virtual EEPROM to the SPI bus.
 *
 * @param drv The simulated SPI driver.
 * @param eeprom The caller-owned EEPROM state.
 * @param cs The chip-select number.
 * @param mem The caller-owned backing buffer.
 * @param size The backing buffer size in bytes.
 * @param addr_bytes The number of EEPROM address bytes (1 or 2).
 * @return 0 on success, or a negative error code.
 */
extern mr_err_t mr_sim_spi_eeprom_attach(mr_driver_t *drv,
                                         mr_sim_spi_eeprom_t *eeprom,
                                         mr_uint32_t cs, mr_uint8_t *mem,
                                         mr_size_t size, mr_uint8_t addr_bytes);
#endif /* defined(MR_USE_DRIVER_SPI) */

/** @} */

#ifdef __cplusplus
}
#endif /* __cplusplus */

#endif /* __MR_WIN_SIM_H__ */
