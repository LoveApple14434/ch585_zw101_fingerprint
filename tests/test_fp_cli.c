/*
 * Host test for fp_cli.c using stubbed ZW101 functions.
 * This validates the console parser and application workflows, not the UART1
 * hardware link.
 */
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "board.h"
#include "fp_cli.h"
#include "zw101.h"

/* ---------------- stubbed hardware ---------------- */

void mDelaymS(uint16_t ms)
{
    (void)ms;
}

uint32_t board_time_ms(void)
{
    return 0;
}

/* ---------------- stubbed ZW101 module ---------------- */

static uint16_t s_template_count = 3;
static uint32_t s_fake_password = 0;
static bool s_fake_verified = false;
static bool s_fake_sn_bad = false;

uint8_t zw101_handshake(void)
{
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    return ZW101_OK;
}

uint8_t zw101_verify_password(uint32_t password)
{
    if(password == s_fake_password)
    {
        s_fake_verified = true;
        return ZW101_OK;
    }
    s_fake_verified = false;
    return ZW101_PASSWORD_WRONG;
}

uint8_t zw101_set_password(uint32_t password)
{
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    s_fake_password = password;
    s_fake_verified = false;
    return ZW101_OK;
}

uint8_t zw101_read_params(zw101_info_t *info)
{
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    memset(info, 0, sizeof(*info));
    info->enroll_times = 2;
    info->template_size = 12288;
    info->capacity = 10;
    info->score_level = 2;
    info->device_address = 0xFFFFFFFFu;
    info->packet_size_code = 2;
    info->baud_factor = 6;
    return ZW101_OK;
}

uint8_t zw101_template_count(uint16_t *count)
{
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    *count = s_template_count;
    return ZW101_OK;
}

