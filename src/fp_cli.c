/*
 * CH585 + HLK-ZW101 fingerprint module project
 *
 * fp_cli.c - UART0 console and fingerprint workflows.
 */
#include "fp_cli.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "CH58x_common.h"
#include "board.h"
#include "fp_config.h"
#include "zw101.h"

#define FP_CLI_VERSION            "1.0"
#define FP_LINE_MAX               112u

#define FP_FINGER_TIMEOUT_MS      10000u
#define FP_RELEASE_TIMEOUT_MS     3000u
#define FP_RELEASE_FALLBACK_MS    500u
#define FP_CAPTURE_RETRY_MS       20u

#define FP_TOUCH_PORT             GPIOA
#define FP_TOUCH_PIN              GPIO_Pin_10

static char s_line[FP_LINE_MAX];
static uint8_t s_line_len;
static bool s_line_overflow;

static zw101_info_t s_info;
static bool s_info_valid;
static bool s_connected;
static bool s_verified;
static bool s_password_required;
static bool s_logged_in;
static bool s_module_trusted;

/* ------------------------------------------------------------------------- */
/* Small helpers                                                             */
/* ------------------------------------------------------------------------- */

static void fp_prompt(void)
{
    if(!s_logged_in)
    {
        printf("PIN> ");
    }
    else
    {
        printf("> ");
    }
    fflush(stdout);
}

static bool fp_streq_ci(const char *a, const char *b)
{
    while((*a != '\0') && (*b != '\0'))
    {
        char ca = *a++;
        char cb = *b++;

        if((ca >= 'A') && (ca <= 'Z'))
        {
            ca = (char)(ca - 'A' + 'a');
        }
        if((cb >= 'A') && (cb <= 'Z'))
        {
            cb = (char)(cb - 'A' + 'a');
        }
        if(ca != cb)
        {
            return false;
        }
    }
    return (*a == '\0') && (*b == '\0');
}

static char *fp_trim(char *s)
{
    char *end;

    while((*s == ' ') || (*s == '\t'))
    {
        s++;
    }
    end = s + strlen(s);
    while((end > s) && ((end[-1] == ' ') || (end[-1] == '\t')))
    {
        end--;
    }
    *end = '\0';
    return s;
}

static char *fp_next_token(char **cursor)
{
    char *p = *cursor;
    char *start;

    while(*p == ' ')
    {
        p++;
    }
    if(*p == '\0')
    {
        *cursor = p;
        return NULL;
    }

    start = p;
    while((*p != '\0') && (*p != ' '))
    {
        p++;
    }
    if(*p != '\0')
    {
        *p++ = '\0';
    }
    *cursor = p;
    return start;
}

static bool fp_parse_u32_dec(const char *text, uint32_t *value)
{
    uint32_t v = 0;

    if((text == NULL) || (*text == '\0') || (value == NULL))
    {
        return false;
    }

    while(*text != '\0')
    {
        uint32_t digit;

        if((*text < '0') || (*text > '9'))
        {
            return false;
        }
        digit = (uint32_t)(*text - '0');
        if(v > ((0xFFFFFFFFu - digit) / 10u))
        {
            return false;
        }
        v = v * 10u + digit;
        text++;
    }

    *value = v;
    return true;
}

static bool fp_parse_hex32(const char *text, uint32_t *value)
{
    uint32_t v = 0;
    uint8_t digits = 0;

    if((text == NULL) || (*text == '\0') || (value == NULL))
    {
        return false;
    }
    if((text[0] == '0') && ((text[1] == 'x') || (text[1] == 'X')))
    {
        text += 2;
    }

    while(*text != '\0')
    {
        uint32_t digit;

        if((*text >= '0') && (*text <= '9'))
        {
            digit = (uint32_t)(*text - '0');
        }
        else if((*text >= 'a') && (*text <= 'f'))
        {
            digit = (uint32_t)(*text - 'a' + 10);
        }
        else if((*text >= 'A') && (*text <= 'F'))
        {
            digit = (uint32_t)(*text - 'A' + 10);
        }
        else
        {
            return false;
        }

        if(digits >= 8u)
        {
            return false;
        }
        v = (v << 4) | digit;
        digits++;
        text++;
    }

    if(digits == 0u)
    {
        return false;
    }
    *value = v;
    return true;
}

