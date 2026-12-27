/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * CH585 EVT -> ZW101 over UART1 (PA8/PA9, 57600 8N1).
 * Console/control over UART0 (PA14/PA15, 115200 8N1).
 */
#include "CH58x_common.h"

#include "board.h"
#include "fp_cli.h"
#include "zw101.h"

int main(void)
{
    board_init();
    zw101_init();
    fp_cli_init();

    while(1)
    {
        while(R8_UART0_RFC != 0u)
        {
            fp_cli_feed((uint8_t)R8_UART0_RBR);
        }
    }
}
