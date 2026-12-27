/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * zw101_proto.c - pure protocol helpers.
 */
#include "zw101_proto.h"

#include <string.h>

uint16_t zw101_get_u16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

uint32_t zw101_get_u32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

void zw101_put_u16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFFu);
}

void zw101_put_u32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v & 0xFFu);
}

bool zw101_parse_hex(const char *text, uint8_t *out, size_t out_len)
{
    size_t nibbles = 0;
    uint8_t high = 0;
    bool have_high = false;

    if((text == NULL) || (out == NULL) || (out_len == 0u))
    {
        return false;
    }

    while(*text != '\0')
    {
        char c = *text++;
        uint8_t v;

        if((c == ':') || (c == '-') || (c == '_') || (c == ' ') || (c == '\t'))
        {
            continue;
        }
        if((c >= '0') && (c <= '9'))
        {
            v = (uint8_t)(c - '0');
        }
        else if((c >= 'a') && (c <= 'f'))
        {
            v = (uint8_t)(c - 'a' + 10);
        }
        else if((c >= 'A') && (c <= 'F'))
        {
            v = (uint8_t)(c - 'A' + 10);
        }
        else
        {
            return false;
        }

        if(nibbles >= (out_len * 2u))
        {
            return false;
        }
        if(!have_high)
        {
            high = v;
            have_high = true;
        }
        else
        {
            out[nibbles / 2u] = (uint8_t)((high << 4) | v);
            have_high = false;
        }
        nibbles++;
    }

    return (!have_high) && (nibbles == (out_len * 2u));
}

size_t zw101_build_command(uint8_t *out, size_t out_size, uint32_t address,
                           const uint8_t *payload, uint16_t payload_len)
{
    uint16_t packet_len;
    uint16_t checksum = 0;
    size_t total = 11u + (size_t)payload_len;
    size_t i;
    size_t off = 0;

    if((out == NULL) || (payload == NULL) || (payload_len == 0) ||
       (payload_len > ZW101_MAX_PAYLOAD) || (out_size < total))
    {
        return 0;
    }

    packet_len = (uint16_t)(payload_len + 2u);

    out[off++] = ZW101_HEADER_0;
    out[off++] = ZW101_HEADER_1;
    zw101_put_u32(&out[off], address);
    off += 4;
    out[off++] = ZW101_PACKET_COMMAND;
    zw101_put_u16(&out[off], packet_len);
    off += 2;

    checksum = (uint16_t)(ZW101_PACKET_COMMAND + (packet_len >> 8) + (packet_len & 0xFFu));
    for(i = 0; i < payload_len; i++)
    {
        out[off++] = payload[i];
        checksum = (uint16_t)(checksum + payload[i]);
    }

    zw101_put_u16(&out[off], checksum);
    off += 2;

    return off;
}

bool zw101_parse_packet(const uint8_t *buf, size_t buf_len, zw101_packet_t *out, size_t *consumed)
{
    uint16_t packet_len;
    uint16_t payload_len;
    uint16_t received;
    uint16_t checksum;
    size_t total;
    uint16_t i;

    if((buf == NULL) || (buf_len < 11u))
    {
        return false;
    }
    if((buf[0] != ZW101_HEADER_0) || (buf[1] != ZW101_HEADER_1))
    {
        return false;
    }

    /* buf[2..5] = address, buf[6] = type, buf[7..8] = length */
    packet_len = zw101_get_u16(&buf[7]);
    if(packet_len < 2u)
    {
        return false;
    }
    payload_len = (uint16_t)(packet_len - 2u);
    if(payload_len > ZW101_MAX_PAYLOAD)
    {
        return false;
    }

    total = 11u + (size_t)payload_len;
    if(buf_len < total)
    {
        return false;
    }

    checksum = (uint16_t)(buf[6] + buf[7] + buf[8]);
    for(i = 0; i < payload_len; i++)
    {
        checksum = (uint16_t)(checksum + buf[9u + i]);
    }
    received = zw101_get_u16(&buf[9u + payload_len]);
    if(received != checksum)
    {
        return false;
    }

    if(out != NULL)
    {
        out->address = zw101_get_u32(&buf[2]);
        out->type = buf[6];
        out->payload_len = payload_len;
        if(payload_len > 0u)
        {
            memcpy(out->payload, &buf[9], payload_len);
        }
    }

    if(consumed != NULL)
    {
        *consumed = total;
    }
    return true;
}

