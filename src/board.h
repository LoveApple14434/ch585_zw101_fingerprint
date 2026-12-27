/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * board.h - clock and console UART0 initialization.
 */
#ifndef BOARD_H
#define BOARD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 78MHz system clock, UART0 on PA14(TXD0)/PA15(RXD0), 115200 8N1. */
void board_init(void);

/* 1ms SysTick-based timebase. */
uint32_t board_time_ms(void);

#ifdef __cplusplus
}
#endif

#endif /* BOARD_H */
