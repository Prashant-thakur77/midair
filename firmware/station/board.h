/* Station box pin map (NUCLEO-H743ZI2). See hardware/WIRING.md.
 *
 * ADC channel numbers come from the STM32H743 datasheet pin tables; check
 * each against the board user manual (UM2407, Zio and morpho connectors)
 * before wiring. Nothing here has been run on a board yet. */
#ifndef MIDAIR_BOARD_H
#define MIDAIR_BOARD_H

/* Source: DRV8313 IN1..3 from TIM1 CH1..3 (Zio D6, D5, D3), AF1 */
#define PWM_PORT GPIOE
#define PWM_PINS (GPIO_PIN_9 | GPIO_PIN_11 | GPIO_PIN_13)
/* DRV8313 nSLEEP (D8) and EN1..3 tied together (D7): both high = source on */
#define DRV_NSLEEP_PORT GPIOF
#define DRV_NSLEEP_PIN GPIO_PIN_12
#define DRV_EN_PORT GPIOF
#define DRV_EN_PIN GPIO_PIN_13

/* Breaker: main relay (D10) and probe relay through 100 ohm (D9), high = closed */
#define RELAY_MAIN_PORT GPIOD
#define RELAY_MAIN_PIN GPIO_PIN_14
#define RELAY_PROBE_PORT GPIOD
#define RELAY_PROBE_PIN GPIO_PIN_15

/* Inputs with EXTI: hardwired line from the Pi's opto (D4) and the break wire (D2, pull-up, opens on break) */
#define HWLINE_PORT GPIOF
#define HWLINE_PIN GPIO_PIN_14
#define BREAK_PORT GPIOF
#define BREAK_PIN GPIO_PIN_15

/* Board LEDs: green = closed, yellow = alarm, red = open */
#define LED_GREEN_PORT GPIOB
#define LED_GREEN_PIN GPIO_PIN_0
#define LED_YELLOW_PORT GPIOE
#define LED_YELLOW_PIN GPIO_PIN_1
#define LED_RED_PORT GPIOB
#define LED_RED_PIN GPIO_PIN_14

/* ADC1 scan (currents): Ia PA3 INP15, Ib PC0 INP10, Ic PB1 INP5, I_plate PA6 INP3 */
#define ADC1_NCH 4
/* ADC3 scan (voltages): Va PF3 INP5, Vb PF5 INP4, Vc PF10 INP6 */
#define ADC3_NCH 3

/* Ethernet RMII to the on-board LAN8742A (PHY address 0), AF11 */
#define PHY_ADDR 0u

#endif
