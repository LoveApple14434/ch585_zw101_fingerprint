# CH585 EVT + HLK-ZW101 指纹模块控制例程

用 CH585 EVT 通过 UART1 控制海凌科 HLK-ZW101 半导体指纹模块的完整工程：

- 上电后控制台先要求输入编译期指定的 PIN；PIN 未通过前不访问 ZW101。
- 任何 ZW101 操作前先读取模块 SN，并与编译期指定的信任 SN 比较；不匹配则禁用模块操作。
- 指纹录入（`enroll`）、1:N 识别（`scan`）、删除（`delete`）、清空（`empty`）。
- 模块 RGB 指示灯控制、传感器自检、密码验证/设置（是否支持持久化取决于模组固件）、取消指令。
- UART0 命令行控制，115200 8N1；ZW101 使用 UART1，57600 8N1。
- ZW101 协议层与 UART 硬件解耦，可在主机上做单元测试。
- 可选连接 `TOUCH_OUT` 到 PA10，用于可靠判断手指按下/抬起。

协议依据 ZW101 用户手册和 HLK-ZW101 规格书实现，并参考了
[SHIKE888/ZW_fingerprint](https://github.com/SHIKE888/ZW_fingerprint) 的 Arduino 库实现方式。

---

## 1. 硬件接线

### 1.1 ZW101 接口

HLK-ZW101 是 6-pin MX1.0-6P 接口，3.3V TTL 电平：

| ZW101 引脚 | 名称 | 连接到 CH585 EVT | 说明 |
| --- | --- | --- | --- |
| 1 | V_SENSOR | 3.3V | 触摸传感器供电，需要一直供电 |
| 2 | TOUCH_OUT | PA10（可选） | 活体/触摸信号，高有效 |
| 3 | VCC | 3.3V | 指纹模组主供电 |
| 4 | TX | PA8（UART1_RX） | 模组 TX → CH585 RX |
| 5 | RX | PA9（UART1_TX） | CH585 TX → 模组 RX |
| 6 | GND | GND | 必须共地 |

- 模组 UART 是 **3.3V TTL**，不要接 5V 或 RS-232 电平。
- `V_SENSOR` 和 `VCC` 都接到 3.3V，GND 必须共地。
- 模组峰值电流约 40mA，CH585 EVT 板上的 3.3V 电源通常可以满足。
- **不要同时连接模组的 USB 接口和 UART**：手册说明 USB 优先，同时接时 UART 不工作。
- `TOUCH_OUT` 是 3.3V 高有效信号。接到 PA10 后，固件能判断手指是否抬起；不接也能用，
  但录入过程中需要根据串口提示手动移开手指。

### 1.2 CH585 EVT 引脚

| 用途 | CH585 引脚 | 参数 |
| --- | --- | --- |
| 控制台 / 下载 UART0 | PA14 TXD0、PA15 RXD0 | 115200 8N1 |
| ZW101 UART1 | PA8 RXD1、PA9 TXD1 | 57600 8N1 |
| 可选触摸输入 | PA10 | 高有效，内部下拉 |
| 电源 | 3.3V、GND | 与 ZW101 共地 |

注意：

- PA8/PA9 同时也是 CH585 的串口 ISP 下载引脚之一。使用 UART1 下载程序时，
  建议先断开 ZW101 的 TX 线，或者改用 UART0（PA14/PA15）下载。
- **CH585F / CH584F** 的 PA9 与 PB9 在芯片内部短接。如果使用 F 系列且板子上
  PB9 接了 NFC 电路，请确认它不会干扰 UART1 的 PA9 输出；必要时改用其他 UART
  引脚并修改 `src/zw101.c` 的初始化。
- 本工程不使用 NFC，也不占用 TIMER0/TIMER3；使用 UART1 中断和 SysTick 1ms 中断。

---

## 2. 目录结构

```
zw101_fp/
├── Makefile
├── README.md
├── src/
│   ├── main.c              入口：初始化、启动命令行
│   ├── board.c / .h        78MHz 时钟、UART0、SysTick 1ms 时基
│   ├── fp_config.h         编译期控制台 PIN 与信任模块 SN
│   ├── zw101_proto.c / .h  ZW101 帧格式、校验和、纯协议工具（可主机测试）
│   ├── zw101.c / .h        UART1 中断环形缓冲、收包状态机、ZW101 命令封装
│   └── fp_cli.c / .h       UART0 命令行、录入/识别流程、LED/维护命令
├── tests/
│   ├── test_zw101_proto.c  协议组帧/解析/校验单元测试
│   ├── test_fp_cli.c       命令行与业务流程主机测试（桩模块）
│   └── host_include/       主机测试用的最小硬件头文件
└── vendor/CH585_SDK/       ref 中复制的 CH585 最小 SDK
```

---

## 3. 编译与烧录

```bash
make clean
make PIN=你的PIN SN=你的模块SN
make test
```

`PIN` 和 `SN` 会通过 `-D` 传入，也可以直接修改 `src/fp_config.h` 中的
`CONSOLE_PIN` 和 `ZW101_TRUSTED_SN_STR`：

- `PIN`：控制台开机 PIN，默认值 `123456` 只用于引导，实际使用请改掉。
- `SN`：32 字节 ZW101 芯片 SN 的 64 位十六进制字符串，例如：

  ```bash
  make PIN=135790 SN=000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F
  ```

  `zw101_parse_hex()` 会忽略 `:`、`-`、`_` 和空格分隔符，所以也可以写成分组形式。

> 默认 `SN` 为空。此时固件仍能编译和运行，但所有模块命令都会被拒绝，只适合用作
> “读取模块 SN”的引导固件。Makefile 会给出警告。为了安全，默认就是失败关闭。

首次获取模块 SN 的流程：

1. 先按默认（或只指定 PIN）编译并烧录，例如 `make PIN=135790`（`SN` 留空）。
2. 打开控制台，输入 PIN；登录后的 SN 检查会打印实际 SN：
   `Module SN: 000102...`。
3. 复制该 64 位字符串，重新编译 `make PIN=135790 SN=000102...` 并重新烧录。

主机端 `make test` 使用 Makefile 中的 `TEST_PIN` / `TEST_SN`，不会使用固件的
`PIN` / `SN` 默认值。

产物：

- `build/zw101_fp.hex`：WCHISPTool / wchisp 下载
- `build/zw101_fp.bin`
- `build/zw101_fp.elf`、`build/zw101_fp.map`

烧录：

1. 使用 WCHISPTool 选择 CH585，加载 `build/zw101_fp.hex`。
2. CH585M 默认 BOOT 引脚为 PB22，下载时拉低，下载完成后复位。
3. 也可以使用 Linux 下的 `wchisp`：

   ```bash
   wchisp probe
   wchisp flash build/zw101_fp.hex
   ```

`Makefile` 中的 `-DDEBUG=0` 不能省略：WCH SDK 的 `_write()` 只有在定义了 `DEBUG`
时才会把 `printf` 输出到 UART0。

---

## 4. 串口控制台

打开 UART0（PA14/PA15），参数 **115200 8N1**，无流控。固件不主动回显输入字符。
普通命令输入时可以打开终端本地回显；输入 PIN 时建议关闭本地回显，否则 PIN 会显示在终端上。

上电后控制台处于锁定状态，**不会向 ZW101 发送任何命令**。输入编译期 PIN 后才会读取
模块 SN 并检查是否与信任 SN 一致：

```text
CH585 ZW101 Fingerprint Controller v1.0
Console UART0: PA14 TX / PA15 RX, 115200 8N1
ZW101  UART1: PA8 RX <- module TX, PA9 TX -> module RX, 57600 8N1
Optional: PA10 <- module TOUCH_OUT (pin 2, active high)
Power: 3.3V -> VCC (pin 3) and V_SENSOR (pin 1), GND (pin 6)
Console locked. Enter the compile-time PIN to continue.
PIN input is not echoed by the firmware; disable local echo in the terminal.
PIN> 
PIN OK
Verifying ZW101 module SN...
Module SN: 000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F
Trusted SN: 000102030405060708090A0B0C0D0E0F101112131415161718191A1B1C1D1E1F
Module SN trusted.
Type 'help' for commands, 'sn' to re-check module SN, 'lock' to lock.
> 
```

如果 PIN 错误，会显示 `PIN error` 并重新要求输入。PIN 通过后如果模块 SN 读取失败、
SN 不匹配或信任 SN 未配置，模块命令会被拒绝；修正接线或编译配置后，可用 `sn` 重新检查。
模块密码相关说明见 4.6 节，但与 SN 信任门禁的先后顺序需要特别注意。

### 4.1 上电 PIN 与模块 SN 信任

安全门禁由两部分组成：

1. **控制台 PIN**：上电后控制台先锁定，只接受 PIN 输入。PIN 来自编译期
   `CONSOLE_PIN`（`src/fp_config.h` 或 `make PIN=...`），默认值只用于引导。
   输入正确后才进入命令行；可以用 `lock` 命令重新锁定。
2. **模块 SN 信任**：进入命令行后，登录检查会发送 `PS_GetChipSN`（`0x34`）读取
   32 字节模块 SN，并与编译期 `ZW101_TRUSTED_SN_STR` 完全比较。
   之后每一条会操作 ZW101 的控制台命令，都会再次读取 SN 并比较，不一致就拒绝执行。

注意事项：

- **读取 SN 本身是唯一允许在“建立信任前”执行的模块命令**；除此之外的
  `status`、`scan`、`enroll`、`delete`、`empty`、`led`、`touch`、`password` 等
  都必须先通过 SN 检查。`sn` 命令用于重新读取并显示实际 SN/信任 SN，即使当前
  SN 不匹配也允许执行，便于配置信任 SN。
- 不访问模块的命令（`help`、`version`、`lock`）只需要 PIN，不需要 SN 匹配。
- 固件在 PIN 通过后打印一次完整 SN；如果 `SN` 未配置，仍会打印实际 SN，
  但会拒绝模块操作。首次配置信任 SN 时利用这一点读取实际 SN。
- PIN 和信任 SN 都编译在固件里，属于**操作级门禁**，不是加密认证；能读取固件的人
  可以看到它们。SN 匹配用于防止误接/更换模块，不能防止一个复制了相同 SN 的克隆模块。
- PIN 输入不会被固件回显，但终端本地回显可能显示；登录时请关闭本地回显。
- 当前固件没有 PIN 错误次数锁定或自动超时，失败后会等待 1 秒再允许重试；
  离开设备时可用 `lock` 手动锁定。
- 打开模块 USB 或直接连接模块 UART 会绕过 CH585 的 PIN/SN 门禁；物理接口同样需要保护。
- **与模块握手密码的冲突**：本工程要求用 `GetChipSN` 建立 SN 信任，而带有非默认
  握手指令密码的模块在上电后会拒绝 `GetChipSN`，因此无法通过 SN 检查。
  本项目目标模块 HLK-ZW101 不支持持久化设置口令，所以不受影响；
  详见 4.6 节。

### 4.2 命令列表

| 命令 | 说明 |
| --- | --- |
| `help` / `?` | 显示帮助 |
| `status` | 必要时先解锁，再读取参数、模板数量并显示 TOUCH 引脚电平 |
| `params` | 读取并显示模块基本参数 |
| `count` | 显示已登记模板数量 |
| `sn` | 读取模块 SN、显示信任 SN 并重新检查信任（SN 不匹配时也可执行） |
| `scan` / `identify` | 等待手指，执行 1:N 识别 |
| `enroll <id> [count]` | 录入指纹；`count` 省略时使用模块的 `EnrollTimes` |
| `delete <id> [count]` | 删除模板，默认删除 1 枚 |
| `empty yes` | 清空整个指纹库（必须带 `yes`） |
| `led <color\|off\|breath\|blink\|auto\|manual>` | 控制模块 LED |
| `touch` | 显示 PA10 上 TOUCH_OUT 电平 |
| `password <hex8>` | 验证并解锁模块密码；默认密码为 `00000000` |
| `setpassword <hex8> confirm` | 设置模块密码（若模组固件支持），必须带 `confirm` |
| `sensor` | 传感器自检 |
| `handshake` | 解锁后单独发送握手命令 |
| `cancel` | 取消自动操作 |
| `version` | 显示固件版本 |
| `lock` | 锁定控制台，重新要求输入 PIN |

命令不区分大小写。串口终端没有回显时，输入字符在按下回车前看不到，属于正常现象。
除 `help`、`version`、`lock`、`sn` 外，命令都会先验证模块 SN；PIN 未通过时所有命令都不可用。

`led` 颜色：`off`、`blue`、`green`、`red`、`cyan`、`magenta`、`yellow`、`white`。
`led breath blue` / `led blink red` 支持可选颜色参数；`led auto` 恢复模块自动反馈灯效，
`led manual` 切换为手动模式（手册说明手动模式会掉电保持，使用 `led auto` 可恢复自动）。

### 4.3 录入指纹

```text
> enroll 1
Enroll id=1, captures=5
Place finger (1/5)...
Captured 1/5
Lift finger...
Place finger (2/5)...
...
Combining features...
ENROLL OK id=1
templates=1
```

- 不指定 `count` 时使用模块 `ReadSysPara` 返回的 `EnrollTimes`；本项目默认取该值。
  也可以用 `enroll 1 3` 显式指定 3 次采集。
- `count` 允许范围是 2..12；建议先用模块默认值。
- 每次采集后串口会提示 `Lift finger...`。PA10 接了 TOUCH_OUT 时固件会等待手指真正抬起，
  否则只等待约 500ms，需要手动移开手指后再进行下一次采集。
- 采集失败（无手指、图像质量差等）会自动重试，直到单次等待超时（10 秒）。
- 录入完成后模板保存在 ZW101 模组内部 Flash，CH585 掉电不丢失。

### 4.4 识别指纹

```text
> scan
Place finger for identification (up to 10s)...
MATCH id=1 score=83
Lift finger...
```

- `scan` 使用 `GetImage → GenChar(Buffer 1) → Search(0..capacity)` 流程。
- 搜索范围使用模块参数中的指纹库容量 `capacity`。
- 没有匹配时输出 `NO MATCH`。
- 识别会阻塞命令行，直到采集成功或 10 秒超时。

### 4.5 删除与清空

```text
> delete 1
delete: OK
> delete 1 10
delete: OK
> empty yes
empty database: OK
```

`delete` 的第二个参数是连续删除的数量，省略时为 1。`empty` 必须写 `empty yes`，
防止误操作。

### 4.6 模块密码（PS_SetPwd / PS_VfyPwd）

ZW101 的密码是**握手口令**，默认值为 `0x00000000`：

- 默认密码未被修改时，模块不要求先验证口令，主控可以直接与模块通信。
- 一旦通过 `0x12` 设置过密码，模块上电后的**第一个命令必须是 `0x13` 验证口令**，
  验证通过前其他命令不被接受。
- 密码只控制命令访问，不是指纹数据加密，也不会加密 UART 通信内容。

本工程的处理方式：

1. 上电后控制台先要求 PIN，PIN 通过后先发送 `GetChipSN` 做 SN 信任检查。
   **在 SN 信任建立之前，不会发送模块密码验证或其他模块命令。**
2. 只有在 SN 匹配后，第一条会访问模块的命令才在内部自动发送
   `VerifyPwd(0x00000000)`（默认密码）并读取参数。若模块没有改过密码，验证通过。
   如果模块已经设过非默认密码，SN 检查会因为 `GetChipSN` 被拒绝而失败，
   `password` 命令也会被 SN 门禁拦截。这是“先验证 SN、再操作模块”的必然结果。
   本项目目标模块 HLK-ZW101 不支持持久化设置口令，因此不受影响；详见下文。
3. 解锁（SN 信任已建立、模块确实允许默认口令验证时）：

   ```text
   > password 12345678
   verify password: OK
   params: enroll=5 template_size=12288 capacity=50 score_level=2
           packet_code=2 baud=57600 address=FFFFFFFF
   templates=0
   ```

   - 密码参数是 8 位十六进制（4 字节，大端），例如默认是 `00000000`。
   - 验证成功后，`status`/`scan`/`enroll` 等命令才能执行。
   - 密码错误时返回 `password wrong (0x13)`，模块仍保持锁定；可以重新执行 `password`。
   - 固件会记住“本会话已解锁”，不会在每条命令前重复发送验证口令。

4. 修改密码（必须先验证当前密码，默认密码则直接可用）：

   ```text
   > password 12345678
   verify password: OK
   > setpassword 87654321 confirm
   set password: OK
   new password verified: OK
   WARN: some HLK-ZW101 firmware does not persist SetPwd.
   Power-cycle the module and run 'password <hex8>' to verify.
   WARN: a non-default module password can block GetChipSN after
         power-up; the SN-first trust check will then fail.
   ```

   - `setpassword` 必须带 `confirm`，防止误操作。
   - 固件设置成功后会立即用新密码再验证一次；新密码可以是任意 4 字节十六进制数。
   - 由于 SN-first 门禁，设置非默认模块密码后，下次上电的 `GetChipSN` 可能被拒绝，
     导致 SN 信任失败。除非模组允许在未验证密码时读取 SN，否则不要设置模块密码。
   - 设置密码后，若忘了密码，常规 `PS_RestSetting`（`0x3B`）是删除密钥对，
     不能当作“恢复握手密码”使用。请务必先记录新密码；忘记后可能需要联系模组供应商处理。
   - 当前固件不把模块密码保存在 CH585 中，也不会为了解锁密码而绕过 SN 信任。
     如果确实需要“上电密码验证后再读 SN”，那会违反当前的 SN-first 策略，
     需要单独设计安全折中方案。

> **已知限制：部分 HLK-ZW101 不支持持久化设置口令。**
> 通用 ZW101 手册的 `PS_SetPwd` 章节声称口令写入 Flash，但海凌科技术支持在问答中回复
> “zw101 不支持设置口令”（[技术支持问答页](http://ask.hlktech.com/u/2240)），实际使用中会出现：
>
> - `0x12` 命令返回 `00`，当前会话里用新密码验证也能通过；
> - 重新上电后口令恢复为默认的 `0x00000000`。
>
> 这不是 CH585 固件的解析或写入问题，而是模组固件能力限制。若你的模组现象与此相同，
> 请不要依赖 `setpassword` 做安全加固。需要可持久化的口令/访问控制时，应向供应商确认
> 固件版本，或改用明确支持该功能的模组。

密码为 `0x12345678` 时对应的协议帧：

```text
设置：EF 01 FF FF FF FF 01 00 07 12 12 34 56 78 01 2E
验证：EF 01 FF FF FF FF 01 00 07 13 12 34 56 78 01 2F
```

其中 `0007` 是包长度（命令 1 字节 + 密码 4 字节 + 2），末尾两字节是校验和。

> 注意：密码命令使用的是模组默认设备地址 `0xFFFFFFFF`。如果设备地址或波特率也被改过，
> 主控需要先改回默认值，或修改 `src/zw101.c` 中的地址/波特率配置；这与握手密码是两回事。

---

## 5. 协议与时序实现

### 5.1 ZW101 帧格式

所有多字节字段都是大端：

```text
EF 01 | addr(4) | type(1) | len(2) | payload(len-2) | checksum(2)
```

- `type`：`0x01` 命令、`0x07` 应答、`0x02` 数据、`0x08` 结束数据。
- `len = payload_len + 2`。
- `checksum = type + len_hi + len_lo + sum(payload)`。

例如读取图像命令为：

```text
EF 01 FF FF FF FF 01 00 03 01 00 05
```

实现位于 `src/zw101_proto.c`，主机测试会核对固定字节序列和解析结果。

### 5.2 UART1 接收

- UART1 使用 1 字节 FIFO 触发中断，ISR 把字节写入 512 字节软件环形缓冲。
- 主程序通过状态机寻找 `EF 01`，校验长度、地址、包类型和校验和。
- 超时使用 SysTick 产生的 1ms 计数；等待时执行 `__WFI()`，UART1 或 SysTick 中断会唤醒。
- 发送命令前清空软件环形缓冲和 UART1 硬件 FIFO，避免上一次残留数据干扰。

### 5.3 超时与恢复

| 场景 | 主机超时 |
| --- | --- |
| 密码验证 / 握手 / 取消 | 1s |
| 普通命令 | 2s |
| `GetImage`（可能等待手指） | 6s |
| `Store` / `Empty`（写/擦 Flash） | 5s |

- 等待手指的流程自带 10 秒总超时；超时后发送 `PS_Cancel`，避免模组停留在等待状态。
- 如果传输层超时或帧错误，固件会把连接状态标为断开，下一条命令会重新验证/握手。
- 模组返回的确认码（0x00..0x40）会映射为文字，例如 `no finger`、`timeout`、
  `finger not found`。主机超时使用 0xF0..0xFF 的本地错误码。

### 5.4 模块参数

`ReadSysPara` 返回的 16 字节基本参数按手册解析：

- 注册次数 `EnrollTimes`
- 模板大小
- 指纹库容量
- 分数等级
- 设备地址
- 数据包大小代码
- 波特率系数（实际波特率 = 系数 × 9600）

固件默认使用设备地址 `0xFFFFFFFF`、波特率 57600。如果模组的地址或波特率被修改过，
需要先恢复默认或修改 `src/zw101.c` 中的配置；握手密码被修改会导致 `GetChipSN` 被拒绝，
从而无法通过 SN 信任检查，详见 4.6 节。

---

## 6. 测试

```bash
make test
```

主机端测试包括：

- `test_zw101_proto`：帧构造、固定命令字节、校验和、SN 十六进制解析、应答解析、
  错误/截断帧、状态码文字。
- `test_fp_cli`：用桩函数模拟 ZW101，验证命令行解析、`status`、`scan`、`enroll`、
  `delete`、`empty`、`led`、`sn`、`count`、`password`、`setpassword`、`sensor`、`touch`
  等流程，以及：

  - 上电锁定、错误 PIN、正确 PIN；
  - 模块 SN 匹配、SN 不匹配时拒绝模块命令；
  - 设置密码后模拟模块重新上电：由于 SN-first，`GetChipSN` 被密码拒绝，
    固件应判定模块不可信并拒绝后续命令。

  这里的模拟模块假设支持 `PS_SetPwd`；它验证的是 CH585 固件逻辑，不代表具体 HLK 模组
  一定支持或持久化该口令。

固件交叉编译：

```bash
make clean && make PIN=你的PIN SN=你的模块SN
```

配置了 PIN 和 SN、启用完整模块命令时约：

```text
FLASH: 19544 B / 448 KB
RAM:   3612 B / 128 KB
```

`SN` 留空的引导构建会禁用并裁剪模块命令逻辑，体积更小（约 13.8 KB），
只用于首次读取模块 SN。

> 说明：本仓库已在开发环境中完成交叉编译和主机端单元测试，**尚未在真实
> CH585 EVT + ZW101 硬件上验证**。实际使用时请先确认 3.3V/GND/V_SENSOR、
> TX/RX 交叉、模组默认 57600 波特率，以及模块 USB 接口未同时连接。

---

## 7. 限制与注意事项

1. 控制台命令是阻塞式的：`scan` / `enroll` 在等待指纹时不能接收新的控制命令；
   超时后自动取消并返回提示。
2. 只实现了本手册常用的注册/识别/删除/清空/LED/参数/SN/密码验证和设置命令；没有实现
   图像上传、模板上传/下载、低功耗休眠/唤醒、修改波特率/设备地址等功能。
   `zw101.c` 中保留了 `zw101_load_model()`、`zw101_match()` 等底层接口供扩展。
3. `enroll` 使用模块返回的默认注册次数；不建议未知硬件上随意增减。
4. 识别是 1:N 搜索；没有单独做 1:1 `LoadChar + Match` 的控制台命令。
5. 模组 USB 和 UART 不能同时工作，USB 优先。
6. 连接 UART1 PA8/PA9 时注意串口下载复用；CH585F/CH584F 还要注意 PA9/PB9 内部短接。
7. TOUCH_OUT 是可选接线；不接时录入间隔只能靠串口提示和约 500ms 延时。
8. 使用真实指纹数据时请遵守隐私和数据保护要求，仅在授权设备上测试。
9. 由于 SN 信任检查先发送 `GetChipSN`，如果模块设置了非默认握手密码，`GetChipSN`
   会被拒绝，SN 检查将失败；本固件不会在 SN 信任前验证模块密码。目标 HLK-ZW101
   不支持持久化设置口令，所以不受影响。对支持口令的模组，请不要依赖本固件的
   `setpassword`；忘记密码后也没有简单的通用恢复手段。
10. 部分 HLK-ZW101 不支持 `PS_SetPwd` 持久化，表现为设置成功但重新上电恢复默认口令。
    若需要可靠的访问控制，请不要只依赖该口令；可考虑供应商支持口令的固件版本、
    更换支持安全功能的模组，或在 CH585 侧增加控制台认证/物理接口保护。
11. PIN 和信任 SN 是编译期常量，属于操作级门禁，不是加密认证；固件可被读取，
    SN 也可以被克隆。它能防止误接/随意更换模块，但不能替代安全芯片或物理防护。
12. CH585 的 PIN/SN 门禁只在 UART0 控制台和本固件内部生效。直接连接 ZW101 的
    UART 或 USB、或者重刷 CH585 固件，都可以绕过这些限制。
13. 当前 PIN 没有尝试次数锁定和自动超时；每次失败只延时 1 秒。离开设备时请用
    `lock` 手动锁定。默认 PIN `123456` 仅用于引导，量产前必须修改。

---

## 8. 参考资料

- 海凌科 HLK-ZW101 规格书（深圳市海凌科电子）
- ZW101 指纹模组产品用户手册 V1.5.1（协议帧格式、命令集、应答码）
- [SHIKE888/ZW_fingerprint](https://github.com/SHIKE888/ZW_fingerprint)（Arduino ZW101 协议实现参考）
- WCH CH585 EVT SDK 与示例（`ref/EXAM/SRC`、`ref/EXAM/UART1`）
- WCH CH585 NFC/外设参考例程（本工程未使用 NFC，但 UART/SysTick 和启动文件沿用 CH585 EVT 配置）
