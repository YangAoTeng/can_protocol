/**
 * @file    test_tx_single.c
 * @brief   G5 — 单帧发送(含 len=0 与边界)
 */

#include "test_harness.h"
#include "test_fixture.h"
#include "test_internals.h"
#include <string.h>

/* 从 ID 解析广播字段(独立验证) */
#define BC_MSGTYPE(id) (((id) >> 8) & 0xFFFFu)
#define BC_SRC(id)     ((id) & 0x7Fu)

static void setup(canp_t *can)
{
    vbus_reset();
    g_mock_tick = 0;
    make_can(can, 10, 0);
}

static void tx_zero_len(void)
{
    canp_t can; setup(&can);
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x100, NULL, 0), CANP_OK);
    EXPECT_INT_EQ(vbus_count(), 1);
    {
        const vframe_t *f = vbus_frame(0);
        /* len=0:DLC=1, 仅 tail,tail = SOT|EOT */
        EXPECT_UINT_EQ(f->dlc, 1);
        EXPECT_UINT_EQ(f->data[0], TI_TAIL_SOT | TI_TAIL_EOT);
    }
}

static void tx_one_byte(void)
{
    canp_t can; setup(&can);
    uint8_t d = 0xAB;
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x100, &d, 1), CANP_OK);
    EXPECT_INT_EQ(vbus_count(), 1);
    {
        const vframe_t *f = vbus_frame(0);
        EXPECT_UINT_EQ(f->dlc, 2);                 /* 1B data + tail */
        EXPECT_UINT_EQ(f->data[0], 0xAB);
        EXPECT_UINT_EQ(f->data[1], TI_TAIL_SOT | TI_TAIL_EOT);
    }
}

static void tx_seven_bytes_boundary(void)
{
    /* 7B 仍是单帧,DLC=8 */
    canp_t can; setup(&can);
    uint8_t d[7] = {1, 2, 3, 4, 5, 6, 7};
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x100, d, 7), CANP_OK);
    EXPECT_INT_EQ(vbus_count(), 1);
    {
        const vframe_t *f = vbus_frame(0);
        EXPECT_UINT_EQ(f->dlc, 8);
        EXPECT_MEM_EQ(f->data, d, 7);
        EXPECT_UINT_EQ(f->data[7], TI_TAIL_SOT | TI_TAIL_EOT);
    }
}

static void tx_can_id_fields(void)
{
    canp_t can; setup(&can);
    uint8_t d = 0x00;
    canp_send_broadcast(&can, 7, 0x1234, &d, 1);
    {
        const vframe_t *f = vbus_frame(0);
        EXPECT_UINT_EQ(BC_MSGTYPE(f->can_id), 0x1234);
        EXPECT_UINT_EQ(BC_SRC(f->can_id), 10);
        EXPECT_TRUE(canp_id_is_service(f->can_id) == 0);
    }
}

static void tx_hw_fail(void)
{
    canp_t can; setup(&can);
    uint8_t d = 0x01;
    g_vbus.send_fail_after = 1;   /* 第 1 次发送失败 */
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x100, &d, 1), CANP_ERR_HW);
}

static void tx_null_data_nonzero_len(void)
{
    canp_t can; setup(&can);
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x100, NULL, 4), CANP_ERR_PARAM);
}

static void tx_too_big(void)
{
    canp_t can; setup(&can);
    uint8_t buf[CANP_MAX_PAYLOAD + 1];
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x100, buf, CANP_MAX_PAYLOAD + 1),
                  CANP_ERR_TOO_BIG);
}

static void tx_not_initialized(void)
{
    canp_t can;
    memset(&can, 0, sizeof(can));   /* initialized=0 */
    uint8_t d = 1;
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x100, &d, 1), CANP_ERR_PARAM);
}

static void tx_null_handle(void)
{
    uint8_t d = 1;
    EXPECT_INT_EQ(canp_send_broadcast(NULL, 4, 0x100, &d, 1), CANP_ERR_PARAM);
}

void group_tx_single_runner(void)
{
    GROUP_BEGIN("G5 单帧发送");
    RUN(tx_zero_len);
    RUN(tx_one_byte);
    RUN(tx_seven_bytes_boundary);
    RUN(tx_can_id_fields);
    RUN(tx_hw_fail);
    RUN(tx_null_data_nonzero_len);
    RUN(tx_too_big);
    RUN(tx_not_initialized);
    RUN(tx_null_handle);
}
