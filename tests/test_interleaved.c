/**
 * @file    test_interleaved.c
 * @brief   G18 — 多帧传输中途插入单帧的交错场景
 *
 * 验证:正在重组多帧时,总线上插进来其它单帧消息,多帧重组是否仍正确。
 * 这是真实 CAN 总线上常见的场景(多帧大数据传输期间,其它节点同时
 * 发短消息,或同一节点发别的消息)。
 *
 * 分三种情况:
 *   1. 插入"不同消息类型"的单帧 —— 应互不干扰
 *   2. 插入"相同消息类型但不同 TID"的单帧 —— 应各自独立完成
 *   3. 插入"相同消息类型且相同 TID"的单帧 —— 单帧会打断未完成的多帧会话
 */

#include "test_harness.h"
#include "test_fixture.h"
#include "test_internals.h"
#include <string.h>

/* ---- 回调记录器 ---- */
static uint8_t  g_buf_multi[CANP_MAX_PAYLOAD];   /* 多帧 0x200 的结果 */
static uint32_t g_len_multi;
static int      g_hit_multi;
static int      g_hit_single;                     /* 单帧 0x100 的命中次数 */

static void on_multi(const canp_broadcast_meta_t *m,
                     const uint8_t *p, uint32_t l, void *u)
{ (void)m;(void)u; g_hit_multi++; g_len_multi = l;
  if (p && l <= CANP_MAX_PAYLOAD) memcpy(g_buf_multi, p, l); }

static void on_single(const canp_broadcast_meta_t *m,
                      const uint8_t *p, uint32_t l, void *u)
{ (void)m;(void)p;(void)l;(void)u; g_hit_single++; }

static void setup_pair(canp_t *tx, canp_t *rx)
{
    vbus_reset(); g_mock_tick = 0;
    g_hit_multi = g_hit_single = 0; g_len_multi = 0;
    make_can(tx, 10, 0);
    make_can(rx, 20, 0);
    canp_subscribe_broadcast(rx, 0x200, on_multi, NULL);
    canp_subscribe_broadcast(rx, 0x100, on_single, NULL);
}

/* 把 g_vbus 里第 idx 帧直接喂给 rx(不清空缓冲) */
static void feed_frame(canp_t *rx, int idx)
{
    canp_rx_feed(rx, g_vbus.frames[idx].can_id,
                 g_vbus.frames[idx].data, g_vbus.frames[idx].dlc);
}

/* ============================================================ */

static void case1_insert_different_type(void)
{
    /* 场景:多帧 0x200(6帧) 传到一半时,插入一个单帧 0x100。
       两者消息类型不同,应互不影响,多帧仍完整重组。 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t big[40]; uint32_t i;
    int saved_dlc[6];
    uint8_t saved[6][8];
    uint32_t saved_id[6];
    int k;

    for (i = 0; i < 40; ++i) big[i] = (uint8_t)(i + 1);
    canp_send_broadcast(&tx, 4, 0x200, big, 40);   /* 捕获6帧 */
    /* 先把多帧6帧完整保存下来(后面要被单帧覆盖) */
    for (k = 0; k < 6; ++k) {
        saved_id[k]  = g_vbus.frames[k].can_id;
        saved_dlc[k] = g_vbus.frames[k].dlc;
        memcpy(saved[k], g_vbus.frames[k].data, 8);
    }

    /* 交付多帧前2帧 */
    feed_frame(&rx, 0);
    feed_frame(&rx, 1);
    EXPECT_INT_EQ(g_hit_multi, 0);   /* 还没拼完 */

    /* 插入单帧 0x100(不同类型) */
    {
        uint8_t single[3] = {0xAA, 0xBB, 0xCC};
        vbus_reset();
        canp_send_broadcast(&tx, 4, 0x100, single, 3);
        feed_frame(&rx, 0);
        EXPECT_INT_EQ(g_hit_single, 1);   /* 单帧立即触发,不受多帧影响 */
    }
    EXPECT_INT_EQ(g_hit_multi, 0);   /* 多帧仍未受影响 */

    /* 把保存的多帧剩余4帧(idx 2..5)手动喂回。
       注意:g_vbus 已被单帧覆盖,所以直接用 saved 数组构造帧喂入。 */
    for (k = 2; k < 6; ++k) {
        canp_rx_feed(&rx, saved_id[k], saved[k], (uint8_t)saved_dlc[k]);
    }
    EXPECT_INT_EQ(g_hit_multi, 1);    /* 多帧完整重组成功 */
    EXPECT_UINT_EQ(g_len_multi, 40);
    EXPECT_MEM_EQ(g_buf_multi, big, 40);
}

