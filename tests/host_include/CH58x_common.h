/* Minimal fake hardware header used only by tests/test_fp_cli.c. */
#ifndef TEST_FAKE_CH58X_COMMON_H
#define TEST_FAKE_CH58X_COMMON_H

#include <stdint.h>

#define GPIO_Pin_10            (1u << 10)
#define GPIOA_ReadPortPin(pin) ((uint32_t)0)

void mDelaymS(uint16_t ms);

#endif
