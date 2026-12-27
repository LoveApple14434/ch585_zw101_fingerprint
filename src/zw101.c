/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * zw101.c - UART1 link, packet reader, and ZW101 command wrappers.
 *
 * Wiring (CH585 EVT):
 *   PA8  (UART1_RX) <- ZW101 TX  (pin 4)
 *   PA9  (UART1_TX) -> ZW101 RX  (pin 5)
 *   PA10 (optional) <- ZW101 TOUCH_OUT (pin 2, active high)
 *   3V3 -> ZW101 VCC (pin 3) and V_SENSOR (pin 1)
 *   GND -> ZW101 GND (pin 6)
 */
#include "zw101.h"

#include <string.h>

#include "board.h"
#include "CH58x_common.h"

#define ZW101_UART_BAUDRATE          57600u
#define ZW101_RX_BUFFER_SIZE         512u

#define ZW101_TIMEOUT_SHORT_MS       1000u
#define ZW101_TIMEOUT_CMD_MS         2000u
#define ZW101_TIMEOUT_IMAGE_MS       6000u
#define ZW101_TIMEOUT_FLASH_MS       5000u

typedef struct
{
    uint8_t confirm;
    uint16_t data_len;
    uint8_t data[ZW101_MAX_PAYLOAD];
} zw101_reply_t;

static volatile uint8_t s_rx[ZW101_RX_BUFFER_SIZE];
static volatile uint16_t s_rx_head;
static volatile uint16_t s_rx_tail;

static bool s_inited;

/* ------------------------------------------------------------------------- */
/* UART1 ring buffer and interrupt                                           */
/* ------------------------------------------------------------------------- */

static bool ring_pop(uint8_t *out)
{
    uint16_t tail = s_rx_tail;

    if(tail == s_rx_head)
    {
        return false;
    }

    *out = s_rx[tail];
    tail = (uint16_t)((tail + 1u) % ZW101_RX_BUFFER_SIZE);
    s_rx_tail = tail;
    return true;
}

static void ring_push_from_isr(uint8_t value)
{
    uint16_t next = (uint16_t)((s_rx_head + 1u) % ZW101_RX_BUFFER_SIZE);

    if(next != s_rx_tail)
    {
        s_rx[s_rx_head] = value;
        s_rx_head = next;
    }
}

static void zw101_flush_rx(void)
{
    PFIC_DisableIRQ(UART1_IRQn);

    /* Discard bytes still in the hardware FIFO and in the software ring. */
    while(R8_UART1_RFC != 0u)
    {
        (void)R8_UART1_RBR;
    }
    s_rx_head = 0;
    s_rx_tail = 0;

    PFIC_ClearPendingIRQ(UART1_IRQn);
    PFIC_EnableIRQ(UART1_IRQn);
}

__INTERRUPT
__HIGH_CODE
void UART1_IRQHandler(void)
{
    uint8_t flag = UART1_GetITFlag();

    if(flag == UART_II_LINE_STAT)
    {
        (void)UART1_GetLinSTA();
    }
    else if((flag == UART_II_RECV_RDY) || (flag == UART_II_RECV_TOUT))
    {
        while(R8_UART1_RFC != 0u)
        {
            ring_push_from_isr((uint8_t)R8_UART1_RBR);
        }
    }
}

uint16_t zw101_rx_pending(void)
{
    uint16_t head = s_rx_head;
    uint16_t tail = s_rx_tail;

    if(head >= tail)
    {
        return (uint16_t)(head - tail);
    }
    return (uint16_t)(ZW101_RX_BUFFER_SIZE - tail + head);
}

/* ------------------------------------------------------------------------- */
/* Packet receive state machine                                              */
/* ------------------------------------------------------------------------- */

typedef enum
{
    RX_FIND_HEAD0 = 0,
    RX_FIND_HEAD1,
    RX_ADDR,
    RX_TYPE,
    RX_LEN_HI,
    RX_LEN_LO,
    RX_PAYLOAD,
    RX_SUM_HI,
    RX_SUM_LO,
} rx_state_t;