static bool fp_touch_down(void)
{
    return (GPIOA_ReadPortPin(FP_TOUCH_PIN) != 0u);
}

static void fp_print_result(const char *what, uint8_t rc)
{
    if(rc == ZW101_OK)
    {
        printf("%s: OK\r\n", what);
    }
    else
    {
        printf("%s: %s (0x%02X)\r\n", what, zw101_status_name(rc), (unsigned)rc);
    }
}

static void fp_note_error(uint8_t rc)
{
    if((rc == ZW101_ERR_TIMEOUT) || (rc == ZW101_ERR_FRAME) ||
       (rc == ZW101_ERR_UART) || (rc == ZW101_ERR_TX))
    {
        s_connected = false;
        s_info_valid = false;
        s_verified = false;
        s_password_required = false;
        s_module_trusted = false;
    }
    else if((rc == ZW101_PASSWORD_WRONG) || (rc == ZW101_PASSWORD_ERROR))
    {
        s_connected = false;
        s_info_valid = false;
        s_verified = false;
        s_password_required = true;
        s_module_trusted = false;
    }
}

static void fp_print_sn_value(const char *label, const uint8_t *sn)
{
    uint8_t i;

    printf("%s", label);
    for(i = 0; i < FP_MODULE_SN_LEN; i++)
    {
        printf("%02X", (unsigned)sn[i]);
    }
    printf("\r\n");
}

/* The single module command allowed before trust is established is
 * PS_GetChipSN. Every console operation on the module calls this first. */
static bool fp_check_module_trust(bool verbose)
{
    uint8_t sn[FP_MODULE_SN_LEN];
    uint8_t trusted[FP_MODULE_SN_LEN];
    bool configured = false;
    uint8_t rc;

    if(ZW101_TRUSTED_SN_STR[0] != '\0')
    {
        configured = zw101_parse_hex(ZW101_TRUSTED_SN_STR, trusted, sizeof(trusted));
    }

    rc = zw101_get_chip_sn(sn);
    if(rc != ZW101_OK)
    {
        fp_print_result("read module SN", rc);
        printf("Module SN verification failed; module operations disabled.\r\n");
        s_module_trusted = false;
        return false;
    }

    if(!configured)
    {
        fp_print_sn_value("Module SN: ", sn);
        printf("Trusted SN is not configured or invalid; module operations disabled.\r\n");
        s_module_trusted = false;
        return false;
    }

    if(memcmp(sn, trusted, sizeof(sn)) == 0)
    {
        if(verbose)
        {
            fp_print_sn_value("Module SN: ", sn);
            printf("Trusted SN: %s\r\n", ZW101_TRUSTED_SN_STR);
            printf("Module SN trusted.\r\n");
        }
        s_module_trusted = true;
        return true;
    }

    fp_print_sn_value("Module SN: ", sn);
    printf("Trusted SN: %s\r\n", ZW101_TRUSTED_SN_STR);
    printf("Module SN mismatch; module operations disabled.\r\n");
    s_module_trusted = false;
    return false;
}

static bool fp_require_module_trust(void)
{
    if(!s_logged_in)
    {
        printf("Console locked; enter PIN first.\r\n");
        return false;
    }
    return fp_check_module_trust(false);
}

static bool fp_cmd_needs_module(const char *cmd)
{
    return fp_streq_ci(cmd, "status") || fp_streq_ci(cmd, "params") ||
           fp_streq_ci(cmd, "count") || fp_streq_ci(cmd, "scan") ||
           fp_streq_ci(cmd, "identify") || fp_streq_ci(cmd, "enroll") ||
           fp_streq_ci(cmd, "delete") || fp_streq_ci(cmd, "empty") ||
           fp_streq_ci(cmd, "led") || fp_streq_ci(cmd, "touch") ||
           fp_streq_ci(cmd, "password") || fp_streq_ci(cmd, "setpassword") ||
           fp_streq_ci(cmd, "sensor") || fp_streq_ci(cmd, "handshake") ||
           fp_streq_ci(cmd, "cancel");
}

