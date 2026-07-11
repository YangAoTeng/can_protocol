/**
 * @file    test_tx_multi.c
 * @brief   G6 — 多帧分段发送
 *
 * 多帧规则(经典 CAN):
 *   首帧: CRC_lo, CRC_hi, 5B data, tail(SOT=1,EOT=0,toggle=0), DLC=8
 *   中间帧: 7B data, tail(SOT=0,EOT=0,toggle 翻转), DLC=8
 *   末帧: 剩余 data, tail(SOT=0,EOT=1)
 *   所有帧 TID 相同
 *
 * 帧数公式: 首帧携带 5B;每后续帧最多 7B。
 *   ceil((len-5)/7) 为后续帧数;总帧数 = 1 + ceil((len-5)/7)。
 *   注意 len-5 可能 <=0 时退化为多帧(8B 时 5+3=2 帧)。
 */

#include "test_harness.h"
#include "test_fixture.h"
#include "test_internals.h"
#include <string.h>

#define BC_MSGTYPE(id) (((id) >> 8) & 0xFFFFu)

static void setup(canp_t *can)
{
    vbus_reset();
    g_mock_tick = 0;
    make_can(can, 10, 0);
}

/* 期望帧数:len>7 → 1 + ceil((len-5)/7);len=8 → 5+3 = 1 首帧 + 1 末帧 = 2 */
static int expect_frame_count(uint32_t len)
{
    uint32_t remain, frames;
    if (len <= 7) return 1;
    remain = len - 5;   /* 首帧已发 5B */
    frames = 1 + (remain + 6) / 7;   /* ceil(remain/7) + 首帧 */
    return (int)frames;
}

/* ---- 用例 ---- */

static void multi_8_bytes(void)
{
    /* len=8:首帧 5B + 末帧 3B,共 2 帧 */
    canp_t can; setup(&can);
    uint8_t d[8]; uint32_t i;
    for (i = 0; i < 8; ++i) d[i] = (uint8_t)i;
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x200, d, 8), CANP_OK);
    EXPECT_INT_EQ(vbus_count(), expect_frame_count(8));
    EXPECT_INT_EQ(vbus_count(), 2);
}

static void multi_12_bytes(void)
{
    /* len=12:首5 + 7 = 12 恰好 → 2 帧(末帧满 7) */
    canp_t can; setup(&can);
    uint8_t d[12]; uint32_t i;
    for (i = 0; i < 12; ++i) d[i] = (uint8_t)i;
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x200, d, 12), CANP_OK);
    EXPECT_INT_EQ(vbus_count(), expect_frame_count(12));
    EXPECT_INT_EQ(vbus_count(), 2);
}

static void multi_13_bytes(void)
{
    /* len=13:首5 + 中7 + 末1 = 3 帧 */
    canp_t can; setup(&can);
    uint8_t d[13]; uint32_t i;
    for (i = 0; i < 13; ++i) d[i] = (uint8_t)i;
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x200, d, 13), CANP_OK);
    EXPECT_INT_EQ(vbus_count(), expect_frame_count(13));
    EXPECT_INT_EQ(vbus_count(), 3);
}

static void multi_40_bytes(void)
{
    /* len=40:首5 + 5*7=35 → 6 帧(末帧满 7) */
    canp_t can; setup(&can);
    uint8_t d[40]; uint32_t i;
    for (i = 0; i < 40; ++i) d[i] = (uint8_t)(i + 1);
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x200, d, 40), CANP_OK);
    EXPECT_INT_EQ(vbus_count(), 6);
}

static void multi_256_bytes_max(void)
{
    canp_t can; setup(&can);
    uint8_t d[CANP_MAX_PAYLOAD]; uint32_t i;
    for (i = 0; i < CANP_MAX_PAYLOAD; ++i) d[i] = (uint8_t)(i & 0xFF);
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x200, d, CANP_MAX_PAYLOAD), CANP_OK);
    EXPECT_INT_EQ(vbus_count(), expect_frame_count(CANP_MAX_PAYLOAD));
}

