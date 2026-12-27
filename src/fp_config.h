/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * fp_config.h - compile-time console PIN and trusted module SN.
 *
 * Override at build time:
 *   make PIN=135790 SN=000102...1E1F
 *
 * The trusted SN is the 32-byte PS_GetChipSN result written as 64 hex digits.
 * If ZW101_TRUSTED_SN_STR is empty, the firmware refuses all module operations.
 */
#ifndef FP_CONFIG_H
#define FP_CONFIG_H

#ifndef CONSOLE_PIN
#define CONSOLE_PIN "123456"
#endif

#ifndef ZW101_TRUSTED_SN_STR
#define ZW101_TRUSTED_SN_STR ""
#endif

#define FP_MODULE_SN_LEN 32u

#endif /* FP_CONFIG_H */
