# PC1 点灯编译记录

目标为 AT32F403A / Cortex-M4，PC1 高电平点亮。12 月 1 日构建，12 月 8 日烧录，12 月 15 日完成串口和板载 LED 验收。

## 已验证的结果

- 老师补发的 `Template/device` 含 AT32F403A 板级配置、GPIO 驱动和链接脚本；`Template/vendor/hihope/HIHOPE-HH-SLHSP104` 已把 `led_demo` 注册到产品目标。不再缺这两份模板。
- Mac 上使用 Arm GNU Toolchain **13.3.Rel1**（官方 SHA-256 校验通过），搭配老师模板里的 AT32 BSP 和 OpenHarmony **4.1 Release** 的 CMSIS Core、CMSIS-RTOS2、LiteOS-M 和初始化头文件。仓库整理版的 `bsp_led.c` 和 `main.c` 均通过 `-Wall -Wextra -Wstrict-prototypes -Werror` 交叉编译。
- 两个对象经 `arm-none-eabi-ld -r` 合并为 `pc1-led.o`。`file` 验证为 `ELF 32-bit LSB relocatable, ARM, EABI5`；`size` 报告 `text=447, data=0, bss=0`。对象在 `/tmp/embed-led-objects.pIjXK2V2/`，临时目录清理后可按下方参数重建。
- 老师原版在同样的严格检查下未通过：无参数函数没有使用 `(void)` 原型、线程 ID 指针用 `%d` 打印、线程入口不是 CMSIS 要求的 `void (*)(void *)`。仓库整理版已避开这些问题；未改动老师原始材料。
- `arm-none-eabi-nm -u` 仍能看到 `osThreadNew`、`osDelay`、`gpio_init` 等外部符号。**`.o` 不是链接完成的固件，也不能烧录。**

## 复现要点

用 OpenHarmony `OpenHarmony-v4.1-Release` 标签的 `third_party_cmsis`、`kernel_liteos_m`、`commonlibrary_utils_lite`，按其在完整源码树中的位置提供头文件：CMSIS Core 的 `CMSIS/Core/Include`，LiteOS-M 的 `kal/cmsis`（其 `cmsis_os2.h` 转发到 CMSIS 的 `CMSIS/RTOS2/Include`），以及 `utils_lite/include`。

对 `firmware/led_demo/bsp_led.c`、`firmware/led_demo/main.c` 分别使用 `arm-none-eabi-gcc -c`，通过 `-I` 加入上述目录及模板 `Template/device/soc/artery/at32f4xx` 下的 `liteos_m/include`、`libraries/cmsis/cm4/inc`、`libraries/drivers/inc`。本次核心参数：

```text
-mcpu=cortex-m4 -march=armv7e-m -mthumb -mfloat-abi=hard -mfpu=fpv4-sp-d16
-O0 -g -ffunction-sections -std=c99
-DAT_START_F403A_V1 -DAT32F403AVGT7 -DUSE_STDPERIPH_DRIVER
-Wall -Wextra -Wstrict-prototypes -Werror
```

## 完整固件构建

- 在 Mac 临时目录 `/tmp/embed-ohos41.z7KUw3Zy` 检出了 4.1 mini 清单的 132 个普通 Git 项目，检出后约 4.7 GB。Git LFS 过滤临时关闭，未拉全量 LFS；本目标成功构建不代表所有其他产品或测试资源齐备。源码未写入小车。
- 将老师的 `Template/device`、`Template/vendor` 与仓库整理版 `led_demo` 复制进临时源码树。老师原件未改。模板标注 3.2，但本 PC1 目标已验证能在 4.1 上构建；不推断其他目标也兼容。
- 构建容器为 `embed-ohos41-build-env`，Ubuntu 22.04 `linux/amd64`，源码挂载在 `/ohos`。主机构建工具使用 GN、Ninja、Clang/LLD 14；目标编译使用 `arm-none-eabi-gcc` 10.3.1、Newlib 和 ARM C++ 头文件，另有 `kconfiglib==14.1.0`。
- GN 生成 348 个目标。第一次整包编译发现 `test/xts/device_attest_lite/services/core/mini/adapter/attest_adapter_network_config.c` 的非 Hi3861 存根 `AttestWriteNetworkConfig(const char* data, uint32_t len)` 引用了不存在的 `bufferLen`。仅在临时源码树把该函数内的 `(void)bufferLen;` 改为 `(void)len;`，不改函数行为。随后在容器的 `/ohos` 内执行 `python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104`，日志确认 `HIHOPE-HH-SLHSP104 build success`。

