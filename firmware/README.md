# AT32 实验固件

- 实验二任务二、三 [HelloWorld + PC1](PC1编译记录.md)，已烧录及实物验收。
- 实验二任务四 [底层 C 电机及编码器](motor_demo/README.md)，交叉编译、离线测试及完整固件构建通过，待烧录与实物验收。见 [烧录说明](motor_demo/烧录说明.txt)和[本地交付包](artifacts/AT32-Motor-Demo-20261222.zip)。
- 实验三任务五、六 [I²C 温湿度、气压](i2c_sensors/README.md)与[ADC 光照、可燃气体、PM2.5](adc_sensors/README.md)，完整固件已构建，待烧录及实物验收。见 [Windows 交付说明](传感器烧录说明.txt)和[本地交付包](artifacts/AT32-Sensors-20261222.zip)。
- 实验三任务七 [GPS/北斗](gps_demo/README.md)，已烧录与启动验证，待实车定位。
- 实验三任务八 [RTOS 调度](rtos_demo/README.md)，已烧录及串口验收。

`artifacts/` 目录保存在各协作者本地，Git 中包含源码和构建记录。需要已构建的 BIN、ZIP 或完整日志时，可向持有产物的协作者获取。

## AT32 板载 PC1 点灯

根据老师《实验2：氛围灯单灯控制》整理的源码。用补发的 `Template/vendor`、`Template/device` 和 OpenHarmony 4.1 mini 已构建 HelloWorld + PC1 合并固件。2026-12-08 已烧录并通过下载校验，12 月 15 日通过 USART2 启动日志和板载 PC1 闪灯验收。见 [PC1 编译记录](PC1编译记录.md)、[Windows 交付包](artifacts/AT32-HelloWorld-PC1-20261201.zip)和[烧录记录](../交接.md#当前停在哪)。

`led_demo/` 包含启动时的一次 `HelloWorld` 输出、GPIO 初始化、开灯/关灯、线程创建及 GN 构建片段。PC1 高电平点亮，低电平熄灭；线程约每 0.5 秒切换一次状态，并打印 `led on` / `led off`。延时按内核 tick 频率换算，不假定 `osDelay(500)` 一定是 500 毫秒。

相对指导书，补齐了 `bsp_led_on()` / `bsp_led_off()` 实现，统一 `led_demo` 目录，使用符合 CMSIS-RTOS2 的 `void (*)(void *)` 线程入口，并完整初始化线程属性和 GPIO 参数。

取得配套工程后：

1. 将 `led_demo/` 放入 `vendor/hihope/HIHOPE-HH-SLHSP104/demo/`。
2. 在已有 `demo/BUILD.gn` 的 `lite_component("demo_group")` 中加入 `"led_demo:led_demo"`。若已有其他 features，保留所需配置，并检查是否与本示例重复控制 PC1。
3. 按课程工程的链接规则，在产品固件目标中加入 `deps += [ "demo:demo_group" ]` 和 `explicit_libs += [ "led_demo" ]`，已有项不重复添加。
4. 确认 BSP 头文件、芯片宏、链接脚本和工具链配置。这里的 GN 片段依赖课程工程提供这些配置，本目录不能独立生成 AT32 固件。
5. 按指导书的产品目标构建，保留真实构建日志：

```sh
./build.sh --product-name HIHOPE-HH-SLHSP104 --ccache --no-prebuilt-sdk
```

重新烧录时，可按 2026-12-15 的验收流程核对 USART2 启动日志及板载 PC1 LED 闪烁。
