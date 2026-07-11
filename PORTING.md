# PORTING.md — can_protocol 移植指南

can_protocol 是纯协议层，不含任何 MCU/CAN 控制器驱动代码。移植到新平台只需在**你自己的平台文件**里实现 4~6 个回调函数，填入 `canp_config_t` 即可。完整范例见 `example/example_port.c`。

---

## 一、需要实现的回调

| 回调               | 必填 | 签名                                            | 作用                      |
| ------------------ | ---- | ----------------------------------------------- | ------------------------- |
| `hw_send`          | ✅   | `int(uint32_t id, uint8_t ide, const uint8_t*, uint8_t, void*)` | 把一帧 29-bit 扩展帧交给底层 CAN 驱动发送 |
| `hw_now_ms`        | ✅   | `uint32_t(void*)`                               | 返回单调递增的毫秒时间基准（SysTick） |
| `hw_lock`          | 可空 | `void(void*)`                                   | 进入临界区（关中断/互斥量）          |
| `hw_unlock`        | 可空 | `void(void*)`                                   | 退出临界区                          |
| `alloc` / `free_fn`| 可空 | `void*(*)(uint32_t)` / `void(*)(void*)`         | 多帧重组缓冲分配，为 NULL 则用句柄内静态缓冲 |

> `hw_lock`/`hw_unlock` 强烈建议提供（即使单线程裸机也建议关中断），否则 `canp_rx_feed` 在 ISR 中与任务上下文并发访问会话表会出竞态。

---

## 二、典型 ARM Cortex-M 移植示例

```c
#include "can_protocol.h"

/* 你目标 MCU 的 HAL/LL 接口(示例为伪代码) */
extern HAL_StatusTypeDef CAN_SendExtFrame(CAN_HandleTypeDef *h, uint32_t id,
                                          const uint8_t *data, uint8_t dlc);
extern CAN_HandleTypeDef hcan1;

static int port_send(uint32_t id, uint8_t ide, const uint8_t *data,
                     uint8_t dlc, void *user) {
    (void)ide; (void)user;
    /* 注意:本协议始终使用扩展帧(ide=1),驱动需配置为扩展帧模式 */
    return (CAN_SendExtFrame(&hcan1, id, data, dlc) == 0) ? 0 : -1;
}

static uint32_t port_now(void *user) {
    (void)user;
    return HAL_GetTick();        /* SysTick 毫秒 */
}

static void port_lock(void *user)   { (void)user; __disable_irq(); }
static void port_unlock(void *user) { (void)user; __enable_irq();   }

void can_app_init(void) {
    static canp_t g_can;
    canp_config_t cfg = {
        .hw_send   = port_send,
        .hw_now_ms = port_now,
        .hw_lock   = port_lock,
        .hw_unlock = port_unlock,
        .node_id   = 10,
    };
    canp_init(&g_can, &cfg);
}
```

---

## 三、CAN 控制器配置要点

1. **必须使用扩展帧模式**（29-bit ID）。本协议恒为扩展帧。
2. **波特率**：按总线约定（常见 500 kbps / 1 Mbps）。
3. **接收过滤器**：建议让控制器接收所有扩展帧，由协议层在软件过滤；或按需硬件过滤特定 ID 段。
4. **FIFO**：建议至少 3 级 FIFO，避免多帧突发丢帧。

---

## 四、ISR 与任务上下文分工

本协议刻意区分两条执行路径：

| 路径         | 调用                                                | 工作内容                                   |
| ------------ | --------------------------------------------------- | ------------------------------------------ |
| **ISR 上下文** | `canp_rx_feed()`（在 CAN RX 中断中调用）            | 仅做帧入表 + 单/多帧重组；会触发**订阅回调**与**响应回调** |
| **任务上下文** | `canp_poll()`（主循环周期调用）                     | 服务请求超时检测、僵尸多帧会话清理；也会触发**超时回调** |

⚠️ **回调短小原则**：`canp_rx_feed` 可能在 ISR 中触发你的订阅/响应回调，因此回调内**禁止**做耗时操作（如阻塞发送、长循环、printf）。若需重处理，请在回调中把数据丢到队列，由任务上下文消费。

> 若你的订阅回调本身就需要发送（如服务请求到达后立刻回响应），发送是允许的——但确保底层 CAN 发送非阻塞或可在 ISR 中调用。

---

## 五、时间基准（hw_now_ms）注意事项

- 必须是**单调递增**的毫秒计数。协议层用差值 `(now - prev)` 判超时，故 32 位回绕是安全的（无符号减法）。
- 精度要求不高，±几 ms 即可。SysTick 1ms 中断计数最常用。
- 如果平台只有更高精度（如 us），请自行除以 1000。

---

## 六、移植自检清单

- [ ] `canp_init` 后句柄 `initialized == 1`。
- [ ] `canp_send_broadcast` 发单帧时，硬件上能抓到一个 29-bit 扩展帧，最后一字节为 tail byte。
- [ ] 发多帧时，首帧 DLC=8 且前两字节为 CRC，最后一字节 tail 的 SOT=1。
- [ ] 在 RX ISR 调 `canp_rx_feed`，订阅回调能被触发，payload 与发送一致。
- [ ] 主循环周期调 `canp_poll`，故意不回服务响应能在超时后收到 `CANP_STATUS_TIMEOUT`。
- [ ] 关中断（`hw_lock`）在多帧接收期间能防止会话表竞态。

---

## 七、常见问题

**Q: 可以不提供 `hw_lock`/`hw_unlock` 吗？**
A: 技术上可以（传 NULL），但**仅在从不 ISR 中调用 `canp_rx_feed`、且整个协议运行在单一上下文**时安全。但凡 RX 在中断中、poll 在主循环中，就必须提供，否则会话表会损坏。

**Q: 内存不够，能否减小表项？**
A: 可以，编译时覆盖宏即可，例如 `-DCANP_RX_SESSION_SLOTS=4 -DCANP_MAX_PAYLOAD=128`。各宏含义见 README。

**Q: 支持 CAN FD 吗？**
A: 当前按经典 CAN（DLC≤8）实现。CAN FD 需调整 `CANP_SINGLE_MAX`/`CANP_MULTI_*` 等常量并改发送切片逻辑，框架已为此预留扩展点。

**Q: 如何与 DroneCAN 设备互通？**
A: 本协议 ID 编码、tail byte、CRC-16-CCITT 完全遵循 UAVCAN v0。只要双方节点 ID、消息/服务类型 ID 约定一致即可互通。注意 DroneCAN 的数据类型 ID 与 DSDL 定义对应，需自行匹配。
