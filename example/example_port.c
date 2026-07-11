/**
 * @file    example_port.c
 * @brief   平台移植示例 —— 演示如何为 can_protocol 填充硬件回调
 *
 * 本文件是"桩",不是真实驱动。它展示一个典型 MCU 平台上:
 *   - canp_hw_send_t        如何对接 CAN 驮动发送
 *   - canp_hw_now_ms_t      如何提供毫秒时间基准(SysTick)
 *   - canp_hw_lock/unlock_t 如何实现临界区(关中断)
 *   - RX 帧如何从 CAN RX ISR 喂给协议层
 *
 * 把本文件里的伪代码替换成你目标 MCU 的真实 API 即可。
 */

#include "can_protocol.h"

/* ===================== 假设的目标 MCU 接口(替换为真实驱动) ===================== */

extern void     mcu_can_send(uint32_t id, const uint8_t *data, uint8_t dlc); /* 阻塞发送 */
extern uint32_t mcu_get_tick_ms(void);                                        /* SysTick 毫秒 */
extern void     mcu_enter_critical(void);                                     /* __disable_irq() */
extern void     mcu_exit_critical(void);                                      /* __enable_irq()  */

/* ===================== 回调实现 ===================== */

/**
 * 发送一帧 CAN。
 * 协议层只产出 29-bit 扩展帧,ide 始终为 1。
 * 此处把 can_id 与 data 交给底层驱动。
 */
static int port_hw_send(uint32_t can_id, uint8_t ide,
                        const uint8_t *data, uint8_t dlc, void *user)
{
    (void)ide;     /* 本协议恒为扩展帧 */
    (void)user;
    mcu_can_send(can_id, data, dlc);
    return 0;      /* 0 = 成功 */
}

static uint32_t port_now_ms(void *user)
{
    (void)user;
    return mcu_get_tick_ms();
}

static void port_lock(void *user)   { (void)user; mcu_enter_critical(); }
static void port_unlock(void *user) { (void)user; mcu_exit_critical();   }

/* ===================== 初始化句柄 ===================== */

static canp_t g_can;   /* 全局协议句柄(单 CAN 实例) */

canp_t *app_get_can(void)
{
    return &g_can;
}

void app_can_init(uint8_t my_node_id)
{
    canp_config_t cfg = {
        .hw_send    = port_hw_send,
        .hw_now_ms  = port_now_ms,
        .hw_lock    = port_lock,
        .hw_unlock  = port_unlock,
        .alloc      = 0,        /* 使用句柄内静态缓冲,无需动态分配 */
        .free_fn    = 0,
        .user       = 0,
        .node_id    = my_node_id,
    };
    canp_init(&g_can, &cfg);
}

/* ===================== RX 帧入口(从 CAN RX ISR 调用) ===================== */

/**
 * 在 CAN 接收完成中断里调用此函数。
 *
 * @note 关键点:
 *   1. canp_rx_feed 内部已经用 hw_lock/unlock 保护会话表,
 *      所以这里只要把收到的原始帧传进去即可,无需额外关中断。
 *   2. ISR 里只做"入表",真正的回调(订阅回调 / 响应回调)会在
 *      canp_rx_feed 内部触发——因此回调必须短小,或把工作交给
 *      canp_poll 在任务上下文处理(如需更重的工作,自行加队列)。
 */
void app_can_rx_isr(uint32_t can_id, const uint8_t *data, uint8_t dlc)
{
    canp_rx_feed(&g_can, can_id, data, dlc);
}

/* ===================== 周期任务(主循环 1ms 调一次) ===================== */

void app_can_poll(void)
{
    canp_poll(&g_can);   /* 处理服务超时 + 多帧会话老化 */
}