static void fp_print_params(void)
{
    uint32_t baud = (uint32_t)s_info.baud_factor * 9600u;

    printf("params: enroll=%u template_size=%u capacity=%u score_level=%u\r\n",
           (unsigned)s_info.enroll_times, (unsigned)s_info.template_size,
           (unsigned)s_info.capacity, (unsigned)s_info.score_level);
    printf("        packet_code=%u baud=%u address=%08X\r\n",
           (unsigned)s_info.packet_size_code, (unsigned)baud,
           (unsigned)s_info.device_address);
}

static void fp_refresh_after_unlock(void)
{
    uint16_t templates = 0;
    uint8_t rc = zw101_read_params(&s_info);

    if(rc == ZW101_OK)
    {
        s_info_valid = true;
        fp_print_params();
    }
    else
    {
        s_info_valid = false;
        fp_print_result("read params", rc);
        fp_note_error(rc);
    }

    rc = zw101_template_count(&templates);
    if(rc == ZW101_OK)
    {
        printf("templates=%u\r\n", (unsigned)templates);
    }
    else
    {
        fp_print_result("template count", rc);
        fp_note_error(rc);
    }
}

static void fp_print_help(void)
{
    printf("Commands:\r\n");
    printf("  help                  show this help\r\n");
    printf("  status                unlock if needed, read params and template count\r\n");
    printf("  params                read and show module basic parameters\r\n");
    printf("  count                 show registered template count\r\n");
    printf("  sn                    read module SN and re-check trust\r\n");
    printf("  scan                  identify one finger (1:N), blocks while waiting\r\n");
    printf("  enroll <id> [count]   enroll finger; count defaults to module EnrollTimes\r\n");
    printf("  delete <id> [count]   delete template(s), default count=1\r\n");
    printf("  empty yes             clear the whole fingerprint database\r\n");
    printf("  led <color|off|breath|blink|auto|manual>\r\n");
    printf("  touch                 show current TOUCH_OUT pin level\r\n");
    printf("  password <hex8>       verify/unlock module password\r\n");
    printf("  setpassword <hex8> confirm  set module password (if module supports it)\r\n");
    printf("  sensor                run sensor self-check\r\n");
    printf("  handshake             send module handshake\r\n");
    printf("  cancel                cancel a running auto operation\r\n");
    printf("  version               show firmware version\r\n");
    printf("  lock                  lock the console and require PIN again\r\n");
    printf("Notes: scan/enroll block until finger capture or timeout.\r\n");
    printf("       Optional TOUCH_OUT to PA10 improves finger-release detection.\r\n");
    printf("       Default module password is 00000000. A non-default module password\r\n");
    printf("       can block GetChipSN at power-up, so the SN-first trust check fails.\r\n");
    printf("       Some HLK-ZW101 firmware does not persist PS_SetPwd across power cycles.\r\n");
    printf("       Module commands require the module SN to match the compile-time trusted SN.\r\n");
    printf("       GetChipSN is the only module command allowed to establish trust.\r\n");
}

/* ------------------------------------------------------------------------- */
/* Connection and capture helpers                                            */
/* ------------------------------------------------------------------------- */

static bool fp_ensure_ready(void)
{
    uint8_t rc;

    if(!s_verified)
    {
        if(s_password_required)
        {
            printf("ZW101 password required; use 'password <hex8>' to unlock.\r\n");
            return false;
        }

        rc = zw101_verify_password(0u);
        if(rc == ZW101_OK)
        {
            s_verified = true;
            s_connected = true;
            s_info_valid = false;
        }
        else if((rc == ZW101_PASSWORD_WRONG) || (rc == ZW101_PASSWORD_ERROR))
        {
            fp_note_error(rc);
            printf("ZW101 password required; use 'password <hex8>' to unlock.\r\n");
            return false;
        }
        else
        {
            fp_print_result("ZW101 verify default password", rc);
            fp_note_error(rc);
            return false;
        }
    }

    if(!s_connected)
    {
        rc = zw101_handshake();
        if(rc != ZW101_OK)
        {
            fp_print_result("ZW101 handshake", rc);
            if((rc == ZW101_PASSWORD_WRONG) || (rc == ZW101_PASSWORD_ERROR))
            {
                fp_note_error(rc);
                printf("ZW101 password required; use 'password <hex8>' to unlock.\r\n");
            }
            else
            {
                fp_note_error(rc);
                printf("check 3.3V/GND, PA8<-TX, PA9->RX, and 57600 baud\r\n");
            }
            s_connected = false;
            return false;
        }
        s_connected = true;
    }

    if(!s_info_valid)
    {
        rc = zw101_read_params(&s_info);
        if(rc != ZW101_OK)
        {
            fp_print_result("read params", rc);
            fp_note_error(rc);
            return false;
        }
        s_info_valid = true;
    }

    return true;
}

