# 实验三任务八：AT32 调度示例

固件启动后运行一次示例。主线程先用 `osDelay` 和 `osDelayUntil` 分别等待约 100 ms，并记录实际 tick 数。随后创建工作线程，持有互斥锁并通过信号量唤醒工作线程。工作线程把两次取锁结果依次放进消息队列。第一次立即尝试取锁应得到 `osErrorResource`，主线程释放锁后第二次应成功，两个线程在互斥锁保护下各将共享计数加一。主线程等待工作线程退出并回收同步对象。

## 构建

在 OpenHarmony 4.1 mini 源码树放入老师的 AT32 模板，沿用 [PC1 构建环境](../PC1编译记录.md#完整固件构建)。把本目录复制到 `vendor/hihope/HIHOPE-HH-SLHSP104/demo/rtos_demo/`。在产品的 `demo/BUILD.gn` 中把 `demo_group` 的示例项改为 `"rtos_demo:rtos_demo"`，在产品根 `BUILD.gn` 中把 `explicit_libs` 的示例库改为 `"rtos_demo"`，保留 `demo:demo_group` 依赖。这一固件单独运行任务八示例。

```sh
python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104
```

2026-12-08 使用 Arm GNU 10.3.1 通过 Cortex-M4 严格交叉编译和完整产品构建。链接映射确认 `rtos_entry` 注册为启动入口。ELF、BIN、链接映射及构建日志保存在 [rtos-demo-20261208](../artifacts/rtos-demo-20261208/)。BIN 为 158236 字节，SHA-256 为 `943f57ba5fcbb922f36aa673d458c4ccbcb285c0d91a1bb20489b87c2f234f25`。

## 串口验收

在 AT32 的 USART2 调试串口使用 115200、8N1，复位后抓取启动日志。检查 `RTOS delay` 的两次实测 tick 均达到请求值，并核对线程创建、信号量唤醒及 `RTOS queue busy=-3 acquired=0 counter=2`。最后应输出 `RTOS PASS`。已完成板上串口验收。

### 2026-12-15 实板验收结果

- **固件校验与烧录**：确认 `HIHOPE-HH-SLHSP104.bin`（158236 字节）SHA-256 为 `943f57ba5fcbb922f36aa673d458c4ccbcb285c0d91a1bb20489b87c2f234f25`，与构建记录一致；在 Windows 使用 `Artery ISP Multi-Port Programmer_ V2.0.27`（`COM5`，识别为 `AT32F403AVGT7_1024K`，起始地址 `0x08000000`）完成烧录。
- **运行与接线**：`BOOT1` 拨回 `GND`，拔掉底盘控制 USB 线后断电重启；USB 转 TTL 接主板 USART2（`RXD ↔ TX`、`TXD ↔ RX`、`GND ↔ GND`，不接 `VCC`），在 Windows `COM5`（115200 8N1）捕捉到 283 字节完整启动日志：

```text
entering kernel init...
hilog will init.

hievent will init.

hievent init success.
Entering scheduler
hiview init success.
RTOS delay relative=100 absolute=100 requested=100 ticks
RTOS thread created
RTOS semaphore woke worker
RTOS queue busy=-3 acquired=0 counter=2
RTOS PASS
```

- **结论**：相对延时与绝对延时均为 `100` ticks，线程创建、信号量唤醒、互斥锁争用（`busy=-3` 为 `osErrorResource`）、释放后重获（`acquired=0` 为 `osOK`）及共享计数（`counter=2`）全部符合预期，最终输出 `RTOS PASS`，零报错且无栈溢出告警。
