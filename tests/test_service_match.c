/**
 * @file    test_service_match.c
 * @brief   G11 — 服务请求/响应配对、超时、取消
 */

#include "test_harness.h"
#include "test_fixture.h"
#include <string.h>

static int g_resp_hit;
static int g_resp_status;
static uint32_t g_resp_len;

static void on_resp(const canp_service_meta_t *meta,
                    const uint8_t *payload, uint32_t len,
                    canp_status_t status, void *user)
{
    (void)meta; (void)payload; (void)user;
    g_resp_hit = 1;
    g_resp_status = (int)status;
    g_resp_len = len;
}

static void setup(canp_t *cli, canp_t *srv)
{
    vbus_reset();
    g_mock_tick = 0;
    g_resp_hit = 0; g_resp_status = -1; g_resp_len = 0;
    make_can(cli, 10, 0);
    make_can(srv, 20, 0);
}

static void svc_match_ok(void)
{
    canp_t cli, srv; setup(&cli, &srv);
    uint8_t req[2] = {1, 2};
    uint8_t resp[3] = {0xA, 0xB, 0xC};
    canp_req_token_t tok;

    tok = canp_send_service_request(&cli, 4, 0x40, 20, req, 2, on_resp, NULL, 500);
    EXPECT_TRUE(tok >= 0);
    vbus_deliver(&srv);    /* 请求送达 srv */
    canp_send_service_response(&srv, 4, 0x40, 10, resp, 3);
    vbus_deliver(&cli);    /* 响应送达 cli */
    EXPECT_TRUE(g_resp_hit);
    EXPECT_INT_EQ(g_resp_status, CANP_STATUS_OK);
    EXPECT_UINT_EQ(g_resp_len, 3);
}

static void svc_match_no_pending_ignored(void)
{
    /* 未发请求,收到响应应被忽略 */
    canp_t cli, srv; setup(&cli, &srv);
    uint8_t resp[2] = {1, 2};
    canp_send_service_response(&srv, 4, 0x40, 10, resp, 2);
    vbus_deliver(&cli);
    EXPECT_FALSE(g_resp_hit);
}

static void svc_match_wrong_dst_ignored(void)
{
    /* 响应发往别的节点 → cli 忽略(rx_feed 中 dst 检查) */
    canp_t cli, srv; setup(&cli, &srv);
    uint8_t req[2] = {1, 2};
    canp_send_service_request(&cli, 4, 0x40, 20, req, 2, on_resp, NULL, 500);
    vbus_deliver(&srv);
    /* srv 故意回响应给错误节点 30 */
    {
        uint8_t resp[2] = {1, 2};
        canp_send_service_response(&srv, 4, 0x40, 30, resp, 2);
        vbus_deliver(&cli);
    }
    EXPECT_FALSE(g_resp_hit);
}

static void svc_timeout(void)
{
    canp_t cli, srv; setup(&cli, &srv);
    uint8_t req[2] = {1, 2};
    canp_send_service_request(&cli, 4, 0x40, 20, req, 2, on_resp, NULL, 100);
    vbus_deliver(&srv);    /* srv 不回 */

    mock_tick_advance(99);
    canp_poll(&cli);
    EXPECT_FALSE(g_resp_hit);   /* 未到超时 */

    mock_tick_advance(2);       /* 累计 101 > 100 */
    canp_poll(&cli);
    EXPECT_TRUE(g_resp_hit);
    EXPECT_INT_EQ(g_resp_status, CANP_STATUS_TIMEOUT);
}

static void svc_cancel_no_callback(void)
{
    canp_t cli, srv; setup(&cli, &srv);
    uint8_t req[2] = {1, 2};
    canp_req_token_t tok;
    tok = canp_send_service_request(&cli, 4, 0x40, 20, req, 2, on_resp, NULL, 100);
    vbus_deliver(&srv);
    canp_cancel_request(&cli, tok);
    mock_tick_advance(200);
    canp_poll(&cli);
    EXPECT_FALSE(g_resp_hit);   /* 取消后不触发超时 */
}

static void svc_token_invalid_out_of_range(void)
{
    canp_t cli; vbus_reset(); make_can(&cli, 10, 0);
    EXPECT_INT_EQ(canp_cancel_request(&cli, -1), CANP_ERR_PARAM);
    EXPECT_INT_EQ(canp_cancel_request(&cli, CANP_SVC_PENDING_SLOTS), CANP_ERR_PARAM);
    EXPECT_INT_EQ(canp_cancel_request(NULL, 0), CANP_ERR_PARAM);
}

static void svc_pending_table_full(void)
{
    /* 占满 pending 槽,再发请求(带响应回调)应返回无效 token */
    canp_t cli; vbus_reset(); g_mock_tick = 0; make_can(&cli, 10, 0);
    {
        uint8_t req[2] = {1, 2};
        uint32_t i;
        canp_req_token_t tok;
        for (i = 0; i < CANP_SVC_PENDING_SLOTS; ++i) {
            tok = canp_send_service_request(&cli, 4, (uint8_t)(0x40 + i), 20,
                                            req, 2, on_resp, NULL, 500);
            vbus_reset();   /* 清掉发送帧,避免总线堆积 */
            EXPECT_TRUE(tok >= 0);
        }
        /* 再发 → pending 表满 */
        tok = canp_send_service_request(&cli, 4, 0x70, 20, req, 2, on_resp, NULL, 500);
        EXPECT_INT_EQ(tok, CANP_TOKEN_INVALID);
    }
}

void group_service_match_runner(void)
{
    GROUP_BEGIN("G11 服务匹配");
    RUN(svc_match_ok);
    RUN(svc_match_no_pending_ignored);
    RUN(svc_match_wrong_dst_ignored);
    RUN(svc_timeout);
    RUN(svc_cancel_no_callback);
    RUN(svc_token_invalid_out_of_range);
    RUN(svc_pending_table_full);
}