static void case2_insert_same_type_diff_tid(void)
{
    /* 场景:多帧 0x200(TID=0) 传一半,插入单帧 0x200(TID=5,不同)。
       期望:两者 TID 不同,各自独立完成。
       单帧 TID=5 找不到 TID=0 的会话,走 sot&&eot 分支分发,
       不会清掉 TID=0 的多帧会话;后续多帧剩余帧能继续拼完。 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t big[20]; uint32_t i;
    int nframes, k;
    static int saved_dlc[VBUS_MAX_FRAMES];
    static uint8_t saved[VBUS_MAX_FRAMES][8];
    static uint32_t saved_id[VBUS_MAX_FRAMES];

    for (i = 0; i < 20; ++i) big[i] = (uint8_t)(i + 1);
    canp_send_broadcast(&tx, 4, 0x200, big, 20);   /* 多帧 TID=0 */
    nframes = vbus_count();
    for (k = 0; k < nframes; ++k) {
        saved_id[k]  = g_vbus.frames[k].can_id;
        saved_dlc[k] = g_vbus.frames[k].dlc;
        memcpy(saved[k], g_vbus.frames[k].data, 8);
    }

    /* 交付多帧首帧(TID=0) */
    feed_frame(&rx, 0);
    EXPECT_INT_EQ(g_hit_multi, 0);

    /* 插入单帧 0x200,TID=5(不同 TID) */
    {
        vframe_t single;
        single.can_id = saved_id[0];   /* 同 type 0x200, src 10 */
        single.dlc = 2;
        single.data[0] = 0x77;
        single.data[1] = (uint8_t)(TI_TAIL_SOT | TI_TAIL_EOT | 5);
        canp_rx_feed(&rx, single.can_id, single.data, single.dlc);
    }
    /* 单帧 TID=5 完整 → 触发一次 on_multi */
    EXPECT_INT_EQ(g_hit_multi, 1);
    EXPECT_UINT_EQ(g_len_multi, 1);

    /* 多帧 TID=0 的会话应仍在,投递剩余所有帧(1..nframes-1) */
    for (k = 1; k < nframes; ++k) {
        canp_rx_feed(&rx, saved_id[k], saved[k], (uint8_t)saved_dlc[k]);
    }
    EXPECT_INT_EQ(g_hit_multi, 2);   /* 多帧也完整重组 */
    EXPECT_UINT_EQ(g_len_multi, 20);
}

static void case3_single_same_tid_interrupts_multi(void)
{
    /* 场景:多帧 0x200(TID=0) 传一半,插入单帧 0x200(同 TID=0)。
       单帧走 sot&&eot 分支,会清掉那个未完成的多帧会话(in_use=0)。
       之后多帧剩余帧到来时,因 toggle 失序,无法继续 → 多帧被丢弃。
       这记录了当前实现的行为(单帧同TID会打断多帧)。 */
    canp_t tx, rx; setup_pair(&tx, &rx);
    uint8_t big[20]; uint32_t i;

    for (i = 0; i < 20; ++i) big[i] = (uint8_t)(i + 1);
    canp_send_broadcast(&tx, 4, 0x200, big, 20);   /* 多帧 TID=0, 3帧 */

    feed_frame(&rx, 0);   /* 多帧首帧 */

    /* 插入单帧 0x200,同 TID=0 */
    {
        vframe_t single;
        single.can_id = g_vbus.frames[0].can_id;
        single.dlc = 2;
        single.data[0] = 0x55;
        single.data[1] = (uint8_t)(TI_TAIL_SOT | TI_TAIL_EOT | 0);  /* TID=0 同 */
        canp_rx_feed(&rx, single.can_id, single.data, single.dlc);
    }
    EXPECT_INT_EQ(g_hit_multi, 1);   /* 单帧触发(打断了多帧) */

    /* 多帧剩余帧到来 → 会话已被清,首帧之后的帧 toggle 不符 → 丢弃 */
    feed_frame(&rx, 1);
    feed_frame(&rx, 2);
    EXPECT_INT_EQ(g_hit_multi, 1);   /* 多帧没拼完,不再触发 */
}

void group_interleaved_runner(void)
{
    GROUP_BEGIN("G18 多帧与单帧交错");
    RUN(case1_insert_different_type);
    RUN(case2_insert_same_type_diff_tid);
    RUN(case3_single_same_tid_interrupts_multi);
}