static uint8_t zw101_wait_packet(zw101_packet_t *packet, uint16_t timeout_ms)
{
    rx_state_t state = RX_FIND_HEAD0;
    uint32_t start = board_time_ms();
    uint8_t addr[4] = { 0 };
    uint8_t addr_index = 0;
    uint8_t type = 0;
    uint8_t len_hi = 0;
    uint8_t len_lo = 0;
    uint16_t payload_len = 0;
    uint16_t payload_index = 0;
    uint16_t checksum = 0;
    uint16_t received = 0;

    while((uint32_t)(board_time_ms() - start) < (uint32_t)timeout_ms)
    {
        uint8_t b;

        if(!ring_pop(&b))
        {
            /* Sleep until the next UART or SysTick interrupt. */
            __WFI();
            continue;
        }

        switch(state)
        {
        case RX_FIND_HEAD0:
            if(b == ZW101_HEADER_0)
            {
                state = RX_FIND_HEAD1;
            }
            break;

        case RX_FIND_HEAD1:
            if(b == ZW101_HEADER_1)
            {
                addr_index = 0;
                state = RX_ADDR;
            }
            else if(b != ZW101_HEADER_0)
            {
                state = RX_FIND_HEAD0;
            }
            break;

        case RX_ADDR:
            addr[addr_index++] = b;
            if(addr_index >= 4u)
            {
                state = RX_TYPE;
            }
            break;

        case RX_TYPE:
            type = b;
            state = RX_LEN_HI;
            break;

        case RX_LEN_HI:
            len_hi = b;
            state = RX_LEN_LO;
            break;

        case RX_LEN_LO:
            len_lo = b;
            payload_len = (uint16_t)(((uint16_t)len_hi << 8) | (uint16_t)len_lo);
            if((payload_len < 2u) || ((payload_len - 2u) > ZW101_MAX_PAYLOAD))
            {
                state = RX_FIND_HEAD0;
                break;
            }
            payload_len = (uint16_t)(payload_len - 2u);
            payload_index = 0;
            checksum = (uint16_t)(type + len_hi + len_lo);
            if(payload_len == 0u)
            {
                state = RX_SUM_HI;
            }
            else
            {
                state = RX_PAYLOAD;
            }
            break;

        case RX_PAYLOAD:
            packet->payload[payload_index++] = b;
            checksum = (uint16_t)(checksum + b);
            if(payload_index >= payload_len)
            {
                state = RX_SUM_HI;
            }
            break;

        case RX_SUM_HI:
            received = (uint16_t)((uint16_t)b << 8);
            state = RX_SUM_LO;
            break;

        case RX_SUM_LO:
            received = (uint16_t)(received | b);
            if(received == checksum)
            {
                packet->address = ((uint32_t)addr[0] << 24) | ((uint32_t)addr[1] << 16) |
                                  ((uint32_t)addr[2] << 8) | (uint32_t)addr[3];
                packet->type = type;
                packet->payload_len = payload_len;
                return ZW101_OK;
            }
            state = RX_FIND_HEAD0;
            break;

        default:
            state = RX_FIND_HEAD0;
            break;
        }
    }

    return ZW101_ERR_TIMEOUT;
}

/* ------------------------------------------------------------------------- */
/* Command transport                                                         */
/* ------------------------------------------------------------------------- */

static uint8_t zw101_command(const uint8_t *payload, uint16_t payload_len,
                             zw101_reply_t *reply, uint16_t timeout_ms)
{
    uint8_t packet_raw[ZW101_MAX_PAYLOAD + 11];
    zw101_packet_t packet;
    size_t packet_len;
    uint8_t rc;

    packet_len = zw101_build_command(packet_raw, sizeof(packet_raw), ZW101_DEFAULT_ADDRESS,
                                     payload, payload_len);
    if(packet_len == 0u)
    {
        return ZW101_ERR_PARAM;
    }

    zw101_flush_rx();
    UART1_SendString(packet_raw, (uint16_t)packet_len);

    rc = zw101_wait_packet(&packet, timeout_ms);
    if(rc != ZW101_OK)
    {
        return rc;
    }
    if((packet.type != ZW101_PACKET_ACK) || (packet.payload_len < 1u))
    {
        return ZW101_ERR_FRAME;
    }

    reply->confirm = packet.payload[0];
    reply->data_len = (uint16_t)(packet.payload_len - 1u);
    if(reply->data_len > 0u)
    {
        memcpy(reply->data, &packet.payload[1], reply->data_len);
    }
    return ZW101_OK;
}

static uint8_t zw101_simple(const uint8_t *payload, uint16_t payload_len, uint16_t timeout_ms)
{
    zw101_reply_t reply;
    uint8_t rc = zw101_command(payload, payload_len, &reply, timeout_ms);

    if(rc != ZW101_OK)
    {
        return rc;
    }
    return reply.confirm;
}

/* ------------------------------------------------------------------------- */
/* Public API                                                                */
/* ------------------------------------------------------------------------- */

