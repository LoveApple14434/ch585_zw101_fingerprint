/*
 * Host unit tests for the pure ZW101 protocol helpers.
 * Build/run with `make test`.
 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "zw101_proto.h"

static size_t make_response(uint8_t *out, size_t out_size, uint8_t type,
                            const uint8_t *payload, uint16_t payload_len)
{
    uint16_t packet_len = (uint16_t)(payload_len + 2u);
    uint16_t sum = (uint16_t)(type + (packet_len >> 8) + (packet_len & 0xFFu));
    size_t off = 0;
    uint16_t i;

    assert(out_size >= 11u + payload_len);
    out[off++] = 0xEF;
    out[off++] = 0x01;
    out[off++] = 0xFF;
    out[off++] = 0xFF;
    out[off++] = 0xFF;
    out[off++] = 0xFF;
    out[off++] = type;
    out[off++] = (uint8_t)(packet_len >> 8);
    out[off++] = (uint8_t)packet_len;
    for(i = 0; i < payload_len; i++)
    {
        out[off++] = payload[i];
        sum = (uint16_t)(sum + payload[i]);
    }
    out[off++] = (uint8_t)(sum >> 8);
    out[off++] = (uint8_t)sum;
    return off;
}

static void test_endian(void)
{
    uint8_t b[4];

    zw101_put_u16(b, 0x1234);
    assert(b[0] == 0x12 && b[1] == 0x34);
    assert(zw101_get_u16(b) == 0x1234);

    zw101_put_u32(b, 0x89ABCDEFu);
    assert(b[0] == 0x89 && b[1] == 0xAB && b[2] == 0xCD && b[3] == 0xEF);
    assert(zw101_get_u32(b) == 0x89ABCDEFu);
}

static void test_build_command(void)
{
    uint8_t out[80];
    uint8_t payload[8];
    static const uint8_t get_image[] = {
        0xEF, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0x01, 0x00, 0x03, 0x01, 0x00, 0x05
    };
    size_t n;

    payload[0] = ZW101_CMD_GET_IMAGE;
    n = zw101_build_command(out, sizeof(out), ZW101_DEFAULT_ADDRESS, payload, 1);
    assert(n == sizeof(get_image));
    assert(memcmp(out, get_image, n) == 0);

    /* GenChar slot 1: length 0004, checksum 08 */
    payload[0] = ZW101_CMD_GEN_CHAR;
    payload[1] = 0x01;
    n = zw101_build_command(out, sizeof(out), ZW101_DEFAULT_ADDRESS, payload, 2);
    assert(n == 13);
    assert(out[6] == 0x01 && out[7] == 0x00 && out[8] == 0x04);
    assert(out[9] == 0x02 && out[10] == 0x01);
    assert(out[11] == 0x00 && out[12] == 0x08);

    /* Search(1, 0, 50): length 0008, checksum 40 */
    payload[0] = ZW101_CMD_SEARCH;
    payload[1] = 0x01;
    zw101_put_u16(&payload[2], 0);
    zw101_put_u16(&payload[4], 50);
    n = zw101_build_command(out, sizeof(out), ZW101_DEFAULT_ADDRESS, payload, 6);
    assert(n == 17);
    assert(out[8] == 0x08);
    assert(out[15] == 0x00 && out[16] == 0x40);

    /* VerifyPassword(0): length 0007, checksum 1B */
    payload[0] = ZW101_CMD_VERIFY_PASSWORD;
    memset(&payload[1], 0, 4);
    n = zw101_build_command(out, sizeof(out), ZW101_DEFAULT_ADDRESS, payload, 5);
    assert(n == 16);
    assert(out[8] == 0x07);
    assert(out[14] == 0x00 && out[15] == 0x1B);

    /* LED constant red: 3C 03 04 04 00, length 0007, checksum 4F */
    payload[0] = ZW101_CMD_CONTROL_LED;
    payload[1] = 0x03;
    payload[2] = 0x04;
    payload[3] = 0x04;
    payload[4] = 0x00;
    n = zw101_build_command(out, sizeof(out), ZW101_DEFAULT_ADDRESS, payload, 5);
    assert(n == 16);
    assert(out[8] == 0x07);
    assert(out[14] == 0x00 && out[15] == 0x4F);

    assert(zw101_build_command(out, sizeof(out), ZW101_DEFAULT_ADDRESS, payload, 0) == 0);
    assert(zw101_build_command(out, 12, ZW101_DEFAULT_ADDRESS, payload, 5) == 0);
    assert(zw101_build_command(NULL, sizeof(out), ZW101_DEFAULT_ADDRESS, payload, 5) == 0);
}

static void test_parse_hex(void)
{
    static const char sn_text[] =
        "000102030405060708090A0B0C0D0E0F"
        "101112131415161718191A1B1C1D1E1F";
    uint8_t sn[32];
    uint8_t small[3];
    uint8_t i;

    assert(zw101_parse_hex(sn_text, sn, sizeof(sn)));
    for(i = 0; i < 32; i++)
    {
        assert(sn[i] == i);
    }

    assert(zw101_parse_hex("00:01-02", small, 3));
    assert(small[0] == 0x00 && small[1] == 0x01 && small[2] == 0x02);

    assert(zw101_parse_hex("aAbBcC", small, 3));
    assert(small[0] == 0xAA && small[1] == 0xBB && small[2] == 0xCC);

    assert(!zw101_parse_hex("", small, 3));
    assert(!zw101_parse_hex("0001", small, 3));
    assert(!zw101_parse_hex("00010203", small, 3));
    assert(!zw101_parse_hex("00010", small, 3));
    assert(!zw101_parse_hex("00010G", small, 3));
    assert(!zw101_parse_hex(NULL, small, 3));
    assert(!zw101_parse_hex("000102", NULL, 3));
}