## 产物与校验

本机留档于 `firmware/artifacts/pc1-20261201/`，不纳入 Git。原始产物在源码树的 `out/slhsp104/HIHOPE-HH-SLHSP104/bin/`。

- `HIHOPE-HH-SLHSP104`：ARM ELF32 可执行文件，ARMv7E-M / Thumb-2，入口 `0x080110bd`。SHA-256：`0c13cbf3e0d325b24431a82759fbfc03fadd32e6be934e784fd7b51bfcb85a7f`。
- `HIHOPE-HH-SLHSP104.bin`：155768 字节；文件开头的初始栈指针 `0x20018000`、复位向量 `0x080110bd` 与链接配置及 ELF 入口一致。SHA-256：`1ed24e1711126708b67adfee8f11759eb693b5151ba261c5cd09a548a1f053c8`。
- `HIHOPE-HH-SLHSP104.map`：向量表位于 `0x08000000`，`Reset_Handler` 位于 `0x080110bc`；确认 `bsp_led_init`、`bsp_led_on`、`bsp_led_off`、`LedTask` 和 `MainEntry` 均已链接。
- `pc1-build-attempt.log`：成功的增量构建日志。单点灯版本只做了离线验证，合并版实测见下文。

## HelloWorld + PC1 合并版交付

2026-12-01 在已有点灯初始化入口加入一次 `HelloWorld` 输出，复用点灯工程和原构建环境。没有加入电机或实验三的驱动示例。

- 本机执行 `python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104` 成功；原始日志、ELF、链接映射和 BIN 保存于 `firmware/artifacts/hello-pc1-20261201/`。早期 `pc1-20261201/` 是单点灯记录，不用于本次交付。
- 155792 字节的合并 BIN 含 `HelloWorld`、`led on` 和 `led off`；链接映射确认 `MainEntry`、`LedTask` 和三个 `bsp_led_*` 函数保留。ARMv7E-M / Thumb-2 ELF 入口 `0x080110c5` 与 BIN 复位向量一致，向量表位于 `0x08000000`。
- BIN 的 SHA-256：`0a1820f603a5367118355cdb0c0ce60039f297e321cc5513e3b23e01c7b3b954`。
- [AT32-HelloWorld-PC1-20261201.zip](artifacts/AT32-HelloWorld-PC1-20261201.zip) 包含一个 BIN、`README.txt`（[说明原稿](烧录交付说明.txt)）和 `SHA256SUMS.txt`。

## 合并版烧录与实物验收

- 2026-12-08 使用 Windows `Artery ISP Programmer_V2.0.27` 从 `COM5` 烧录合并版，`Verify after download` 成功，原底盘控制程序被覆盖。将 `BOOT1` 拨回 `GND` 后，拔掉会倒灌供电的 USB 线，待灯熄灭再上电。
- 12 月 15 日，原烧录用 USB 线监听 3 秒为 `BYTES=0`。USB 转 TTL 接 USART2（PD5 TX、PD6 RX、共地、不接 VCC），`COM5` 以 115200 8N1 监听 25 秒收到 3332 字节，包含系统启动、`HelloWorld` 和每 0.5 秒交替的 `led on` / `led off`。现场确认板载 PC1 LED 闪烁。
- 日志出现 `[ERR][LED_Task]CURRENT task ID: LED_Task:5 stack overflow!`，线程栈为 1024 B，调用 `printf` 后触发告警，现场运行未中断。
