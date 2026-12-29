# 实验三任务六 · 光照、可燃气体、PM2.5

2026-12-22 按课件实现 ADC2 采集线程，共用一次 ADC 初始化与校准。引脚按课件代码配置，待现场核对传感器接线与主板实际引脚复用情况。

| 传感器 | ADC 输入 | 日志 |
| --- | --- | --- |
| GL5528 光敏电阻 | PA5 / ADC2_IN5 | `light_raw`、`light_adc_pct` |
| MQ-2 可燃气体 | PA4 / ADC2_IN4 | `gas_raw`、`gas_adc_pct` |
| GP2Y1010AU0F 粉尘 | PA6 / ADC2_IN6，PC8 控制 LED | `dust_raw`、`pm25_course_est` |
| 扩展板诊断输入（12 月 29 日版） | PA7 / ADC2_IN7 | `pa7_raw` |

课件气体驱动中 PA4 初始化与通道 5 读取不一致，此处使用通道 4。ADC 结果范围为 0～4095，百分比按 `raw × 100 / 4095` 计算，代表 ADC 满量程比例。光敏电阻分压电路的输出与照度变化有关，还需实物标定才能换算 lux。气体传感器也需标定才能换算浓度。PM2.5 留存原始 ADC 计数，并按课件 `0.17 × raw − 0.1` 输出非负估算值（µg/m³），实际浓度换算待校准。

粉尘 LED 低电平开启，目标在 280 µs 时采样，320 µs 时关闭，采集间隔至少 200 ms。使用 Cortex-M4 DWT 周期计数器，保留 LiteOS 的 SysTick；ADC 校准、转换均有超时退出，粉尘采样超时时仍关闭 LED。串口示例线程栈为 4096 字节。

## 构建与验证

2026-12-22 使用老师的 AT32 BSP、OpenHarmony 4.1 CMSIS/初始化头文件、Arm GNU 13.3.Rel1，在 `-Wall -Wextra -Wconversion -Wstrict-prototypes -Werror` 下完成 `adc_sensors.c`、`main.c` 的 Cortex-M4 交叉编译，生成 ARM EABI5 可重定位对象。