static void test_parse_packet(void)
{
    uint8_t buf[80];
    zw101_packet_t pkt;
    size_t consumed = 0;
    size_t n;
    uint8_t payload[40];

    /* GET_IMAGE ACK: confirm 00, checksum 0A */
    payload[0] = 0x00;
    n = make_response(buf, sizeof(buf), 0x07, payload, 1);
    assert(n == 12);
    assert(zw101_parse_packet(buf, n, &pkt, &consumed));
    assert(consumed == 12);
    assert(pkt.address == ZW101_DEFAULT_ADDRESS);
    assert(pkt.type == 0x07);
    assert(pkt.payload_len == 1 && pkt.payload[0] == 0x00);

    /* ReadSysPara ACK: confirm + 16 data bytes */
    memset(payload, 0, sizeof(payload));
    payload[0] = 0x00;
    payload[1] = 0x00; payload[2] = 0x05; /* enroll times = 5 */
    payload[3] = 0x30; payload[4] = 0x00; /* template size = 0x3000 */
    payload[5] = 0x00; payload[6] = 0x32; /* capacity = 50 */
    payload[7] = 0x00; payload[8] = 0x02; /* score level = 2 */
    payload[9] = 0xFF; payload[10] = 0xFF; payload[11] = 0xFF; payload[12] = 0xFF;
    payload[13] = 0x00; payload[14] = 0x02; /* packet size code */
    payload[15] = 0x00; payload[16] = 0x06; /* baud factor 6 -> 57600 */
    n = make_response(buf, sizeof(buf), 0x07, payload, 17);
    assert(zw101_parse_packet(buf, n, &pkt, &consumed));
    assert(consumed == n);
    assert(pkt.payload_len == 17);
    assert(zw101_get_u16(&pkt.payload[1]) == 5);
    assert(zw101_get_u16(&pkt.payload[3]) == 0x3000);
    assert(zw101_get_u16(&pkt.payload[5]) == 50);
    assert(zw101_get_u16(&pkt.payload[7]) == 2);
    assert(zw101_get_u32(&pkt.payload[9]) == 0xFFFFFFFFu);
    assert(zw101_get_u16(&pkt.payload[15]) == 6);

    /* AutoIdentify final: confirm 00, stage 05, id 0001, score 0040 */
    payload[0] = 0x00;
    payload[1] = 0x05;
    zw101_put_u16(&payload[2], 0x0001);
    zw101_put_u16(&payload[4], 0x0040);
    n = make_response(buf, sizeof(buf), 0x07, payload, 6);
    assert(zw101_parse_packet(buf, n, &pkt, &consumed));
    assert(pkt.payload_len == 6);
    assert(pkt.payload[1] == 0x05);
    assert(zw101_get_u16(&pkt.payload[2]) == 1);
    assert(zw101_get_u16(&pkt.payload[4]) == 0x40);

    /* A data/end packet type should also parse. */
    payload[0] = 0xAA;
    payload[1] = 0xBB;
    n = make_response(buf, sizeof(buf), 0x08, payload, 2);
    assert(zw101_parse_packet(buf, n, &pkt, &consumed));
    assert(pkt.type == 0x08 && pkt.payload_len == 2);

    /* Truncated packet */
    n = make_response(buf, sizeof(buf), 0x07, payload, 2);
    assert(!zw101_parse_packet(buf, n - 1, &pkt, &consumed));

    /* Bad checksum */
    buf[n - 1] ^= 0x01;
    assert(!zw101_parse_packet(buf, n, &pkt, &consumed));

    /* Bad header */
    n = make_response(buf, sizeof(buf), 0x07, payload, 2);
    buf[0] = 0xEE;
    assert(!zw101_parse_packet(buf, n, &pkt, &consumed));

    /* Length larger than the supported payload, even with data present. */
    memset(buf, 0, sizeof(buf));
    buf[0] = 0xEF; buf[1] = 0x01;
    buf[6] = 0x07;
    buf[7] = 0x00; buf[8] = 0x50; /* payload_len = 0x4E > 64 */
    assert(!zw101_parse_packet(buf, 30, &pkt, &consumed));

    /* The parser accepts any address; the driver uses the default address. */
    n = make_response(buf, sizeof(buf), 0x07, payload, 2);
    buf[2] = 0x00; buf[3] = 0x00; buf[4] = 0x00; buf[5] = 0x00;
    /* Address changed, checksum is unchanged because address is not covered. */
    assert(zw101_parse_packet(buf, n, &pkt, &consumed));
    assert(pkt.address == 0x00000000u);
}

static void test_status_names(void)
{
    assert(strcmp(zw101_status_name(ZW101_OK), "OK") == 0);
    assert(strcmp(zw101_status_name(ZW101_NO_FINGER), "no finger") == 0);
    assert(strcmp(zw101_status_name(ZW101_NOT_FOUND), "finger not found") == 0);
    assert(strcmp(zw101_status_name(ZW101_ERR_TIMEOUT), "host timeout waiting for module") == 0);
    assert(strcmp(zw101_status_name(0xEE), "unknown status") == 0);
}

int main(void)
{
    test_endian();
    test_build_command();
    test_parse_hex();
    test_parse_packet();
    test_status_names();

    printf("test_zw101_proto: all tests passed\n");
    return 0;
}
