#ifndef MR_CI_STM32_BOARD_H
#define MR_CI_STM32_BOARD_H

/* Compile-only fixtures: the clock functions are provided by a real board. */
void board_gpioa_clock_enable(void);
void board_gpiob_clock_enable(void);
void board_gpioc_clock_enable(void);
void board_dma1_clock_enable(void);
void board_usart2_clock_enable(void);
void board_spi1_clock_enable(void);
void board_i2c1_clock_enable(void);
void board_tim2_clock_enable(void);
void board_tim3_clock_enable(void);
void board_adc1_clock_enable(void);
void board_dac_clock_enable(void);
void board_eth_clock_enable(void);

#endif
