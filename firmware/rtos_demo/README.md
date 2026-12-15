# 实验三任务八：AT32 调度示例

固件启动后运行一次示例。主线程先用 `osDelay` 和 `osDelayUntil` 分别等待约 100 ms，并记录实际 tick 数。随后创建工作线程，持有互斥锁并通过信号量唤醒工作线程。工作线程把两次取锁结果依次放进消息队列。第一次立即尝试取锁应得到 `osErrorResource`，主线程释放锁后第二次应成功，两个线程在互斥锁保护下各将共享计数加一。主线程等待工作线程退出并回收同步对象。

## 构建

在 OpenHarmony 4.1 mini 源码树放入老师的 AT32 模板，沿用 [PC1 构建环境](../PC1编译记录.md#完整固件构建)。把本目录复制到 `vendor/hihope/HIHOPE-HH-SLHSP104/demo/rtos_demo/`。在产品的 `demo/BUILD.gn` 中把 `demo_group` 的示例项改为 `"rtos_demo:rtos_demo"`，在产品根 `BUILD.gn` 中把 `explicit_libs` 的示例库改为 `"rtos_demo"`，保留 `demo:demo_group` 依赖。这一固件单独运行任务八示例。

```sh
python3 build/hb/main.py build --product-name HIHOPE-HH-SLHSP104
```

2026-12-08 使用 Arm GNU 10.3.1 通过 Cortex-M4 严格交叉编译和完整产品构建。链接映射确认 `rtos_entry` 注册为启动入口。ELF、BIN、链接映射及构建日志保存在 [rtos-demo-20261208](../artifacts/rtos-demo-20261208/)。BIN 为 158236 字节，SHA-256 为 `943f57ba5fcbb922f36aa673d458c4ccbcb285c0d91a1bb20489b87c2f234f25`。

## 串口验收

在 AT32 的 USART2 调试串口使用 115200、8N1，复位后抓取启动日志。检查 `RTOS delay` 的两次实测 tick 均达到请求值，并核对线程创建、信号量唤醒及 `RTOS queue busy=-3 acquired=0 counter=2`。最后应输出 `RTOS PASS`。当前已验证构建与链接，板上运行待验收。
