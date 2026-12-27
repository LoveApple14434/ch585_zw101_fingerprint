/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * board.c - clock and console UART0 initialization.
 */
#include "board.h"

#include "CH58x_common.h"

static volatile uint32_t s_time_ms;

void board_init(void)
{
    /* Same clock setup as the CH585 EVT reference examples. */
    HSECFG_Capacitance(HSECap_18p);
    SetSysClock(SYSCLK_FREQ);

    /* Console / download UART0 on PA14(TXD0), PA15(RXD0). */
    GPIOA_SetBits(GPIO_Pin_14);
    GPIOPinRemap(ENABLE, RB_PIN_UART0);
    GPIOA_ModeCfg(GPIO_Pin_15, GPIO_ModeIN_PU);
    GPIOA_ModeCfg(GPIO_Pin_14, GPIO_ModeOut_PP_5mA);
    UART0_DefInit();

    /* 1ms tick for protocol and operation timeouts. */
    s_time_ms = 0;
    SysTick_Config(GetSysClock() / 1000u);
}

uint32_t board_time_ms(void)
{
    return s_time_ms;
}

__INTERRUPT
void SysTick_Handler(void)
{
    SysTick->SR = 0;
    s_time_ms++;
}
