/**
 * @file    test_fixture.c
 * @brief   测试夹具实现 —— 虚拟 CAN 总线 + mock 时钟
 */

#include "test_fixture.h"
#include <string.h>

/* ==========================================================================
 * 全局状态
 * ========================================================================== */

vbus_t   g_vbus;
uint32_t g_mock_tick;

/* ==========================================================================
 * 虚拟总线
 * ========================================================================== */

void vbus_reset(void)
{
    memset(&g_vbus, 0, sizeof(g_vbus));
}

int vbus_hw_send(uint32_t can_id, uint8_t ide, const uint8_t *data,
                 uint8_t dlc, void *user)
{
    (void)ide; (void)user;
    g_vbus.send_calls++;
    /* 失败注入:send_fail_after>0 时,第 N 次发送失败 */
    if (g_vbus.send_fail_after > 0 && g_vbus.send_calls >= g_vbus.send_fail_after) {
        return -1;
    }
    if (g_vbus.count >= VBUS_MAX_FRAMES) return -1;
    g_vbus.frames[g_vbus.count].can_id = can_id;
    g_vbus.frames[g_vbus.count].dlc    = dlc;
    memcpy(g_vbus.frames[g_vbus.count].data, data, dlc);
    g_vbus.count++;
    return 0;
}

void vbus_deliver(canp_t *rx)
{
    vbus_deliver_with_drops(rx, NULL, 0);
}

void vbus_deliver_with_drops(canp_t *rx, const int *skip, int skip_n)
{
    int i;
    for (i = 0; i < g_vbus.count; ++i) {
        int dropped = 0;
        int j;
        if (skip) {
            for (j = 0; j < skip_n; ++j) {
                if (skip[j] == i) { dropped = 1; break; }
            }
        }
        if (!dropped) {
            canp_rx_feed(rx, g_vbus.frames[i].can_id,
                         g_vbus.frames[i].data, g_vbus.frames[i].dlc);
        }
    }
    g_vbus.count = 0;   /* 清空捕获,便于后续断言 */
}

void vbus_tamper(int idx, int byte_idx, uint8_t xor_val)
{
    if (idx < 0 || idx >= g_vbus.count) return;
    if (byte_idx < 0 || byte_idx >= g_vbus.frames[idx].dlc) return;
    g_vbus.frames[idx].data[byte_idx] ^= xor_val;
}

const vframe_t *vbus_frame(int idx)
{
    if (idx < 0 || idx >= g_vbus.count) return NULL;
    return &g_vbus.frames[idx];
}

int vbus_count(void)
{
    return g_vbus.count;
}

/* ==========================================================================
 * Mock 时钟
 * ========================================================================== */

void mock_tick_advance(uint32_t ms)
{
    g_mock_tick += ms;
}

void mock_tick_set(uint32_t ms)
{
    g_mock_tick = ms;
}

uint32_t mock_hw_now_ms(void *user)
{
    (void)user;
    return g_mock_tick;
}

/* ==========================================================================
 * 锁 mock
 * ========================================================================== */

void test_lock(void *user)   { (void)user; g_vbus.lock_count++; }
void test_unlock(void *user) { (void)user; g_vbus.unlock_count++; }

/* ==========================================================================
 * 句柄工厂
 * ========================================================================== */

void make_can(canp_t *can, uint8_t node_id, int use_lock)
{
    canp_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.hw_send   = vbus_hw_send;
    cfg.hw_now_ms = mock_hw_now_ms;
    cfg.hw_lock   = use_lock ? test_lock   : NULL;
    cfg.hw_unlock = use_lock ? test_unlock : NULL;
    cfg.node_id   = node_id;
    canp_init(can, &cfg);
}