static uint16_t fp_capacity(void)
{
    if(s_info_valid && (s_info.capacity != 0u))
    {
        return s_info.capacity;
    }
    return 50u;
}

static uint8_t fp_default_enroll_count(void)
{
    if(s_info_valid && (s_info.enroll_times >= 2u) && (s_info.enroll_times <= 12u))
    {
        return (uint8_t)s_info.enroll_times;
    }
    return 5u;
}

static uint8_t fp_wait_image(uint32_t timeout_ms)
{
    uint32_t start = board_time_ms();

    for(;;)
    {
        uint8_t rc = zw101_get_image();

        if(rc == ZW101_OK)
        {
            return ZW101_OK;
        }

        if((rc == ZW101_NO_FINGER) || (rc == ZW101_TIMEOUT) ||
           (rc == ZW101_IMAGE_FAIL) || (rc == ZW101_IMAGE_DRY) ||
           (rc == ZW101_IMAGE_WET) || (rc == ZW101_IMAGE_MESSY) ||
           (rc == ZW101_RESIDUAL_FINGER) || (rc == ZW101_IMAGE_AREA_SMALL) ||
           (rc == ZW101_IMAGE_UNUSABLE))
        {
            if((uint32_t)(board_time_ms() - start) >= timeout_ms)
            {
                break;
            }
            mDelaymS(FP_CAPTURE_RETRY_MS);
            continue;
        }

        if(rc == ZW101_ERR_TIMEOUT)
        {
            (void)zw101_cancel();
            return rc;
        }
        return rc;
    }

    (void)zw101_cancel();
    return ZW101_ERR_TIMEOUT;
}

static void fp_wait_release(void)
{
    uint32_t start;

    printf("Lift finger...\r\n");
    if(!fp_touch_down())
    {
        /* If TOUCH_OUT is not wired the pin is pulled low; give the user a
         * short moment to lift the finger before the next prompt. */
        mDelaymS(FP_RELEASE_FALLBACK_MS);
        return;
    }

    start = board_time_ms();
    while(fp_touch_down())
    {
        if((uint32_t)(board_time_ms() - start) >= FP_RELEASE_TIMEOUT_MS)
        {
            printf("WARN: finger release timeout\r\n");
            return;
        }
        mDelaymS(10);
    }
}

/* ------------------------------------------------------------------------- */
/* Workflows                                                                 */
/* ------------------------------------------------------------------------- */

static void fp_trigger_scan(void)
{
    uint16_t finger_id = 0xFFFFu;
    uint16_t score = 0;
    uint16_t capacity;
    uint8_t rc;

    if(!fp_ensure_ready())
    {
        return;
    }

    printf("Place finger for identification (up to 10s)...\r\n");
    rc = fp_wait_image(FP_FINGER_TIMEOUT_MS);
    if(rc != ZW101_OK)
    {
        fp_print_result("capture", rc);
        fp_note_error(rc);
        return;
    }

    rc = zw101_image2tz(1);
    if(rc != ZW101_OK)
    {
        fp_print_result("generate feature", rc);
        fp_note_error(rc);
        return;
    }

    capacity = fp_capacity();
    rc = zw101_search(1, 0, capacity, &finger_id, &score);
    if(rc == ZW101_OK)
    {
        printf("MATCH id=%u score=%u\r\n", (unsigned)finger_id, (unsigned)score);
    }
    else if(rc == ZW101_NOT_FOUND)
    {
        printf("NO MATCH\r\n");
    }
    else
    {
        fp_print_result("search", rc);
    }
    fp_note_error(rc);

    fp_wait_release();
}

