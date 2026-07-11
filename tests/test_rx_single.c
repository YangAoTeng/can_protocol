/**
 * @file    test_rx_single.c
 * @brief   G8 — 单帧接收
 */

#include "test_harness.h"
#include "test_fixture.h"
#include <string.h>

/* ---- 回调记录器 ---- */
static uint8_t  g_buf[CANP_MAX_PAYLOAD];
static uint32_t g_len;
static int      g_hit;
static uint16_t g_type;
static uint8_t  g_src;
static uint8_t  g_priority;   /* 验证 priority 字段是否被传递 */

static void on_bc(const canp_broadcast_meta_t *meta,
                  const uint8_t *payload, uint32_t len, void *user)
{
    (void)user;
    g_hit = 1;
    g_type = meta->msg_type_id;
    g_src = meta->src_node;
    g_priority = meta->priority;
    g_len = len;
    memcpy(g_buf, payload, len);
}

static void setup_pair(canp_t *tx, canp_t *rx)
{
    vbus_reset();
    g_mock_tick = 0;
    g_hit = 0; g_len = 0; g_priority = 0xFF;
    make_can(tx, 10, 0);
    make_can(rx, 20, 0);
}

static void rx_single_match(void)
{
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    canp_subscribe_broadcast(&rx, 0x100, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x100, d, 4);
    vbus_deliver(&rx);
    EXPECT_TRUE(g_hit);
    EXPECT_UINT_EQ(g_type, 0x100);
    EXPECT_UINT_EQ(g_src, 10);
    EXPECT_UINT_EQ(g_len, 4);
    EXPECT_MEM_EQ(g_buf, d, 4);
}

static void rx_single_unsubscribed(void)
{
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[2] = {1, 2};
    /* 订阅 0x100,但发送 0x200 */
    canp_subscribe_broadcast(&rx, 0x100, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 2);
    vbus_deliver(&rx);
    EXPECT_FALSE(g_hit);
}

static void rx_single_zero_len(void)
{
    canp_t tx, rx; setup_pair(&tx, &rx);
    canp_subscribe_broadcast(&rx, 0x100, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x100, NULL, 0);
    vbus_deliver(&rx);
    EXPECT_TRUE(g_hit);
    EXPECT_UINT_EQ(g_len, 0);
}

static void rx_priority_field(void)
{
    /* ⚠️ 重点验证:发送 priority=7,接收 meta.priority 应为 7。
       若为 0,则暴露 dispatch 中 priority 未从 ID 提取的缺陷。 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d = 1;
    canp_subscribe_broadcast(&rx, 0x100, on_bc, NULL);
    canp_send_broadcast(&tx, 7, 0x100, &d, 1);
    vbus_deliver(&rx);
    EXPECT_UINT_EQ(g_priority, 7);
}

static void rx_multiple_subscribers(void)
{
    /* 同 type_id 重复订阅应覆盖(不重复触发) */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d = 1;
    canp_subscribe_broadcast(&rx, 0x100, on_bc, NULL);
    canp_subscribe_broadcast(&rx, 0x100, on_bc, NULL);  /* 覆盖 */
    canp_send_broadcast(&tx, 4, 0x100, &d, 1);
    vbus_deliver(&rx);
    EXPECT_TRUE(g_hit);   /* 至少触发一次 */
}

void group_rx_single_runner(void)
{
    GROUP_BEGIN("G8 单帧接收");
    RUN(rx_single_match);
    RUN(rx_single_unsubscribed);
    RUN(rx_single_zero_len);
    RUN(rx_priority_field);
    RUN(rx_multiple_subscribers);
}
