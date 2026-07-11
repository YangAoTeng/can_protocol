/**
 * @file    test_rx_multi.c
 * @brief   G9 — 多帧重组(核心鲁棒性测试)
 */

#include "test_harness.h"
#include "test_fixture.h"
#include "test_internals.h"
#include <string.h>

static uint8_t  g_buf[CANP_MAX_PAYLOAD];
static uint32_t g_len;
static int      g_hit;

static void on_bc(const canp_broadcast_meta_t *meta,
                  const uint8_t *payload, uint32_t len, void *user)
{
    (void)meta; (void)user;
    g_hit = 1;
    g_len = len;
    memcpy(g_buf, payload, len);
}

static void setup_pair(canp_t *tx, canp_t *rx)
{
    vbus_reset();
    g_mock_tick = 0;
    g_hit = 0; g_len = 0;
    make_can(tx, 10, 0);
    make_can(rx, 20, 0);
}

static void rx_multi_reassemble_ok(void)
{
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[40]; uint32_t i;
    for (i = 0; i < 40; ++i) d[i] = (uint8_t)(i + 1);
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 40);
    vbus_deliver(&rx);
    EXPECT_TRUE(g_hit);
    EXPECT_UINT_EQ(g_len, 40);
    EXPECT_MEM_EQ(g_buf, d, 40);
}

static void rx_multi_crc_corrupt_last(void)
{
    /* 篡改末帧数据字节,破坏 CRC → 应丢弃 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[20]; uint32_t i;
    for (i = 0; i < 20; ++i) d[i] = (uint8_t)i;
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 20);
    /* 末帧索引:vbus_count()-1,篡改其 data[0](非 tail) */
    vbus_tamper(vbus_count() - 1, 0, 0xFF);
    vbus_deliver(&rx);
    EXPECT_FALSE(g_hit);   /* CRC 错,丢弃 */
}

static void rx_multi_crc_corrupt_first(void)
{
    /* 篡改首帧的 CRC 字节 → 末帧校验失败 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[20]; uint32_t i;
    for (i = 0; i < 20; ++i) d[i] = (uint8_t)i;
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 20);
    vbus_tamper(0, 0, 0xFF);   /* 篡改 CRC_lo */
    vbus_deliver(&rx);
    EXPECT_FALSE(g_hit);
}

static void rx_multi_toggle_disorder(void)
{
    /* 让中间帧 toggle 失序 → 会话丢弃 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[40]; uint32_t i;
    for (i = 0; i < 40; ++i) d[i] = (uint8_t)i;
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 40);
    /* 6 帧:第 2 帧(index 2)的 toggle 位翻转 */
    {
        const vframe_t *f = vbus_frame(2);
        /* tail 在 data[dlc-1],翻转 toggle 位 */
        g_vbus.frames[2].data[f->dlc - 1] ^= TI_TAIL_TOGGLE;
    }
    vbus_deliver(&rx);
    EXPECT_FALSE(g_hit);
}

static void rx_multi_frame_loss(void)
{
    /* 丢一帧中间帧 → 重组失败 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[40]; uint32_t i;
    for (i = 0; i < 40; ++i) d[i] = (uint8_t)i;
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 40);
    {
        int skip = 2;   /* 跳过 index 2 */
        vbus_deliver_with_drops(&rx, &skip, 1);
    }
    EXPECT_FALSE(g_hit);
}

static void rx_multi_loss_first_frame(void)
{
    /* 丢首帧(含 CRC):后续帧无会话可匹配 → 整个传输被丢弃 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[40]; uint32_t i;
    for (i = 0; i < 40; ++i) d[i] = (uint8_t)i;
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 40);   /* 6帧: idx0=首帧 */
    {
        int skip = 0;   /* 丢首帧 */
        vbus_deliver_with_drops(&rx, &skip, 1);
    }
    EXPECT_FALSE(g_hit);   /* 没有首帧, 无法建立会话, 不回调 */
}

