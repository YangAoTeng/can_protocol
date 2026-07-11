/**
 * @file    test_poll_timeout.c
 * @brief   G14 — 超时检测与会话老化(含 tick 32位回绕)
 */

#include "test_harness.h"
#include "test_fixture.h"
#include <string.h>

static int g_resp_hit;
static int g_resp_status;

static void on_resp(const canp_service_meta_t *m, const uint8_t *p,
                    uint32_t l, canp_status_t s, void *u)
{ (void)m;(void)p;(void)l;(void)u; g_resp_hit = 1; g_resp_status = (int)s; }

static void setup(canp_t *cli)
{
    vbus_reset(); g_mock_tick = 0; g_resp_hit = 0; g_resp_status = -1;
    make_can(cli, 10, 0);
}

static void svc_timeout_boundary(void)
{
    /* timeout=100:advance(99) 不触发,advance(100) 触发 */
    canp_t cli; setup(&cli);
    uint8_t req[2] = {1, 2};
    canp_send_service_request(&cli, 4, 0x40, 20, req, 2, on_resp, NULL, 100);
    vbus_reset();   /* 清发送帧 */

    mock_tick_advance(99);
    canp_poll(&cli);
    EXPECT_FALSE(g_resp_hit);

    mock_tick_advance(1);   /* 累计 100 */
    canp_poll(&cli);
    EXPECT_TRUE(g_resp_hit);
    EXPECT_INT_EQ(g_resp_status, CANP_STATUS_TIMEOUT);
}

static int g_bc_hit;
static void on_bc_hit(const canp_broadcast_meta_t *m, const uint8_t *p,
                      uint32_t l, void *u)
{ (void)m;(void)p;(void)l;(void)u; g_bc_hit++; }

static void session_aging_boundary(void)
{
    /* 多帧会话间隙超时边界:TIMEOUT_MS-1 不清,TIMEOUT_MS 清 */
    canp_t tx, rx;
    vbus_reset(); g_mock_tick = 0; g_bc_hit = 0;
    make_can(&tx, 10, 0);
    make_can(&rx, 20, 0);
    {
        uint8_t d[40]; uint32_t i;
        for (i = 0; i < 40; ++i) d[i] = (uint8_t)i;
        canp_subscribe_broadcast(&rx, 0x200, on_bc_hit, NULL);
        canp_send_broadcast(&tx, 4, 0x200, d, 40);
        /* 仅交付首帧 */
        {
            int skip[] = {1,2,3,4,5};
            vbus_deliver_with_drops(&rx, skip, 5);
        }
        EXPECT_INT_EQ(g_bc_hit, 0);   /* 未完成,无回调 */
        /* 推进到 TIMEOUT-1:会话仍在 */
        mock_tick_advance(CANP_RX_SESSION_TIMEOUT_MS - 1);
        canp_poll(&rx);
        /* 推进到 TIMEOUT:会话被清除 */
        mock_tick_advance(1);
        canp_poll(&rx);
        /* 会话清除后再投递剩余帧,因 toggle 失序不会触发回调 */
        vbus_deliver(&rx);
        EXPECT_INT_EQ(g_bc_hit, 0);
    }
    EXPECT_TRUE(1);   /* 不崩溃即通过 */
}

static void tick_wraparound(void)
{
    /* tick 32位回绕:send_ms 接近 0xFFFFFFFF,now 回绕到小值,仍正确判超时 */
    canp_t cli; setup(&cli);
    uint8_t req[2] = {1, 2};
    mock_tick_set(0xFFFFFFF0u);   /* 接近回绕点 */
    canp_send_service_request(&cli, 4, 0x40, 20, req, 2, on_resp, NULL, 100);
    vbus_reset();

    /* 推进 100ms,跨越 32位边界 */
    mock_tick_set(0xFFFFFFF0u + 100);   /* = 0x100000054 截断为 0x54 */
    canp_poll(&cli);
    EXPECT_TRUE(g_resp_hit);
    EXPECT_INT_EQ(g_resp_status, CANP_STATUS_TIMEOUT);
}

static void poll_empty_no_crash(void)
{
    /* 空表 poll 不崩溃 */
    canp_t cli; setup(&cli);
    canp_poll(&cli);
    canp_poll(&cli);
    EXPECT_TRUE(1);
}

static void poll_null_no_crash(void)
{
    canp_poll(NULL);
    EXPECT_TRUE(1);
}

void group_poll_timeout_runner(void)
{
    GROUP_BEGIN("G14 超时与老化");
    RUN(svc_timeout_boundary);
    RUN(session_aging_boundary);
    RUN(tick_wraparound);
    RUN(poll_empty_no_crash);
    RUN(poll_null_no_crash);
}
