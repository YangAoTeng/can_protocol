/**
 * @file    test_fixture.h
 * @brief   测试夹具 —— 虚拟 CAN 总线 + mock 时钟 + 句柄工厂
 *
 * 虚拟总线:
 *   - 捕获协议层 hw_send 输出的所有帧(id/dlc/data[8])
 *   - vbus_deliver:把捕获帧逐个喂给接收方(环回)
 *   - vbus_tamper / vbus_drop:故意篡改/丢帧,测重组鲁棒性
 *
 * mock 时钟:
 *   - mock_tick:可控毫秒,可任意推进或回绕,测超时
 *
 * 句柄工厂:
 *   - make_can(node_id):返回注入虚拟总线回调的 canp_t
 *
 * 注意:由于 can_protocol.c 已在 test_internals.c 编译,这里只声明
 *       公共 API,不再 include 源码。
 */

#ifndef TEST_FIXTURE_H
#define TEST_FIXTURE_H

#include "../can_protocol.h"
#include <stdint.h>

/* ==========================================================================
 * 虚拟 CAN 帧
 * ========================================================================== */

#define VBUS_MAX_FRAMES  64

typedef struct {
    uint32_t can_id;        /**< 29-bit ID */
    uint8_t  dlc;           /**< 1..8 */
    uint8_t  data[8];       /**< 帧数据 */
} vframe_t;

typedef struct {
    vframe_t frames[VBUS_MAX_FRAMES];
    int      count;                 /**< 已捕获帧数 */
    int      lock_count;            /**< hw_lock 调用次数(测并发) */
    int      unlock_count;          /**< hw_unlock 调用次数 */
    int      send_fail_after;       /* >0 时,第 N 次发送后返回失败(测 ERR_HW) */
    int      send_calls;            /* hw_send 总调用次数 */
} vbus_t;

extern vbus_t g_vbus;

/* ==========================================================================
 * 虚拟总线操作
 * ========================================================================== */

/** 复位虚拟总线(清空捕获帧、计数) */
void vbus_reset(void);

/** hw_send 回调实现:捕获帧到 g_vbus */
int vbus_hw_send(uint32_t can_id, uint8_t ide, const uint8_t *data,
                 uint8_t dlc, void *user);

/** 把捕获的帧逐个喂给 rx(环回),之后清空捕获 */
void vbus_deliver(canp_t *rx);

/**
 * @brief 按索引交付帧,可指定跳过某些帧(测多帧丢帧)
 * @param rx      接收句柄
 * @param skip    要跳过的帧索引数组(可为 NULL)
 * @param skip_n  skip 数组长度
 */
void vbus_deliver_with_drops(canp_t *rx, const int *skip, int skip_n);

/** 篡改已捕获的第 idx 帧第 byte_idx 字节 ^= xor_val */
void vbus_tamper(int idx, int byte_idx, uint8_t xor_val);

/** 取已捕获帧的第 idx 帧(便于断言字段) */
const vframe_t *vbus_frame(int idx);

/** 已捕获帧数 */
int vbus_count(void);

/* ==========================================================================
 * Mock 时钟
 * ========================================================================== */

extern uint32_t g_mock_tick;

/** 推进 mock 时钟 ms 毫秒 */
void mock_tick_advance(uint32_t ms);

/** 直接设置 mock 时钟(用于回绕测试) */
void mock_tick_set(uint32_t ms);

/** hw_now_ms 回调实现 */
uint32_t mock_hw_now_ms(void *user);

/* ==========================================================================
 * 句柄工厂
 * ========================================================================== */

/**
 * @brief 用虚拟总线回调初始化一个 canp_t(已 init)
 * @param can   句柄(由调用方分配)
 * @param node_id 本机节点 ID
 * @param use_lock 是否注入锁(1=注入计数锁,0=NULL 锁)
 */
void make_can(canp_t *can, uint8_t node_id, int use_lock);

/* ==========================================================================
 * 锁 mock(测临界区)
 * ========================================================================== */

void test_lock(void *user);
void test_unlock(void *user);

#endif /* TEST_FIXTURE_H */
