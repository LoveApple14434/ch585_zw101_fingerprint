/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * fp_cli.h - UART0 command line for the fingerprint demo.
 */
#ifndef FP_CLI_H
#define FP_CLI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void fp_cli_init(void);
void fp_cli_feed(uint8_t c);

#ifdef __cplusplus
}
#endif

#endif /* FP_CLI_H */