const char *zw101_status_name(uint8_t code)
{
    switch(code)
    {
    case ZW101_OK:
        return "OK";
    case ZW101_PACKET_RX_ERR:
        return "packet receive error";
    case ZW101_NO_FINGER:
        return "no finger";
    case ZW101_IMAGE_FAIL:
        return "image capture failed";
    case ZW101_IMAGE_DRY:
        return "image too dry/light";
    case ZW101_IMAGE_WET:
        return "image too wet/blurry";
    case ZW101_IMAGE_MESSY:
        return "image too messy";
    case ZW101_FEATURE_FAIL:
        return "too few features";
    case ZW101_NOT_MATCH:
        return "finger not matched";
    case ZW101_NOT_FOUND:
        return "finger not found";
    case ZW101_MERGE_FAIL:
        return "merge failed";
    case ZW101_ID_OUT_OF_RANGE:
        return "ID out of range";
    case ZW101_TEMPLATE_READ_ERR:
        return "template read error";
    case ZW101_UPLOAD_FEATURE_FAIL:
        return "upload feature failed";
    case ZW101_CANNOT_RECEIVE:
        return "module cannot receive data";
    case ZW101_UPLOAD_IMAGE_FAIL:
        return "upload image failed";
    case ZW101_DELETE_FAIL:
        return "delete failed";
    case ZW101_CLEAR_FAIL:
        return "clear database failed";
    case ZW101_LOW_POWER_FAIL:
        return "cannot enter low power";
    case ZW101_PASSWORD_WRONG:
        return "password wrong";
    case ZW101_RESET_FAIL:
        return "system reset failed";
    case ZW101_NO_VALID_IMAGE:
        return "no valid image";
    case ZW101_RESIDUAL_FINGER:
        return "residual finger / finger did not move";
    case ZW101_FLASH_ERR:
        return "flash error";
    case ZW101_INVALID_REG:
        return "invalid register";
    case ZW101_INVALID_REG_VALUE:
        return "invalid register value";
    case ZW101_INVALID_PAGE:
        return "invalid notepad page";
    case ZW101_PORT_FAIL:
        return "port operation failed";
    case ZW101_AUTO_ENROLL_FAIL:
        return "auto enroll failed";
    case ZW101_DATABASE_FULL:
        return "database full";
    case ZW101_ADDRESS_ERROR:
        return "device address error";
    case ZW101_PASSWORD_ERROR:
        return "password error";
    case ZW101_TEMPLATE_NOT_EMPTY:
        return "template not empty";
    case ZW101_TEMPLATE_EMPTY:
        return "template empty";
    case ZW101_DATABASE_EMPTY:
        return "database empty";
    case ZW101_ENROLL_COUNT_ERR:
        return "enroll count error";
    case ZW101_TIMEOUT:
        return "timeout";
    case ZW101_ALREADY_EXISTS:
        return "already exists";
    case ZW101_TEMPLATE_RELATED:
        return "template related";
    case ZW101_SENSOR_FAIL:
        return "sensor init failed";
    case ZW101_MODULE_INFO_NOT_EMPTY:
        return "module info not empty";
    case ZW101_MODULE_INFO_EMPTY:
        return "module info empty";
    case ZW101_IMAGE_AREA_SMALL:
        return "image area too small";
    case ZW101_IMAGE_UNUSABLE:
        return "image unusable";
    case ZW101_ILLEGAL_DATA:
        return "illegal data";
    case ZW101_ENROLL_TOO_FEW:
        return "enroll count less than required";
    case ZW101_ERR_TIMEOUT:
        return "host timeout waiting for module";
    case ZW101_ERR_FRAME:
        return "invalid/checksum frame";
    case ZW101_ERR_PARAM:
        return "invalid parameter";
    case ZW101_ERR_TX:
        return "UART transmit error";
    case ZW101_ERR_CANCELLED:
        return "operation cancelled";
    case ZW101_ERR_UART:
        return "UART error";
    default:
        return "unknown status";
    }
}
