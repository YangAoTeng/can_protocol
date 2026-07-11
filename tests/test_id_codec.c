/**
 * @file    test_id_codec.c
 * @brief   G2 — 29-bit CAN ID 编解码白盒测试
 *
 * 广播 ID 字段:[28:24]Priority | [23:8]MsgTypeID | [7]=0 | [6:0]SrcNode
 * 服务 ID 字段:[28:24]Priority | [23:16]SvcTypeID | [15]Req | [14:8]Dst | [7]=1 | [6:0]Src
 */

#include "test_harness.h"
#include "test_internals.h"
#include "../can_protocol.h"

/* 辅助:从 ID 反解各字段(独立于协议实现,便于交叉验证) */
#define BC_PRIORITY(id) (((id) >> 24) & 0x1Fu)
#define BC_MSGTYPE(id)  (((id) >> 8)  & 0xFFFFu)
#define BC_SRC(id)      ((id) & 0x7Fu)

#define SV_PRIORITY(id) (((id) >> 24) & 0x1Fu)
#define SV_SVCTYPE(id)  (((id) >> 16) & 0xFFu)
#define SV_REQ(id)      (((id) >> 15) & 1u)
#define SV_DST(id)      (((id) >> 8)  & 0x7Fu)
#define SV_SRC(id)      ((id) & 0x7Fu)

/* ---- 广播 ID ---- */

static void bc_id_default(void)
{
    uint32_t id = ti_encode_broadcast_id(4, 0x0100, 10);
    EXPECT_UINT_EQ(BC_PRIORITY(id), 4);
    EXPECT_UINT_EQ(BC_MSGTYPE(id), 0x0100);
    EXPECT_UINT_EQ(BC_SRC(id), 10);
    EXPECT_TRUE(canp_id_is_service(id) == 0);
}

static void bc_id_priority_edges(void)
{
    EXPECT_UINT_EQ(BC_PRIORITY(ti_encode_broadcast_id(0, 0, 1)), 0);
    EXPECT_UINT_EQ(BC_PRIORITY(ti_encode_broadcast_id(31, 0, 1)), 31);
}

static void bc_id_msgtype_edges(void)
{
    EXPECT_UINT_EQ(BC_MSGTYPE(ti_encode_broadcast_id(0, 0, 1)), 0);
    EXPECT_UINT_EQ(BC_MSGTYPE(ti_encode_broadcast_id(0, 0xFFFF, 1)), 0xFFFF);
    EXPECT_UINT_EQ(BC_MSGTYPE(ti_encode_broadcast_id(0, 0x8000, 1)), 0x8000);
}

static void bc_id_src_edges(void)
{
    EXPECT_UINT_EQ(BC_SRC(ti_encode_broadcast_id(0, 0, 1)), 1);
    EXPECT_UINT_EQ(BC_SRC(ti_encode_broadcast_id(0, 0, 127)), 127);
    EXPECT_UINT_EQ(BC_SRC(ti_encode_broadcast_id(0, 0, 0)), 0);   /* 匿名 */
}

static void bc_id_service_flag_zero(void)
{
    uint32_t id = ti_encode_broadcast_id(31, 0xFFFF, 127);
    EXPECT_TRUE(canp_id_is_service(id) == 0);
    /* bit7 必须为 0 */
    EXPECT_TRUE((id & (1u << 7)) == 0);
}

/* ---- 服务 ID ---- */

static void sv_id_request(void)
{
    uint32_t id = ti_encode_service_id(4, 0x40, 1, 20, 10);
    EXPECT_UINT_EQ(SV_PRIORITY(id), 4);
    EXPECT_UINT_EQ(SV_SVCTYPE(id), 0x40);
    EXPECT_UINT_EQ(SV_REQ(id), 1);     /* 请求 */
    EXPECT_UINT_EQ(SV_DST(id), 20);
    EXPECT_UINT_EQ(SV_SRC(id), 10);
    EXPECT_TRUE(canp_id_is_service(id) == 1);
}

static void sv_id_response(void)
{
    uint32_t id = ti_encode_service_id(4, 0x40, 0, 10, 20);
    EXPECT_UINT_EQ(SV_REQ(id), 0);     /* 响应 */
    EXPECT_UINT_EQ(SV_DST(id), 10);
    EXPECT_UINT_EQ(SV_SRC(id), 20);
}

static void sv_id_flag_one(void)
{
    uint32_t id = ti_encode_service_id(0, 1, 1, 1, 1);
    EXPECT_TRUE((id & (1u << 7)) != 0);   /* service 位必须为 1 */
    EXPECT_TRUE(canp_id_is_service(id) == 1);
}

static void sv_id_edges(void)
{
    uint32_t id = ti_encode_service_id(31, 0xFF, 1, 127, 127);
    EXPECT_UINT_EQ(SV_PRIORITY(id), 31);
    EXPECT_UINT_EQ(SV_SVCTYPE(id), 0xFF);
    EXPECT_UINT_EQ(SV_DST(id), 127);
    EXPECT_UINT_EQ(SV_SRC(id), 127);
}

/* ---- is_service 边界 ---- */

static void is_service_boundary(void)
{
    EXPECT_TRUE(canp_id_is_service(0x00000000u) == 0);   /* bit7=0 */
    EXPECT_TRUE(canp_id_is_service(0x00000080u) == 1);   /* 仅 bit7=1 */
    EXPECT_TRUE(canp_id_is_service(0x1FFFFFFFu) == 1);
    EXPECT_TRUE(canp_id_is_service(0x1FFFFF7Fu) == 0);   /* bit7=0:0x7F=01111111 */
}

void group_id_codec_runner(void)
{
    GROUP_BEGIN("G2 ID 编解码");
    RUN(bc_id_default);
    RUN(bc_id_priority_edges);
    RUN(bc_id_msgtype_edges);
    RUN(bc_id_src_edges);
    RUN(bc_id_service_flag_zero);
    RUN(sv_id_request);
    RUN(sv_id_response);
    RUN(sv_id_flag_one);
    RUN(sv_id_edges);
    RUN(is_service_boundary);
}