uint8_t zw101_get_chip_sn(uint8_t sn[32])
{
    uint8_t i;

    /* With the default password (0) the module accepts GetChipSN directly.
     * Once a non-zero password is set it must be verified first. */
    if((s_fake_password != 0u) && !s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    for(i = 0; i < 32; i++)
    {
        sn[i] = s_fake_sn_bad ? (uint8_t)(0xFFu - i) : i;
    }
    return ZW101_OK;
}

uint8_t zw101_check_sensor(void)
{
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    return ZW101_OK;
}

uint8_t zw101_get_image(void)
{
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    return ZW101_OK;
}

uint8_t zw101_image2tz(uint8_t slot)
{
    (void)slot;
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    return ZW101_OK;
}

uint8_t zw101_search(uint8_t slot, uint16_t start_page, uint16_t page_num,
                     uint16_t *finger_id, uint16_t *score)
{
    (void)slot;
    (void)start_page;
    (void)page_num;
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    *finger_id = 7;
    *score = 80;
    return ZW101_OK;
}

uint8_t zw101_create_model(void)
{
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    return ZW101_OK;
}

uint8_t zw101_store_model(uint16_t id, uint8_t slot)
{
    (void)id;
    (void)slot;
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    s_template_count++;
    return ZW101_OK;
}

uint8_t zw101_load_model(uint16_t id, uint8_t slot)
{
    (void)id;
    (void)slot;
    return ZW101_OK;
}

uint8_t zw101_delete(uint16_t id, uint16_t count)
{
    (void)id;
    (void)count;
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    return ZW101_OK;
}

uint8_t zw101_empty(void)
{
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    s_template_count = 0;
    return ZW101_OK;
}

uint8_t zw101_control_led(uint8_t func, uint8_t start_color, uint8_t end_color, uint8_t cycles)
{
    (void)func;
    (void)start_color;
    (void)end_color;
    (void)cycles;
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    return ZW101_OK;
}

uint8_t zw101_set_led_mode(uint8_t mode)
{
    (void)mode;
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    return ZW101_OK;
}

uint8_t zw101_cancel(void)
{
    if(!s_fake_verified)
    {
        return ZW101_PASSWORD_WRONG;
    }
    return ZW101_OK;
}

/* ---------------- test utilities ---------------- */

static void feed(const char *text)
{
    while(*text != '\0')
    {
        fp_cli_feed((uint8_t)*text++);
    }
}

static char *read_capture(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *buf;
    long size;

    if(f == NULL)
    {
        return NULL;
    }
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (char *)malloc((size_t)size + 1u);
    if(buf != NULL)
    {
        if(fread(buf, 1, (size_t)size, f) != (size_t)size)
        {
            free(buf);
            buf = NULL;
        }
        else
        {
            buf[size] = '\0';
        }
    }
    fclose(f);
    return buf;
}

static int check_contains(const char *buf, const char *needle)
{
    if(strstr(buf, needle) == NULL)
    {
        fprintf(stderr, "test_fp_cli: missing expected text: %s\n", needle);
        return 1;
    }
    return 0;
}

int main(void)
{
    const char *log_path = "build/fp_cli_output.log";
    int saved_fd;
    int log_fd;
    char *buf;
    int failures = 0;

    saved_fd = dup(STDOUT_FILENO);
    if(saved_fd < 0)
    {
        perror("dup");
        return 1;
    }
    log_fd = open(log_path, O_CREAT | O_WRONLY | O_TRUNC, 0644);
    if(log_fd < 0)
    {
        perror("open");
        return 1;
    }
    if(dup2(log_fd, STDOUT_FILENO) < 0)
    {
        perror("dup2");
        return 1;
    }
    close(log_fd);

    fp_cli_init();

    /* Console must be locked at power-up. These lines are treated as PINs. */
    feed("help\r");
    feed("000000\r");
    feed("123456\r");

    feed("help\r");
    feed("status\r");
    feed("scan\r");
    feed("enroll 1\r");
    feed("enroll 2 2\r");
    feed("enroll 3 1\r");
    feed("delete 1\r");
    feed("delete 2 xx\r");
    feed("empty\r");
    feed("empty yes\r");
    feed("led red\r");
    feed("led breath blue\r");
    feed("led auto\r");
    feed("sn\r");
    feed("count\r");
    feed("password 00000000\r");
    feed("sensor\r");
    feed("touch\r");
    feed("cancel\r");
    feed("version\r");
    feed("unknown-command\r");

    /* A different module SN must be refused before any module command. */
    s_fake_sn_bad = true;
    feed("status\r");
    s_fake_sn_bad = false;
    feed("status\r");

    feed("setpassword 12345678 confirm\r");

    /* Simulate a module power cycle. SetPwd changed the module password, and
     * the strict SN-first rule means GetChipSN is now rejected until the
     * password is verified -- so the module must be reported as untrusted. */
    s_fake_verified = false;
    fp_cli_init();
    feed("123456\r");
    feed("scan\r");
    feed("password 12345678\r");
    feed("status\r");

    fflush(stdout);
    if(dup2(saved_fd, STDOUT_FILENO) < 0)
    {
        perror("dup2 restore");
        return 1;
    }
    close(saved_fd);

    buf = read_capture(log_path);
    if(buf == NULL)
    {
        fprintf(stderr, "test_fp_cli: cannot read %s\n", log_path);
        return 1;
    }

    failures += check_contains(buf, "Commands:");
    failures += check_contains(buf, "params: enroll=2 template_size=12288 capacity=10 score_level=2");
    failures += check_contains(buf, "templates=3");
    failures += check_contains(buf, "MATCH id=7 score=80");
    failures += check_contains(buf, "Enroll id=1, captures=2");
    failures += check_contains(buf, "ENROLL OK id=1");
    failures += check_contains(buf, "ERR: count must be 2..12");
    failures += check_contains(buf, "delete: OK");
    failures += check_contains(buf, "ERR: invalid count");
    failures += check_contains(buf, "usage: empty yes");
    failures += check_contains(buf, "empty database: OK");
    failures += check_contains(buf, "LED: OK");
    failures += check_contains(buf, "LED auto mode: OK");
    failures += check_contains(buf, "Module SN: 000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F");
    failures += check_contains(buf, "Module SN trusted.");
    failures += check_contains(buf, "PIN error");
    failures += check_contains(buf, "PIN OK");
    failures += check_contains(buf, "Module SN mismatch; module operations disabled.");
    failures += check_contains(buf, "verify password: OK");
    failures += check_contains(buf, "check sensor: OK");
    failures += check_contains(buf, "touch=0");
    failures += check_contains(buf, "cancel: OK");
    failures += check_contains(buf, "CH585 ZW101 Fingerprint Controller v1.0");
    failures += check_contains(buf, "ERR unknown command");
    failures += check_contains(buf, "set password: OK");
    failures += check_contains(buf, "new password verified: OK");
    failures += check_contains(buf, "read module SN: password wrong (0x13)");
    failures += check_contains(buf, "Module SN verification failed; module operations disabled.");

    free(buf);
    if(failures == 0)
    {
        fprintf(stderr, "test_fp_cli: all tests passed\n");
        return 0;
    }
    fprintf(stderr, "test_fp_cli: %d failure(s)\n", failures);
    return 1;
}
