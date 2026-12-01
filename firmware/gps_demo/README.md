# 实验三任务七：GPS/北斗 RMC 离线解析

2026-12-01：完成可移植 C 解析模块的本机测试和 Cortex-M4 交叉编译。样例均为测试数据，不是小车采集的位置；未接车、未烧录，不影响正在烧录的 HelloWorld + PC1 交付包。

## 已验证结果

- 支持课件使用的 `GPRMC`、`GNRMC`，也接受北斗的 `GBRMC`、`BDRMC`。检查 `*HH` 校验、定位状态、UTC 和经纬度字段；状态 `V` 或定位模式 `N` 不产出坐标，非 RMC 报文忽略。
- 样例 `4807.038,N`、`01131.000,E` 在 UTC `12:35:19` 解析为纬度 `48.117300°`、经度 `11.516667°`；南纬、西经样例均转成负数。
- 5 组 C 测试通过，覆盖逐字节接收、不同报文标识、无定位、坏校验、越界坐标、噪声与超长报文后的重新同步；本次同时开启 AddressSanitizer 和 UndefinedBehaviorSanitizer。
- Arm GNU 13.3.Rel1 交叉编译成功，对象为 ARM EABI5 可重定位 ELF，`size` 报告 `text=962` 字节。这不是可烧录固件。

## 复现命令

在仓库根目录运行：

```sh
build_dir=$(mktemp -d /tmp/embed-gnss-test.XXXXXXXX)
cc -std=c99 -Wall -Wextra -Wconversion -Wstrict-prototypes -Werror -g \
  -fsanitize=address,undefined firmware/gps_demo/gnss_rmc.c \
  firmware/gps_demo/test_gnss_rmc.c -o "$build_dir/test_gnss_rmc"
"$build_dir/test_gnss_rmc"
arm-none-eabi-gcc -std=c99 -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 \
  -mfloat-abi=hard -Os -Wall -Wextra -Wconversion -Wstrict-prototypes -Werror \
  -c firmware/gps_demo/gnss_rmc.c -o "$build_dir/gnss_rmc.o"
```

## 后续接入

给每路串口一个零初始化的 `GnssRmcReader`，在接收任务中将字节依序交给 `gnss_rmc_feed`。只有返回 `GNSS_RMC_FIX` 才能输出本帧坐标；其他返回值不会改写结果，不能把旧坐标当成本帧定位。这个接口不读串口，也不依赖 RTOS。

实验指导第 1.2.2、1.2.4 节示例用 UART7（PE7 接收、PE8 发送，示例参数 115200）。下一步先接入 UART7 在本机编译，现场再核对接线与实际模块波特率、采集原始报文，并以有效定位和串口结果验收。离线样例不代替现场定位。
