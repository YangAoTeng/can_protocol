/**
 * @file    test_tx_tid.c
 * @brief   G7 — Transfer ID 管理
 *
 * 每个发送端点(kind, type_id, peer)维护独立 5 位 TID 计数器,发送后 +1 mod 32。
 */

#include "test_harness.h"
#include "test_fixture.h"
#include "test_internals.h"

static void setup(canp_t *can)
{
    vbus_reset();
    g_mock_tick = 0;
    make_can(can, 10, 0);
}

/* 取首帧 tail 的 TID(广播单帧 tail 在 data[dlc-1]) */
static uint8_t get_tid(const vframe_t *f)
{
    return f->data[f->dlc - 1] & TI_TAIL_TID_MASK;
}

static void tid_increments_same_endpoint(void)
{
    canp_t can; setup(&can);
    uint8_t d = 1;
    canp_send_broadcast(&can, 4, 0x100, &d, 1);   /* TID 0 */
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 0);
    vbus_reset();
    canp_send_broadcast(&can, 4, 0x100, &d, 1);   /* TID 1 */
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 1);
    vbus_reset();
    canp_send_broadcast(&can, 4, 0x100, &d, 1);   /* TID 2 */
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 2);
}

static void tid_independent_per_type_id(void)
{
    canp_t can; setup(&can);
    uint8_t d = 1;
    canp_send_broadcast(&can, 4, 0x100, &d, 1);   /* type 0x100: TID 0 */
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 0);
    vbus_reset();
    canp_send_broadcast(&can, 4, 0x200, &d, 1);   /* type 0x200: TID 0(独立) */
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 0);
    vbus_reset();
    canp_send_broadcast(&can, 4, 0x100, &d, 1);   /* type 0x100: TID 1 */
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 1);
}

static void tid_independent_broadcast_vs_service(void)
{
    canp_t can; setup(&can);
    uint8_t d = 1;
    /* 广播 type 0x40 和服务 type 0x40 应是不同端点 */
    canp_send_broadcast(&can, 4, 0x40, &d, 1);
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 0);
    vbus_reset();
    canp_send_service_response(&can, 4, 0x40, 20, &d, 1);
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 0);
}

static void tid_independent_per_peer(void)
{
    canp_t can; setup(&can);
    uint8_t d = 1;
    /* 服务响应:dst 20 与 dst 30 独立 */
    canp_send_service_response(&can, 4, 0x40, 20, &d, 1);
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 0);
    vbus_reset();
    canp_send_service_response(&can, 4, 0x40, 30, &d, 1);
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 0);
}

static void tid_wraparound_32(void)
{
    /* 发 32 次,TID 从 0..31,第 33 次回绕到 0 */
    canp_t can; setup(&can);
    uint8_t d = 1;
    uint32_t i;
    for (i = 0; i < 32; ++i) {
        vbus_reset();
        canp_send_broadcast(&can, 4, 0x100, &d, 1);
        EXPECT_UINT_EQ(get_tid(vbus_frame(0)), i % 32);
    }
    /* 第 33 次:回绕到 0 */
    vbus_reset();
    canp_send_broadcast(&can, 4, 0x100, &d, 1);
    EXPECT_UINT_EQ(get_tid(vbus_frame(0)), 0);
}

static void tid_endpoint_table_full(void)
{
    /* 用尽所有端点槽,再发新端点应失败 */
    canp_t can; setup(&can);
    uint8_t d = 1;
    uint32_t i;
    int rc = CANP_OK;
    /* CANP_TX_ENDPOINT_SLOTS 个不同 type_id */
    for (i = 0; i < CANP_TX_ENDPOINT_SLOTS; ++i) {
        rc = canp_send_broadcast(&can, 4, (uint16_t)(0x100 + i), &d, 1);
        vbus_reset();
        if (rc != CANP_OK) break;
    }
    EXPECT_INT_EQ(rc, CANP_OK);
    /* 多发一个不同 type_id → 表满 */
    rc = canp_send_broadcast(&can, 4, 0x100 + CANP_TX_ENDPOINT_SLOTS, &d, 1);
    EXPECT_INT_EQ(rc, CANP_ERR_FULL);
}

void group_tx_tid_runner(void)
{
    GROUP_BEGIN("G7 Transfer ID 管理");
    RUN(tid_increments_same_endpoint);
    RUN(tid_independent_per_type_id);
    RUN(tid_independent_broadcast_vs_service);
    RUN(tid_independent_per_peer);
    RUN(tid_wraparound_32);
    RUN(tid_endpoint_table_full);
}
