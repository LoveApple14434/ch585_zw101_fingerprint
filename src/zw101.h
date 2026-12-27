/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * zw101.h - UART1 packet transport and high-level ZW101 commands.
 *
 * All functions return ZW101_OK (0) on success, a module confirmation code,
 * or one of the local ZW101_ERR_* codes from zw101_proto.h.
 */
#ifndef ZW101_H
#define ZW101_H

#include <stdbool.h>
#include <stdint.h>

#include "zw101_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uint16_t enroll_times;    /* default number of captures per enrollment */
    uint16_t template_size;
    uint16_t capacity;        /* number of fingerprint templates */
    uint16_t score_level;
    uint32_t device_address;
    uint16_t packet_size_code;
    uint16_t baud_factor;     /* actual baud = baud_factor * 9600 */
} zw101_info_t;

/* Configure UART1 (PA8=RXD, PA9=TXD, 57600 8N1) and the RX interrupt. */
void zw101_init(void);

uint8_t zw101_handshake(void);
uint8_t zw101_verify_password(uint32_t password);
uint8_t zw101_set_password(uint32_t password);
uint8_t zw101_read_params(zw101_info_t *info);
uint8_t zw101_template_count(uint16_t *count);
uint8_t zw101_get_chip_sn(uint8_t sn[32]);
uint8_t zw101_check_sensor(void);

uint8_t zw101_get_image(void);
uint8_t zw101_image2tz(uint8_t slot);
uint8_t zw101_match(uint16_t *score);
uint8_t zw101_search(uint8_t slot, uint16_t start_page, uint16_t page_num,
                     uint16_t *finger_id, uint16_t *score);
uint8_t zw101_create_model(void);
uint8_t zw101_store_model(uint16_t id, uint8_t slot);
uint8_t zw101_load_model(uint16_t id, uint8_t slot);
uint8_t zw101_delete(uint16_t id, uint16_t count);
uint8_t zw101_empty(void);

uint8_t zw101_control_led(uint8_t func, uint8_t start_color, uint8_t end_color, uint8_t cycles);
uint8_t zw101_set_led_mode(uint8_t mode);
uint8_t zw101_cancel(void);

/* Number of bytes currently waiting in the software RX ring buffer. */
uint16_t zw101_rx_pending(void);

#ifdef __cplusplus
}
#endif

#endif /* ZW101_H */