static void rx_multi_loss_last_frame(void)
{
    /* 丢末帧(带 EOT):永远不会触发"传输完成",不回调。
       且残留会话会被 poll 老化清理。 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[40]; uint32_t i;
    for (i = 0; i < 40; ++i) d[i] = (uint8_t)i;
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 40);   /* idx5=末帧(EOT) */
    {
        int skip = 5;   /* 丢末帧 */
        vbus_deliver_with_drops(&rx, &skip, 1);
    }
    EXPECT_FALSE(g_hit);   /* 缺末帧, 永远拼不完 */
    /* 推进时间, 残留会话应被清理(不崩溃) */
    mock_tick_advance(CANP_RX_SESSION_TIMEOUT_MS + 1);
    canp_poll(&rx);
    EXPECT_FALSE(g_hit);
}

static void rx_multi_loss_multiple_frames(void)
{
    /* 同时丢多帧(中间丢 idx1、idx3)→ toggle 链断裂, 重组失败 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[40]; uint32_t i;
    for (i = 0; i < 40; ++i) d[i] = (uint8_t)i;
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 40);   /* 6帧 */
    {
        int skip[] = {1, 3};   /* 丢 idx1 和 idx3 */
        vbus_deliver_with_drops(&rx, skip, 2);
    }
    EXPECT_FALSE(g_hit);
}

static void rx_multi_loss_first_then_recover(void)
{
    /* 丢首帧的传输被丢弃后,下一次完整传输(TID 递增)应能正常接收。
       验证丢包不会"卡住"接收端,新传输可恢复。 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[40]; uint32_t i;
    for (i = 0; i < 40; ++i) d[i] = (uint8_t)(i + 1);
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);

    /* 第一次:丢首帧 → 失败 */
    canp_send_broadcast(&tx, 4, 0x200, d, 40);   /* TID=0 */
    {
        int skip = 0;
        vbus_deliver_with_drops(&rx, &skip, 1);
    }
    EXPECT_FALSE(g_hit);

    /* 第二次:完整投递(TID=1) → 应成功, 数据正确 */
    canp_send_broadcast(&tx, 4, 0x200, d, 40);   /* TID=1 */
    vbus_deliver(&rx);
    EXPECT_TRUE(g_hit);
    EXPECT_UINT_EQ(g_len, 40);
    EXPECT_MEM_EQ(g_buf, d, 40);
}

static void rx_multi_session_timeout(void)
{
    /* 多帧间隙超时:首帧到达后等超时,会话老化 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[40]; uint32_t i;
    for (i = 0; i < 40; ++i) d[i] = (uint8_t)i;
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, 40);

    /* 只交付首帧,然后超时 */
    {
        int skip1[] = {1, 2, 3, 4, 5};
        vbus_deliver_with_drops(&rx, skip1, 5);
    }
    EXPECT_FALSE(g_hit);
    /* 推进时间超过会话超时 */
    mock_tick_advance(CANP_RX_SESSION_TIMEOUT_MS + 1);
    canp_poll(&rx);
    /* 会话已被清除;此时再投递后续帧也不会触发(toggle 失序) */
    vbus_deliver(&rx);
    EXPECT_FALSE(g_hit);
}

static void rx_multi_max_payload(void)
{
    /* 256B 最大负载重组 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t d[CANP_MAX_PAYLOAD]; uint32_t i;
    for (i = 0; i < CANP_MAX_PAYLOAD; ++i) d[i] = (uint8_t)(i & 0xFF);
    canp_subscribe_broadcast(&rx, 0x200, on_bc, NULL);
    canp_send_broadcast(&tx, 4, 0x200, d, CANP_MAX_PAYLOAD);
    vbus_deliver(&rx);
    EXPECT_TRUE(g_hit);
    EXPECT_UINT_EQ(g_len, CANP_MAX_PAYLOAD);
    EXPECT_MEM_EQ(g_buf, d, CANP_MAX_PAYLOAD);
}

void group_rx_multi_runner(void)
{
    GROUP_BEGIN("G9 多帧重组");
    RUN(rx_multi_reassemble_ok);
    RUN(rx_multi_crc_corrupt_last);
    RUN(rx_multi_crc_corrupt_first);
    RUN(rx_multi_toggle_disorder);
    RUN(rx_multi_frame_loss);
    RUN(rx_multi_loss_first_frame);
    RUN(rx_multi_loss_last_frame);
    RUN(rx_multi_loss_multiple_frames);
    RUN(rx_multi_loss_first_then_recover);
    RUN(rx_multi_session_timeout);
    RUN(rx_multi_max_payload);
}