static void fp_trigger_enroll(uint16_t id, uint8_t count)
{
    uint8_t rc;
    uint8_t i;
    uint16_t templates = 0;

    if(!fp_ensure_ready())
    {
        return;
    }

    printf("Enroll id=%u, captures=%u\r\n", (unsigned)id, (unsigned)count);

    for(i = 1; i <= count; i++)
    {
        printf("Place finger (%u/%u)...\r\n", (unsigned)i, (unsigned)count);
        rc = fp_wait_image(FP_FINGER_TIMEOUT_MS);
        if(rc != ZW101_OK)
        {
            fp_print_result("capture", rc);
            fp_note_error(rc);
            return;
        }

        rc = zw101_image2tz(i);
        if(rc != ZW101_OK)
        {
            fp_print_result("generate feature", rc);
            fp_note_error(rc);
            return;
        }
        printf("Captured %u/%u\r\n", (unsigned)i, (unsigned)count);
        fp_wait_release();
    }

    printf("Combining features...\r\n");
    rc = zw101_create_model();
    if(rc != ZW101_OK)
    {
        fp_print_result("create model", rc);
        fp_note_error(rc);
        return;
    }

    rc = zw101_store_model(id, 1);
    if(rc != ZW101_OK)
    {
        fp_print_result("store model", rc);
        fp_note_error(rc);
        return;
    }

    printf("ENROLL OK id=%u\r\n", (unsigned)id);

    if(zw101_template_count(&templates) == ZW101_OK)
    {
        printf("templates=%u\r\n", (unsigned)templates);
    }
}

static void fp_trigger_delete(uint16_t id, uint16_t count)
{
    uint8_t rc;

    if(!fp_ensure_ready())
    {
        return;
    }

    rc = zw101_delete(id, count);
    fp_print_result("delete", rc);
    fp_note_error(rc);
}

static void fp_colors_parse(const char *name, uint8_t *color)
{
    if(fp_streq_ci(name, "off"))
    {
        *color = 0x00;
    }
    else if(fp_streq_ci(name, "blue"))
    {
        *color = 0x01;
    }
    else if(fp_streq_ci(name, "green"))
    {
        *color = 0x02;
    }
    else if(fp_streq_ci(name, "red"))
    {
        *color = 0x04;
    }
    else if(fp_streq_ci(name, "cyan"))
    {
        *color = 0x03;
    }
    else if(fp_streq_ci(name, "magenta"))
    {
        *color = 0x05;
    }
    else if(fp_streq_ci(name, "yellow"))
    {
        *color = 0x06;
    }
    else if(fp_streq_ci(name, "white"))
    {
        *color = 0x07;
    }
    else
    {
        *color = 0xFFu;
    }
}

static bool fp_trigger_led(char *arg)
{
    char *cursor = arg;
    char *mode;
    char *color_name;
    uint8_t color = 0;
    uint8_t func;
    uint8_t rc;

    mode = fp_next_token(&cursor);
    color_name = fp_next_token(&cursor);

    if(mode == NULL)
    {
        printf("usage: led <color|off|breath|blink|auto|manual>\r\n");
        return false;
    }

    if(fp_streq_ci(mode, "auto"))
    {
        rc = zw101_set_led_mode(0xFFu);
        fp_print_result("LED auto mode", rc);
        fp_note_error(rc);
        return true;
    }
    if(fp_streq_ci(mode, "manual"))
    {
        rc = zw101_set_led_mode(0x00u);
        fp_print_result("LED manual mode", rc);
        fp_note_error(rc);
        return true;
    }

    if(color_name != NULL)
    {
        fp_colors_parse(color_name, &color);
        if(color == 0xFFu)
        {
            printf("unknown color '%s'\r\n", color_name);
            return false;
        }
    }

    if(fp_streq_ci(mode, "off"))
    {
        func = 0x04u;
        color = 0x00u;
    }
    else if(fp_streq_ci(mode, "breath"))
    {
        func = 0x01u;
        if(color_name == NULL)
        {
            color = 0x01u;
        }
    }
    else if(fp_streq_ci(mode, "blink"))
    {
        func = 0x02u;
        if(color_name == NULL)
        {
            color = 0x04u;
        }
    }
    else
    {
        fp_colors_parse(mode, &color);
        if(color == 0xFFu)
        {
            printf("unknown LED mode '%s'\r\n", mode);
            return false;
        }
        func = 0x03u;
        color_name = NULL;
    }

    (void)color_name;
    rc = zw101_control_led(func, color, color, (func == 0x02u) ? 3u : 0u);
    fp_print_result("LED", rc);
    fp_note_error(rc);
    return true;
}

