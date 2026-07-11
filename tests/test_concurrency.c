/**
 * @file    test_concurrency.c
 * @brief   G15 — 并发/锁
 *
 * 用 mock 锁计数器验证临界区进出成对,以及 NULL 锁下功能仍正确。
 */

#include "test_harness.h"
#include "test_fixture.h"
#include <string.h>

static int g_hit;
static void on_bc(const canp_broadcast_meta_t *m, const uint8_t *p,
                  uint32_t l, void *u) { (void)m;(void)p;(void)l;(void)u; g_hit++; }

static void lock_called_on_send(void)
{
    /* 发送时应成对调用 lock/unlock */
    canp_t tx;
    vbus_reset(); g_mock_tick = 0;
    make_can(&tx, 10, 1 /*use_lock*/);
    {
        uint8_t d = 1;
        int lock_before = g_vbus.lock_count;
        int unlock_before = g_vbus.unlock_count;
        canp_send_broadcast(&tx, 4, 0x100, &d, 1);
        EXPECT_TRUE(g_vbus.lock_count > lock_before);
        EXPECT_TRUE(g_vbus.unlock_count > unlock_before);
        /* 进出成对(差值平衡) */
        EXPECT_INT_EQ((g_vbus.lock_count - lock_before),
                      (g_vbus.unlock_count - unlock_before));
    }
}

static void lock_called_on_rx(void)
{
    canp_t tx, rx;
    vbus_reset(); g_mock_tick = 0; g_hit = 0;
    make_can(&tx, 10, 1);
    make_can(&rx, 20, 1);
    canp_subscribe_broadcast(&rx, 0x100, on_bc, NULL);
    {
        uint8_t d = 1;
        canp_send_broadcast(&tx, 4, 0x100, &d, 1);
    }
    {
        int lock_before = g_vbus.lock_count;
        int unlock_before = g_vbus.unlock_count;
        vbus_deliver(&rx);
        EXPECT_TRUE(g_vbus.lock_count > lock_before);
        EXPECT_TRUE(g_vbus.unlock_count > unlock_before);
    }
    EXPECT_TRUE(g_hit);
}

static void lock_null_functional(void)
{
    /* lock=NULL/unlock=NULL 时功能仍正确(单线程无竞态) */
    canp_t tx, rx;
    vbus_reset(); g_mock_tick = 0; g_hit = 0;
    make_can(&tx, 10, 0 /*no lock*/);
    make_can(&rx, 20, 0);
    EXPECT_TRUE(tx.cfg.hw_lock == NULL);
    canp_subscribe_broadcast(&rx, 0x100, on_bc, NULL);
    {
        uint8_t d[3] = {1, 2, 3};
        canp_send_broadcast(&tx, 4, 0x100, d, 3);
    }
    vbus_deliver(&rx);
    EXPECT_TRUE(g_hit);   /* 不崩溃且功能正常 */
}

static void lock_balanced_over_lifecycle(void)
{
    /* 一系列操作后 lock/unlock 总数相等 */
    canp_t can;
    vbus_reset(); g_mock_tick = 0;
    make_can(&can, 10, 1);
    {
        uint8_t d = 1;
        uint32_t i;
        for (i = 0; i < 5; ++i) {
            canp_send_broadcast(&can, 4, 0x100, &d, 1);
            vbus_reset();
        }
        canp_poll(&can);
    }
    EXPECT_INT_EQ(g_vbus.lock_count, g_vbus.unlock_count);
}

void group_concurrency_runner(void)
{
    GROUP_BEGIN("G15 并发/锁");
    RUN(lock_called_on_send);
    RUN(lock_called_on_rx);
    RUN(lock_null_functional);
    RUN(lock_balanced_over_lifecycle);
}