static void multi_first_frame_layout(void)
{
    /* 验证首帧:data[0..1]=CRC(lo/hi), data[2..6]=前5B data, data[7]=tail */
    canp_t can; setup(&can);
    uint8_t d[20]; uint32_t i;
    uint16_t crc;
    const vframe_t *f0;
    for (i = 0; i < 20; ++i) d[i] = (uint8_t)(i * 3);
    crc = ti_crc16(d, 20);
    canp_send_broadcast(&can, 4, 0x200, d, 20);

    f0 = vbus_frame(0);
    EXPECT_UINT_EQ(f0->dlc, 8);
    EXPECT_UINT_EQ(f0->data[0], (uint8_t)(crc & 0xFF));
    EXPECT_UINT_EQ(f0->data[1], (uint8_t)((crc >> 8) & 0xFF));
    EXPECT_MEM_EQ(&f0->data[2], d, 5);     /* 前 5B */
    EXPECT_UINT_EQ(f0->data[7], TI_TAIL_SOT);   /* SOT=1,EOT=0,toggle=0,TID=0 */
}

static void multi_toggle_sequence(void)
{
    /* 验证 toggle 翻转:首帧 toggle=0,中间帧 1,0,1,... */
    canp_t can; setup(&can);
    uint8_t d[40]; uint32_t i;
    const vframe_t *f;
    uint8_t expect_toggle[] = {0, 1, 0, 1, 0, 1};  /* 6 帧 */
    canp_send_broadcast(&can, 4, 0x200, d, 40);
    for (i = 0; i < 6; ++i) {
        f = vbus_frame((int)i);
        {
            uint8_t t = f->data[f->dlc - 1];
            uint8_t got_toggle = (t & TI_TAIL_TOGGLE) ? 1 : 0;
            EXPECT_UINT_EQ(got_toggle, expect_toggle[i]);
        }
    }
}

static void multi_tid_same(void)
{
    /* 所有帧 TID 相同 */
    canp_t can; setup(&can);
    uint8_t d[20]; uint32_t i;
    uint8_t first_tid;
    canp_send_broadcast(&can, 4, 0x200, d, 20);
    first_tid = vbus_frame(0)->data[7] & TI_TAIL_TID_MASK;
    for (i = 0; i < (uint32_t)vbus_count(); ++i) {
        const vframe_t *f = vbus_frame((int)i);
        uint8_t tid = f->data[f->dlc - 1] & TI_TAIL_TID_MASK;
        EXPECT_UINT_EQ(tid, first_tid);
    }
}

static void multi_last_frame_eot(void)
{
    /* 末帧 EOT=1 */
    canp_t can; setup(&can);
    uint8_t d[20]; uint32_t i;
    const vframe_t *f_last;
    for (i = 0; i < 20; ++i) d[i] = (uint8_t)i;
    canp_send_broadcast(&can, 4, 0x200, d, 20);
    f_last = vbus_frame(vbus_count() - 1);
    EXPECT_TRUE((f_last->data[f_last->dlc - 1] & TI_TAIL_EOT) != 0);
    /* 非末帧 EOT=0 */
    {
        const vframe_t *f0 = vbus_frame(0);
        EXPECT_TRUE((f0->data[7] & TI_TAIL_EOT) == 0);
    }
}

void group_tx_multi_runner(void)
{
    GROUP_BEGIN("G6 多帧分段");
    RUN(multi_8_bytes);
    RUN(multi_12_bytes);
    RUN(multi_13_bytes);
    RUN(multi_40_bytes);
    RUN(multi_256_bytes_max);
    RUN(multi_first_frame_layout);
    RUN(multi_toggle_sequence);
    RUN(multi_tid_same);
    RUN(multi_last_frame_eot);
}