/* ------------------------------------------------------------------------- */
/* Console command handlers                                                  */
/* ------------------------------------------------------------------------- */

static void fp_execute(char *line)
{
    char *cmd;
    char *arg;
    char *sp;
    uint32_t value = 0;
    uint8_t rc;

    line = fp_trim(line);
    if(*line == '\0')
    {
        fp_prompt();
        return;
    }

    cmd = line;
    sp = strchr(line, ' ');
    if(sp != NULL)
    {
        *sp = '\0';
        arg = fp_trim(sp + 1);
    }
    else
    {
        arg = line + strlen(line);
    }
    cmd = fp_trim(cmd);

    if(fp_cmd_needs_module(cmd) && !fp_require_module_trust())
    {
        fp_prompt();
        return;
    }

    if(fp_streq_ci(cmd, "help") || fp_streq_ci(cmd, "?"))
    {
        fp_print_help();
    }
    else if(fp_streq_ci(cmd, "status"))
    {
        if(fp_ensure_ready())
        {
            fp_refresh_after_unlock();
            printf("touch=%u\r\n", fp_touch_down() ? 1u : 0u);
        }
    }
    else if(fp_streq_ci(cmd, "params"))
    {
        if(fp_ensure_ready())
        {
            rc = zw101_read_params(&s_info);
            if(rc == ZW101_OK)
            {
                s_info_valid = true;
                fp_print_params();
            }
            else
            {
                s_info_valid = false;
                fp_print_result("read params", rc);
                fp_note_error(rc);
            }
        }
    }
    else if(fp_streq_ci(cmd, "count"))
    {
        uint16_t templates = 0;

        if(fp_ensure_ready())
        {
            rc = zw101_template_count(&templates);
            if(rc == ZW101_OK)
            {
                printf("templates=%u\r\n", (unsigned)templates);
            }
            else
            {
                fp_print_result("template count", rc);
                fp_note_error(rc);
            }
        }
    }
    else if(fp_streq_ci(cmd, "sn"))
    {
        (void)fp_check_module_trust(true);
    }
    else if(fp_streq_ci(cmd, "scan") || fp_streq_ci(cmd, "identify"))
    {
        fp_trigger_scan();
    }
    else if(fp_streq_ci(cmd, "enroll"))
    {
        char *cursor = arg;
        char *id_text = fp_next_token(&cursor);
        char *count_text = fp_next_token(&cursor);
        uint32_t id = 0;
        uint32_t count = 0;

        if((id_text == NULL) || !fp_parse_u32_dec(id_text, &id) || (id > 0xFFFFu))
        {
            printf("usage: enroll <id> [count]\r\n");
        }
        else if(count_text == NULL)
        {
            fp_trigger_enroll((uint16_t)id, fp_default_enroll_count());
        }
        else if(!fp_parse_u32_dec(count_text, &count) || (count < 2u) || (count > 12u))
        {
            printf("ERR: count must be 2..12\r\n");
        }
        else
        {
            fp_trigger_enroll((uint16_t)id, (uint8_t)count);
        }
    }
    else if(fp_streq_ci(cmd, "delete"))
    {
        char *cursor = arg;
        char *id_text = fp_next_token(&cursor);
        char *count_text = fp_next_token(&cursor);
        uint32_t id = 0;
        uint32_t count = 1;

        if((id_text == NULL) || !fp_parse_u32_dec(id_text, &id) || (id > 0xFFFFu))
        {
            printf("usage: delete <id> [count]\r\n");
        }
        else if((count_text != NULL) &&
                (!fp_parse_u32_dec(count_text, &count) || (count == 0u) || (count > 0xFFFFu)))
        {
            printf("ERR: invalid count\r\n");
        }
        else
        {
            fp_trigger_delete((uint16_t)id, (uint16_t)count);
        }
    }
    else if(fp_streq_ci(cmd, "empty"))
    {
        if(!fp_streq_ci(arg, "yes"))
        {
            printf("usage: empty yes\r\n");
        }
        else if(fp_ensure_ready())
        {
            rc = zw101_empty();
            fp_print_result("empty database", rc);
            fp_note_error(rc);
        }
    }
    else if(fp_streq_ci(cmd, "led"))
    {
        if(fp_ensure_ready())
        {
            (void)fp_trigger_led(arg);
        }
    }
    else if(fp_streq_ci(cmd, "touch"))
    {
        printf("touch=%u\r\n", fp_touch_down() ? 1u : 0u);
    }
    else if(fp_streq_ci(cmd, "password"))
    {
        if(!fp_parse_hex32(arg, &value))
        {
            printf("usage: password <hex8>, e.g. 00000000\r\n");
        }
        else
        {
            rc = zw101_verify_password(value);
            if(rc == ZW101_OK)
            {
                s_verified = true;
                s_connected = true;
                s_info_valid = false;
                s_password_required = false;
                printf("verify password: OK\r\n");
                fp_refresh_after_unlock();
            }
            else
            {
                fp_print_result("verify password", rc);
                fp_note_error(rc);
                if((rc == ZW101_PASSWORD_WRONG) || (rc == ZW101_PASSWORD_ERROR))
                {
                    printf("ZW101 still locked; use 'password <hex8>'.\r\n");
                }
            }
        }
    }
    else if(fp_streq_ci(cmd, "setpassword"))
    {
        char *cursor = arg;
        char *pw_text = fp_next_token(&cursor);
        char *confirm = fp_next_token(&cursor);

        if((pw_text == NULL) || !fp_parse_hex32(pw_text, &value) ||
           (confirm == NULL) || !fp_streq_ci(confirm, "confirm"))
        {
            printf("usage: setpassword <hex8> confirm\r\n");
            printf("WARNING: a forgotten password may make the module unusable.\r\n");
        }
        else if(fp_ensure_ready())
        {
            rc = zw101_set_password(value);
            if(rc == ZW101_OK)
            {
                printf("set password: OK\r\n");
                rc = zw101_verify_password(value);
                if(rc == ZW101_OK)
                {
                    s_verified = true;
                    s_connected = true;
                    s_info_valid = false;
                    s_password_required = false;
                    printf("new password verified: OK\r\n");
                    printf("WARN: some HLK-ZW101 firmware does not persist SetPwd.\r\n");
                    printf("Power-cycle the module and run 'password <hex8>' to verify.\r\n");
                    printf("WARN: a non-default module password can block GetChipSN after\r\n");
                    printf("      power-up; the SN-first trust check will then fail.\r\n");
                    fp_refresh_after_unlock();
                }
                else
                {
                    fp_print_result("verify new password", rc);
                    fp_note_error(rc);
                }
            }
            else
            {
                fp_print_result("set password", rc);
                fp_note_error(rc);
            }
        }
    }
    else if(fp_streq_ci(cmd, "sensor"))
    {
        if(fp_ensure_ready())
        {
            rc = zw101_check_sensor();
            fp_print_result("check sensor", rc);
            fp_note_error(rc);
        }
    }
    else if(fp_streq_ci(cmd, "handshake"))
    {
        if(fp_ensure_ready())
        {
            rc = zw101_handshake();
            fp_print_result("handshake", rc);
            if(rc != ZW101_OK)
            {
                fp_note_error(rc);
            }
        }
    }
    else if(fp_streq_ci(cmd, "cancel"))
    {
        rc = zw101_cancel();
        fp_print_result("cancel", rc);
        fp_note_error(rc);
    }
    else if(fp_streq_ci(cmd, "version"))
    {
        printf("CH585 ZW101 Fingerprint Controller v%s (%s %s)\r\n",
               FP_CLI_VERSION, __DATE__, __TIME__);
    }
    else if(fp_streq_ci(cmd, "lock"))
    {
        s_logged_in = false;
        s_module_trusted = false;
        s_connected = false;
        s_info_valid = false;
        s_verified = false;
        s_password_required = false;
        printf("Console locked.\r\n");
    }
    else
    {
        printf("ERR unknown command (try help)\r\n");
    }

    fp_prompt();
}

