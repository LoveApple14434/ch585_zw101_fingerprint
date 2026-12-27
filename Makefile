# CH585 EVT + HLK-ZW101 fingerprint module
#
#   make          build firmware
#   make test     host unit tests for the protocol helpers
#   make clean

PROJECT   := zw101_fp
BUILD     := build
TOOLCHAIN ?= /opt/wch/mounriver-studio-toolchain-riscv-gcc15
CROSS     ?= $(TOOLCHAIN)/bin/riscv32-wch-elf-
CC        := $(CROSS)gcc
OBJCOPY   := $(CROSS)objcopy
SIZE      := $(CROSS)size
HOST_CC   ?= gcc
EXTRA_CFLAGS ?=

# Compile-time console PIN and trusted 32-byte module SN (64 hex digits).
PIN ?= 123456
SN  ?=
TEST_PIN ?= 123456
TEST_SN  ?= 000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F

ifeq ($(PIN),123456)
$(warning Using the default console PIN 123456; set PIN=... for real use.)
endif
ifeq ($(SN),)
$(warning ZW101_TRUSTED_SN is empty: all module operations will be denied.)
endif

ARCH_FLAGS := -march=rv32imac_zaamo_zalrsc_zba_zbb_zbc_zbs_xw -mabi=ilp32 -mcmodel=medlow

CFLAGS := $(ARCH_FLAGS) -Os -g -fmessage-length=0 -fsigned-char \
          -ffunction-sections -fdata-sections -fno-common -std=gnu11 \
          -DDEBUG=0 \
          -DSYSCLK_FREQ=CLK_SOURCE_HSE_PLL_78MHz -DFREQ_SYS=78000000 \
          -DCONSOLE_PIN='"$(PIN)"' \
          -DZW101_TRUSTED_SN_STR='"$(SN)"' \
          -Isrc \
          -Ivendor/CH585_SDK/RVMSIS \
          -Ivendor/CH585_SDK/StdPeriphDriver/inc

LDFLAGS := $(ARCH_FLAGS) -nostartfiles -Wl,--gc-sections \
           --specs=nano.specs --specs=nosys.specs \
           -T vendor/CH585_SDK/Ld/Link.ld \
           -Lvendor/CH585_SDK/StdPeriphDriver \
           -Wl,-Map=$(BUILD)/$(PROJECT).map,--print-memory-usage

LIBS := -lISP585 -lprintf -lc -lgcc

SDK_SOURCES := $(wildcard vendor/CH585_SDK/StdPeriphDriver/*.c)
APP_SOURCES := $(wildcard src/*.c)

SDK_OBJS := $(patsubst vendor/CH585_SDK/StdPeriphDriver/%.c,$(BUILD)/obj/vendor/CH585_SDK/StdPeriphDriver/%.o,$(SDK_SOURCES))
APP_OBJS := $(patsubst src/%.c,$(BUILD)/obj/src/%.o,$(APP_SOURCES))
STARTUP_OBJ := $(BUILD)/obj/vendor/CH585_SDK/Startup/startup_CH585.o

ELF := $(BUILD)/$(PROJECT).elf
HEX := $(BUILD)/$(PROJECT).hex
BIN := $(BUILD)/$(PROJECT).bin

all: $(HEX) $(BIN)

$(ELF): $(APP_OBJS) $(SDK_OBJS) $(STARTUP_OBJ) | $(BUILD)
	$(CC) $(APP_OBJS) $(SDK_OBJS) $(STARTUP_OBJ) $(LDFLAGS) $(LIBS) -o $@
	$(SIZE) $@

$(HEX): $(ELF)
	$(OBJCOPY) -O ihex $< $@

$(BIN): $(ELF)
	$(OBJCOPY) -O binary $< $@

$(BUILD)/obj/src/%.o: src/%.c | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(EXTRA_CFLAGS) -c $< -o $@

$(BUILD)/obj/vendor/%.o: vendor/%.c | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(EXTRA_CFLAGS) -c $< -o $@

$(STARTUP_OBJ): vendor/CH585_SDK/Startup/startup_CH585.S | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(EXTRA_CFLAGS) -c $< -o $@

$(BUILD):
	@mkdir -p $@

$(BUILD)/test_zw101_proto: src/zw101_proto.c src/zw101_proto.h tests/test_zw101_proto.c | $(BUILD)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -Isrc src/zw101_proto.c tests/test_zw101_proto.c -o $@

$(BUILD)/test_fp_cli: src/fp_cli.c src/fp_cli.h src/fp_config.h src/zw101.h src/zw101_proto.h src/board.h tests/test_fp_cli.c tests/host_include/CH58x_common.h | $(BUILD)
	$(HOST_CC) -std=c11 -Wall -Wextra -Werror -Isrc -Itests/host_include \
		-DCONSOLE_PIN='"$(TEST_PIN)"' -DZW101_TRUSTED_SN_STR='"$(TEST_SN)"' \
		src/fp_cli.c src/zw101_proto.c tests/test_fp_cli.c -o $@

test: $(BUILD)/test_zw101_proto $(BUILD)/test_fp_cli
	$(BUILD)/test_zw101_proto
	$(BUILD)/test_fp_cli

clean:
	rm -rf $(BUILD)

.PHONY: all test clean