完整构建时，将本目录复制到 `vendor/hihope/HIHOPE-HH-SLHSP104/demo/adc_sensors/`，产品 `demo/BUILD.gn` 的示例项改为 `"adc_sensors:adc_sensors"`，产品根 `BUILD.gn` 的 `explicit_libs` 中示例库改为 `"adc_sensors"`。保留 `demo:demo_group`，沿用 [PC1 构建环境](../PC1编译记录.md#完整固件构建)。

```sh
python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104
```

复用 [恢复后的完整构建环境](../i2c_sensors/README.md#完整构建环境)，GN 生成 350 个目标，Arm GNU 10.3.1 完成 840 项构建动作，报告 `HIHOPE-HH-SLHSP104 build success`。链接映射确认 `adc_sensors_init`、`adc_sensors_read` 及 `sensor_entry` 的应用初始化注册，BIN 初始栈指针 `0x20018000`、复位向量 `0x080115c1`。完整产物和构建日志保存在 [adc-sensors-20261222](../artifacts/adc-sensors-20261222/)。

- BIN 大小 159216 字节，SHA-256 `340ef759244874385f12f3560faf5a2f5d58773c44711860a1b2d3be15ae0f0d`。
- Windows [传感器烧录交付包](../artifacts/AT32-Sensors-20261222.zip) 内命名为 `AT32-ADC-Sensors-20261222.bin`，含烧录说明和校验文件。12 月 22 日烧录结果见下文。

## 实车验收

核对课件传感器接线和主板引脚复用后，使用 USART2（PD5 TX、PD6 RX，115200 8N1）读取日志。改变光照条件观察 ADC 读数，按模块说明完成气体传感器预热并观察正常环境读数。用示波器或逻辑分析仪核对粉尘 LED 脉冲；记录实际采集值并核对传感器输出电压范围。课件中的主板原理图将 PA4～PA6 标为 SPI 相关网络、PC8 标为 PWM6，实际传感器连接还须现场确认。

### 2026-12-22 烧录与联调记录

- **烧录与启动**：核对 `AT32-ADC-Sensors-20261222.bin` SHA-256 为 `340ef759244874385f12f3560faf5a2f5d58773c44711860a1b2d3be15ae0f0d`。烧录并切回正常启动模式后，保持 USB 转 TTL 接 `COM5`（USART2，115200 8N1）抓取重启开机全过程（15 秒，共 4446 字节，零报错）：

```text
entering kernel init...
hilog will init.
hievent will init.
hievent init success.
Entering scheduler
hiview init success.
ADC2 light=PA5 gas=PA4 dust=PA6 LED=PC8
```

- **两轮实测数据汇总**：

| 轮次 | 光照 `light_raw`（`PA5`） | 气体 `gas_raw`（`PA4`） | 粉尘 `dust_raw`（`PA6`） | 说明 |
| --- | --- | --- | --- | --- |
| 初测（15 s，42 组） | 首帧 `1005`（24%）→ 稳定 `1950～2041`（47%～49%） | `105～122`（2%） | 首帧 `41`（`6.87 ug/m3`）→ `642～845`（估算 `109.04～143.55 ug/m3`） | 稳定输出，无超时或重启 |
| 遮光/照光对照（12 s，58/57 组） | **`2073～2183`**（50%～53%，仅 8.2～9.1 s 轻降至 `2073`） | `107～119` | `642～852` | 用户确认已实际遮挡和照射，但读数几乎平坦 |

- **结论与阻塞项**：固件启动、ADC2 初始化及连续采样正常。但遮光/强光照射未引起 `light_raw` 预期的大幅跳变（开机时从 `1005` 缓慢爬升至半压附近 `~2140` 并维持平坦），结合原理图将 `PA4～PA6` 标为 SPI 网络及 I²C 组 `error=1/2` 异常，暂不能宣称物理传感器验收通过。待现场核对传感器子板实际供电、排线连接与引脚映射，并用示波器确认 `PC8` 粉尘 LED 脉冲及物理量校准后复测。

### 2026-12-26 诊断版

初始化失败时打印 DWT 或 ADC 校准的具体阶段，转换超时时打印 `light_timeout pin=PA5`、`gas_timeout pin=PA4` 或 `dust_timeout pin=PA6 led=PC8`。失败后线程等待约 1 秒再初始化 ADC2 并重试。读数持续输出但遮光、照光时仍缺少响应的情况，需要现场核对子板供电和实际信号引脚。

#### 2026-12-28 诊断版实车抓取记录

烧录 `AT32-ADC-Diagnostics-20261226.bin`（`USART2 / COM5`，115200 8N1），首次热接 15 s 为 `0` 字节（`20261228_102451_adc_diag.log`）；复位重抓 15 s（`20261228_102602_adc_diag.log`，`rx_bytes=7180`、`rx_lines=142`，共 70 组完整采样，**零超时/初始化报错**）：

| 通道 | 范围（`min～max`） | 均值 | 备注 |
| --- | --- | ---: | --- |
| `light_raw`（`PA5`） | `1780～1872`（43%～45%） | `1814.5` | 与上一周期 `dust_raw` 呈显著正相关 **`r = +0.714`**（同周期仅 `+0.182`） |
| `gas_raw`（`PA4`） | `108～118`（2%） | `113.8` | 稳定在低值 |
| `dust_raw`（`PA6`） | `589～882`（估算 `100.03～149.84 µg/m³`） | `679.8` | 波动明显 |

- **事实与推测**：ADC2 初始化和连续采样无软件超时；但 `light_raw`（`PA5`）滞后跟随上一周期 `dust_raw`（`PA6`）的变化（如 `dust_raw=882 → 下一帧 light_raw=1851`、`852 → 1863`、`753 → 1872`），高度疑似 `PA5` 引脚未实际接入有效低阻分压信号（处于高阻/悬空状态），ADC 采样保持电容残余电荷被上一通道串扰。建议核对主板实际 ADC 引脚与传感器模块走线（原理图曾将 `PA4～PA6` 标为 SPI 网络）。
- **2 号车两轮手电筒对照复测（同日后续，均零超时报错）**：

| 轮次与日志 | 时长 / 样本 | `light_raw`（`PA5`） | `gas_raw`（`PA4`） | `dust_raw`（`PA6`） |
| --- | --- | --- | --- | --- |
| 第 1 轮 `20261228_115022_car2_adc_flashlight.log` | 15 s | 恒定 **`4095`**（100%） | `103～123`（2%～3%） | `987～1304`（`167.69～221.58 µg/m³`） |
| 第 2 轮 `20261228_115654_car2_adc_flashlight_2.log` | 20 s / 94 组 | 恒定 **`4095`**（100%，均值 `4095.0`） | `107～123`（均值 `116.9`） | `1048～1312`（均值 `1161.6`，`178.06～222.94 µg/m³`） |

  - 已核对固件 `adc_sensors.c` 与课程文档 `08.AT32芯片外设驱动_车身传感器之光照度数据采集.docx`（第 10～11 页）配置一致（`ADC2`、`PA5 / ADC_CHANNEL_5`）。2 号车 `light_raw` 恒定满量程 `4095`（无手电筒照射下跌响应），`dust_raw` 高于 1 号车；两辆车均未在 `PA5` 测到有效光照变化，待进一步对照实际硬件走线（原理图第 7 页标有 `LDR_ADC1`/`LDR_ADC2` 且主板 `PA4～PA6` 标为 SPI）。

### 2026-12-29 四通道诊断版

每次切换 ADC 通道均丢弃第一次转换，再读取正式值。粉尘通道先在 LED 关闭时做首采，正式转换仍在 LED 脉冲的 280 µs 开始，320 µs 熄灭 LED。USART2（115200 8N1）启动标识含 `aux=PA7 dummy=1`，每组采样额外输出 `pa7_raw`，PA7 超时报告 `pa7_timeout pin=PA7`。

OpenHarmony 4.1 mini 完整构建通过。BIN 为 158232 字节，已核对与 ELF 转出的镜像一致。烧录前按校验文件核对 SHA-256，目标为 HIHOPE-HH-SLHSP104 / AT32F403A，烧录起始地址为 `0x08000000`，开启下载后校验。[AT32-ADC-Diagnostics-20261229.bin](../AT32-ADC-Diagnostics-20261229/AT32-ADC-Diagnostics-20261229.bin) · [SHA256SUMS](../AT32-ADC-Diagnostics-20261229/SHA256SUMS)

待在 2 号车烧录并验证启动标识。遮住黑色磁吸光敏块侧面的 X 开口，再用手电筒对准开口直射，在同一段日志里对比 `light_raw` 和 `pa7_raw`。若两路都无可辨别的响应，现场核对模块槽位与实际走线，再测模块输出和对应 ADC 引脚的电压。