static void fp_try_pin(void)
{
    char *pin;

    s_line[s_line_len] = '\0';
    pin = fp_trim(s_line);

    if(*pin == '\0')
    {
        /* ignore an empty line */
    }
    else if(CONSOLE_PIN[0] == '\0')
    {
        printf("PIN is not configured; console remains locked.\r\n");
    }
    else if(strcmp(pin, CONSOLE_PIN) == 0)
    {
        memset(s_line, 0, sizeof(s_line));
        s_line_len = 0;
        s_line_overflow = false;
        s_logged_in = true;
        printf("PIN OK\r\n");
        printf("Verifying ZW101 module SN...\r\n");
        (void)fp_check_module_trust(true);
        printf("Type 'help' for commands, 'sn' to re-check module SN, 'lock' to lock.\r\n");
    }
    else
    {
        printf("PIN error\r\n");
        mDelaymS(1000);
    }

    memset(s_line, 0, sizeof(s_line));
    s_line_len = 0;
    s_line_overflow = false;
    fp_prompt();
}

static void fp_line_done(void)
{
    if(s_line_overflow)
    {
        if(s_logged_in)
        {
            printf("ERR line too long\r\n");
        }
        else
        {
            printf("PIN error (line too long)\r\n");
        }
    }
    else
    {
        s_line[s_line_len] = '\0';
        if(!s_logged_in)
        {
            fp_try_pin();
            return;
        }
        if(*fp_trim(s_line) != '\0')
        {
            fp_execute(s_line);
            s_line_len = 0;
            s_line_overflow = false;
            return;
        }
    }

    s_line_len = 0;
    s_line_overflow = false;
    fp_prompt();
}