void zw101_init(void)
{
    s_rx_head = 0;
    s_rx_tail = 0;
    s_inited = true;

    /* Optional touch/live-finger output is active high; use a pull-down so an
     * unconnected pin reads 0. */
    GPIOA_ModeCfg(GPIO_Pin_10, GPIO_ModeIN_PD);

    /* UART1 default pins: PA8 = RXD1, PA9 = TXD1. */
    GPIOA_SetBits(GPIO_Pin_9);
    GPIOA_ModeCfg(GPIO_Pin_8, GPIO_ModeIN_PU);
    GPIOA_ModeCfg(GPIO_Pin_9, GPIO_ModeOut_PP_5mA);

    UART1_DefInit();
    UART1_BaudRateCfg(ZW101_UART_BAUDRATE);
    UART1_ByteTrigCfg(UART_1BYTE_TRIG);
    UART1_INTCfg(ENABLE, RB_IER_RECV_RDY | RB_IER_LINE_STAT);

    PFIC_ClearPendingIRQ(UART1_IRQn);
    PFIC_EnableIRQ(UART1_IRQn);
}

uint8_t zw101_handshake(void)
{
    uint8_t cmd[] = { ZW101_CMD_HANDSHAKE };

    if(!s_inited)
    {
        return ZW101_ERR_UART;
    }
    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_SHORT_MS);
}

uint8_t zw101_verify_password(uint32_t password)
{
    uint8_t cmd[5] = { ZW101_CMD_VERIFY_PASSWORD, 0, 0, 0, 0 };

    zw101_put_u32(&cmd[1], password);
    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_CMD_MS);
}

uint8_t zw101_set_password(uint32_t password)
{
    uint8_t cmd[5] = { ZW101_CMD_SET_PASSWORD, 0, 0, 0, 0 };

    zw101_put_u32(&cmd[1], password);
    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_FLASH_MS);
}

uint8_t zw101_read_params(zw101_info_t *info)
{
    uint8_t cmd[] = { ZW101_CMD_READ_SYSPARAM };
    zw101_reply_t reply;
    uint8_t rc;

    if(info == NULL)
    {
        return ZW101_ERR_PARAM;
    }

    rc = zw101_command(cmd, sizeof(cmd), &reply, ZW101_TIMEOUT_CMD_MS);
    if(rc != ZW101_OK)
    {
        return rc;
    }
    if(reply.confirm != ZW101_OK)
    {
        return reply.confirm;
    }
    if(reply.data_len < 16u)
    {
        return ZW101_ERR_FRAME;
    }

    info->enroll_times = zw101_get_u16(&reply.data[0]);
    info->template_size = zw101_get_u16(&reply.data[2]);
    info->capacity = zw101_get_u16(&reply.data[4]);
    info->score_level = zw101_get_u16(&reply.data[6]);
    info->device_address = zw101_get_u32(&reply.data[8]);
    info->packet_size_code = zw101_get_u16(&reply.data[12]);
    info->baud_factor = zw101_get_u16(&reply.data[14]);
    return ZW101_OK;
}

uint8_t zw101_template_count(uint16_t *count)
{
    uint8_t cmd[] = { ZW101_CMD_TEMPLATE_COUNT };
    zw101_reply_t reply;
    uint8_t rc;

    if(count == NULL)
    {
        return ZW101_ERR_PARAM;
    }

    rc = zw101_command(cmd, sizeof(cmd), &reply, ZW101_TIMEOUT_CMD_MS);
    if(rc != ZW101_OK)
    {
        return rc;
    }
    if(reply.confirm != ZW101_OK)
    {
        return reply.confirm;
    }
    if(reply.data_len < 2u)
    {
        return ZW101_ERR_FRAME;
    }

    *count = zw101_get_u16(&reply.data[0]);
    return ZW101_OK;
}

uint8_t zw101_get_chip_sn(uint8_t sn[32])
{
    uint8_t cmd[] = { ZW101_CMD_GET_CHIP_SN, 0x00 };
    zw101_reply_t reply;
    uint8_t rc;

    if(sn == NULL)
    {
        return ZW101_ERR_PARAM;
    }

    rc = zw101_command(cmd, sizeof(cmd), &reply, ZW101_TIMEOUT_CMD_MS);
    if(rc != ZW101_OK)
    {
        return rc;
    }
    if(reply.confirm != ZW101_OK)
    {
        return reply.confirm;
    }
    if(reply.data_len < 32u)
    {
        return ZW101_ERR_FRAME;
    }

    memcpy(sn, reply.data, 32u);
    return ZW101_OK;
}

