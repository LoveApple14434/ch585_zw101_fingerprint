/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * zw101_proto.h - ZW101 UART protocol constants and pure packet helpers.
 * This file has no hardware dependencies and can be unit-tested on a host.
 */
#ifndef ZW101_PROTO_H
#define ZW101_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Frame layout:
 *   EF 01 | addr(4) | type(1) | len(2) | payload(len-2) | checksum(2)
 * All multi-byte fields are big-endian.
 *
 * len = payload length + 2.
 * checksum = type + len_hi + len_lo + sum(payload).
 */
#define ZW101_HEADER_0            0xEFu
#define ZW101_HEADER_1            0x01u
#define ZW101_DEFAULT_ADDRESS     0xFFFFFFFFu
#define ZW101_PACKET_COMMAND      0x01u
#define ZW101_PACKET_DATA         0x02u
#define ZW101_PACKET_ACK          0x07u
#define ZW101_PACKET_ENDDATA      0x08u

/* Largest ACK payload used by this project: chip SN = 1 + 32 bytes. */
#define ZW101_MAX_PAYLOAD         64u

/* Command codes */
#define ZW101_CMD_GET_IMAGE       0x01u
#define ZW101_CMD_GEN_CHAR        0x02u
#define ZW101_CMD_MATCH           0x03u
#define ZW101_CMD_SEARCH          0x04u
#define ZW101_CMD_REG_MODEL       0x05u
#define ZW101_CMD_STORE           0x06u
#define ZW101_CMD_LOAD_CHAR       0x07u
#define ZW101_CMD_UP_CHAR         0x08u
#define ZW101_CMD_DOWN_CHAR       0x09u
#define ZW101_CMD_DELETE          0x0Cu
#define ZW101_CMD_EMPTY           0x0Du
#define ZW101_CMD_WRITE_REG       0x0Eu
#define ZW101_CMD_READ_SYSPARAM   0x0Fu
#define ZW101_CMD_SET_PASSWORD    0x12u
#define ZW101_CMD_VERIFY_PASSWORD 0x13u
#define ZW101_CMD_TEMPLATE_COUNT  0x1Du
#define ZW101_CMD_CANCEL          0x30u
#define ZW101_CMD_AUTO_ENROLL     0x31u
#define ZW101_CMD_AUTO_IDENTIFY   0x32u
#define ZW101_CMD_SLEEP           0x33u
#define ZW101_CMD_GET_CHIP_SN     0x34u
#define ZW101_CMD_HANDSHAKE       0x35u
#define ZW101_CMD_CHECK_SENSOR    0x36u
#define ZW101_CMD_CONTROL_LED     0x3Cu
#define ZW101_CMD_SET_LED_MODE    0x60u

/* Module confirmation codes (subset documented by the ZW101 manual). */
#define ZW101_OK                  0x00u
#define ZW101_PACKET_RX_ERR       0x01u
#define ZW101_NO_FINGER           0x02u
#define ZW101_IMAGE_FAIL          0x03u
#define ZW101_IMAGE_DRY           0x04u
#define ZW101_IMAGE_WET           0x05u
#define ZW101_IMAGE_MESSY         0x06u
#define ZW101_FEATURE_FAIL        0x07u
#define ZW101_NOT_MATCH           0x08u
#define ZW101_NOT_FOUND           0x09u
#define ZW101_MERGE_FAIL          0x0Au
#define ZW101_ID_OUT_OF_RANGE     0x0Bu
#define ZW101_TEMPLATE_READ_ERR   0x0Cu
#define ZW101_UPLOAD_FEATURE_FAIL 0x0Du
#define ZW101_CANNOT_RECEIVE      0x0Eu
#define ZW101_UPLOAD_IMAGE_FAIL   0x0Fu
#define ZW101_DELETE_FAIL         0x10u
#define ZW101_CLEAR_FAIL          0x11u
#define ZW101_LOW_POWER_FAIL      0x12u
#define ZW101_PASSWORD_WRONG      0x13u
#define ZW101_RESET_FAIL          0x14u
#define ZW101_NO_VALID_IMAGE      0x15u
#define ZW101_RESIDUAL_FINGER     0x17u
#define ZW101_FLASH_ERR           0x18u
#define ZW101_INVALID_REG         0x1Au
#define ZW101_INVALID_REG_VALUE   0x1Bu
#define ZW101_INVALID_PAGE        0x1Cu
#define ZW101_PORT_FAIL           0x1Du
#define ZW101_AUTO_ENROLL_FAIL    0x1Eu
#define ZW101_DATABASE_FULL       0x1Fu
#define ZW101_ADDRESS_ERROR       0x20u
#define ZW101_PASSWORD_ERROR      0x21u
#define ZW101_TEMPLATE_NOT_EMPTY  0x22u
#define ZW101_TEMPLATE_EMPTY      0x23u
#define ZW101_DATABASE_EMPTY      0x24u
#define ZW101_ENROLL_COUNT_ERR    0x25u
#define ZW101_TIMEOUT             0x26u
#define ZW101_ALREADY_EXISTS      0x27u
#define ZW101_TEMPLATE_RELATED    0x28u
#define ZW101_SENSOR_FAIL         0x29u
#define ZW101_MODULE_INFO_NOT_EMPTY 0x2Au
#define ZW101_MODULE_INFO_EMPTY   0x2Bu
#define ZW101_IMAGE_AREA_SMALL    0x33u
#define ZW101_IMAGE_UNUSABLE      0x34u
#define ZW101_ILLEGAL_DATA        0x35u
#define ZW101_ENROLL_TOO_FEW      0x40u

/* Local transport/driver errors. These values are above the module's range. */
#define ZW101_ERR_TIMEOUT         0xF0u
#define ZW101_ERR_FRAME           0xF1u
#define ZW101_ERR_PARAM           0xF2u
#define ZW101_ERR_TX              0xF3u
#define ZW101_ERR_CANCELLED       0xF4u
#define ZW101_ERR_UART            0xF5u

typedef struct
{
    uint32_t address;
    uint8_t  type;
    uint16_t payload_len;
    uint8_t  payload[ZW101_MAX_PAYLOAD];
} zw101_packet_t;

uint16_t zw101_get_u16(const uint8_t *p);
uint32_t zw101_get_u32(const uint8_t *p);
void zw101_put_u16(uint8_t *p, uint16_t v);
void zw101_put_u32(uint8_t *p, uint32_t v);

/* Parse exactly out_len bytes from hex text (separators ':', '-', '_', space
 * and tab are ignored). Returns false on invalid characters or wrong length. */
bool zw101_parse_hex(const char *text, uint8_t *out, size_t out_len);

/* Build a command packet (type 0x01). Returns packet length, 0 on error. */
size_t zw101_build_command(uint8_t *out, size_t out_size, uint32_t address,
                           const uint8_t *payload, uint16_t payload_len);

/* Validate and decode one complete packet starting at buf[0].
 * Returns true and sets *consumed on success. */
bool zw101_parse_packet(const uint8_t *buf, size_t buf_len, zw101_packet_t *out, size_t *consumed);

const char *zw101_status_name(uint8_t code);

#ifdef __cplusplus
}
#endif

#endif /* ZW101_PROTO_H */