/* ------------------------------------------------------------------------- */
/* Public entry points                                                       */
/* ------------------------------------------------------------------------- */

void fp_cli_init(void)
{
    s_line_len = 0;
    s_line_overflow = false;
    s_connected = false;
    s_info_valid = false;
    s_verified = false;
    s_password_required = false;
    s_logged_in = false;
    s_module_trusted = false;
    memset(&s_info, 0, sizeof(s_info));

    printf("\r\n");
    printf("CH585 ZW101 Fingerprint Controller v%s\r\n", FP_CLI_VERSION);
    printf("Console UART0: PA14 TX / PA15 RX, 115200 8N1\r\n");
    printf("ZW101  UART1: PA8 RX <- module TX, PA9 TX -> module RX, 57600 8N1\r\n");
    printf("Optional: PA10 <- module TOUCH_OUT (pin 2, active high)\r\n");
    printf("Power: 3.3V -> VCC (pin 3) and V_SENSOR (pin 1), GND (pin 6)\r\n");
    printf("Console locked. Enter the compile-time PIN to continue.\r\n");
    if(strcmp(CONSOLE_PIN, "123456") == 0)
    {
        printf("WARN: default compile-time PIN is in use; rebuild with PIN=...\r\n");
    }
    if(ZW101_TRUSTED_SN_STR[0] == '\0')
    {
        printf("WARN: trusted module SN is not configured; module operations will be denied.\r\n");
    }
    printf("PIN input is not echoed by the firmware; disable local echo in the terminal.\r\n");
    fp_prompt();
}

void fp_cli_feed(uint8_t c)
{
    if((c == '\r') || (c == '\n'))
    {
        fp_line_done();
        return;
    }

    if((c == 0x08u) || (c == 0x7Fu))
    {
        if(s_line_len > 0u)
        {
            s_line_len--;
        }
        return;
    }

    if(c == '\t')
    {
        c = ' ';
    }

    if((c < 0x20u) || (c > 0x7Eu))
    {
        return;
    }

    if(s_line_len < (FP_LINE_MAX - 1u))
    {
        s_line[s_line_len++] = (char)c;
    }
    else
    {
        s_line_overflow = true;
    }
}