uint8_t zw101_check_sensor(void)
{
    uint8_t cmd[] = { ZW101_CMD_CHECK_SENSOR };

    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_CMD_MS);
}

uint8_t zw101_get_image(void)
{
    uint8_t cmd[] = { ZW101_CMD_GET_IMAGE };

    /* The module may wait for a finger before answering. */
    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_IMAGE_MS);
}

uint8_t zw101_image2tz(uint8_t slot)
{
    uint8_t cmd[] = { ZW101_CMD_GEN_CHAR, slot };

    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_CMD_MS);
}

uint8_t zw101_match(uint16_t *score)
{
    uint8_t cmd[] = { ZW101_CMD_MATCH };
    zw101_reply_t reply;
    uint8_t rc;

    rc = zw101_command(cmd, sizeof(cmd), &reply, ZW101_TIMEOUT_CMD_MS);
    if(rc != ZW101_OK)
    {
        return rc;
    }
    if(reply.confirm != ZW101_OK)
    {
        return reply.confirm;
    }
    if(reply.data_len < 2u)
    {
        return ZW101_ERR_FRAME;
    }
    if(score != NULL)
    {
        *score = zw101_get_u16(&reply.data[0]);
    }
    return ZW101_OK;
}

uint8_t zw101_search(uint8_t slot, uint16_t start_page, uint16_t page_num,
                     uint16_t *finger_id, uint16_t *score)
{
    uint8_t cmd[6] = { ZW101_CMD_SEARCH, 0, 0, 0, 0, 0 };
    zw101_reply_t reply;
    uint8_t rc;

    cmd[1] = slot;
    zw101_put_u16(&cmd[2], start_page);
    zw101_put_u16(&cmd[4], page_num);

    rc = zw101_command(cmd, sizeof(cmd), &reply, ZW101_TIMEOUT_CMD_MS);
    if(rc != ZW101_OK)
    {
        return rc;
    }
    if(reply.confirm != ZW101_OK)
    {
        return reply.confirm;
    }
    if(reply.data_len < 4u)
    {
        return ZW101_ERR_FRAME;
    }
    if(finger_id != NULL)
    {
        *finger_id = zw101_get_u16(&reply.data[0]);
    }
    if(score != NULL)
    {
        *score = zw101_get_u16(&reply.data[2]);
    }
    return ZW101_OK;
}

uint8_t zw101_create_model(void)
{
    uint8_t cmd[] = { ZW101_CMD_REG_MODEL };

    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_CMD_MS);
}

uint8_t zw101_store_model(uint16_t id, uint8_t slot)
{
    uint8_t cmd[4] = { ZW101_CMD_STORE, 0, 0, 0 };

    cmd[1] = slot;
    zw101_put_u16(&cmd[2], id);
    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_FLASH_MS);
}

uint8_t zw101_load_model(uint16_t id, uint8_t slot)
{
    uint8_t cmd[4] = { ZW101_CMD_LOAD_CHAR, 0, 0, 0 };

    cmd[1] = slot;
    zw101_put_u16(&cmd[2], id);
    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_CMD_MS);
}

uint8_t zw101_delete(uint16_t id, uint16_t count)
{
    uint8_t cmd[5] = { ZW101_CMD_DELETE, 0, 0, 0, 0 };

    zw101_put_u16(&cmd[1], id);
    zw101_put_u16(&cmd[3], count);
    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_CMD_MS);
}

uint8_t zw101_empty(void)
{
    uint8_t cmd[] = { ZW101_CMD_EMPTY };

    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_FLASH_MS);
}

uint8_t zw101_control_led(uint8_t func, uint8_t start_color, uint8_t end_color, uint8_t cycles)
{
    uint8_t cmd[] = { ZW101_CMD_CONTROL_LED, 0, 0, 0, 0 };

    cmd[1] = func;
    cmd[2] = start_color;
    cmd[3] = end_color;
    cmd[4] = cycles;
    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_CMD_MS);
}

uint8_t zw101_set_led_mode(uint8_t mode)
{
    uint8_t cmd[] = { ZW101_CMD_SET_LED_MODE, mode };

    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_CMD_MS);
}

uint8_t zw101_cancel(void)
{
    uint8_t cmd[] = { ZW101_CMD_CANCEL };

    return zw101_simple(cmd, sizeof(cmd), ZW101_TIMEOUT_SHORT_MS);
}
