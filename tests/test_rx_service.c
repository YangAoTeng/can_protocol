/**
 * @file    test_rx_service.c
 * @brief   G10 — 服务消息接收(请求 + 响应多帧)
 */

#include "test_harness.h"
#include "test_fixture.h"
#include <string.h>

static uint8_t  g_req_buf[CANP_MAX_PAYLOAD];
static uint32_t g_req_len;
static int      g_req_hit;
static uint8_t  g_req_src;

static uint8_t  g_resp_buf[CANP_MAX_PAYLOAD];
static uint32_t g_resp_len;
static int      g_resp_hit;
static int      g_resp_status;

static void on_svc_req(const canp_service_meta_t *meta,
                       const uint8_t *payload, uint32_t len, void *user)
{
    (void)user;
    g_req_hit = 1;
    g_req_src = meta->src_node;
    g_req_len = len;
    memcpy(g_req_buf, payload, len);
}

static void on_svc_resp(const canp_service_meta_t *meta,
                        const uint8_t *payload, uint32_t len,
                        canp_status_t status, void *user)
{
    (void)meta; (void)user;
    g_resp_hit = 1;
    g_resp_status = (int)status;
    g_resp_len = len;
    if (payload && len) memcpy(g_resp_buf, payload, len);
}

static void setup_all(canp_t *tx, canp_t *rx)
{
    vbus_reset();
    g_mock_tick = 0;
    g_req_hit = g_resp_hit = 0;
    g_req_len = g_resp_len = 0;
    make_can(tx, 10, 0);
    make_can(rx, 20, 0);
}

static void svc_request_to_self(void)
{
    /* 节点10 向节点20 发服务请求,节点20 收到 */
    canp_t tx, rx; setup_all(&tx, &rx);
    uint8_t req[2] = {0xAA, 0x55};
    canp_subscribe_service(&rx, 0x40, on_svc_req, NULL);
    /* 发请求(不等待响应) */
    canp_send_service_request(&tx, 4, 0x40, 20, req, 2, NULL, NULL, 0);
    vbus_deliver(&rx);
    EXPECT_TRUE(g_req_hit);
    EXPECT_UINT_EQ(g_req_src, 10);
    EXPECT_UINT_EQ(g_req_len, 2);
    EXPECT_MEM_EQ(g_req_buf, req, 2);
}

static void svc_request_to_other_ignored(void)
{
    /* 请求发往节点 30,但 rx 是节点 20 → 忽略 */
    canp_t tx, rx; setup_all(&tx, &rx);
    uint8_t req[2] = {1, 2};
    canp_subscribe_service(&rx, 0x40, on_svc_req, NULL);
    canp_send_service_request(&tx, 4, 0x40, 30, req, 2, NULL, NULL, 0);
    vbus_deliver(&rx);
    EXPECT_FALSE(g_req_hit);
}

static void svc_request_multi_frame(void)
{
    /* 多帧服务请求重组后触发回调 */
    canp_t tx, rx; setup_all(&tx, &rx);
    uint8_t req[30]; uint32_t i;
    for (i = 0; i < 30; ++i) req[i] = (uint8_t)(i + 1);
    canp_subscribe_service(&rx, 0x40, on_svc_req, NULL);
    canp_send_service_request(&tx, 4, 0x40, 20, req, 30, NULL, NULL, 0);
    vbus_deliver(&rx);
    EXPECT_TRUE(g_req_hit);
    EXPECT_UINT_EQ(g_req_len, 30);
    EXPECT_MEM_EQ(g_req_buf, req, 30);
}

static void svc_response_multi_frame_match(void)
{
    /* 节点10 发请求(带响应回调) → 节点20 回多帧响应 → 节点10 收到 */
    canp_t tx, rx; setup_all(&tx, &rx);
    uint8_t req[2] = {1, 2};
    uint8_t resp[20]; uint32_t i;
    for (i = 0; i < 20; ++i) resp[i] = (uint8_t)(0x80 + i);

    /* tx(节点10) 发请求,登记响应回调 */
    canp_send_service_request(&tx, 4, 0x40, 20, req, 2, on_svc_resp, NULL, 500);
    /* 请求送达 rx(节点20) */
    vbus_deliver(&rx);

    /* rx(节点20) 回响应(多帧) */
    canp_send_service_response(&rx, 4, 0x40, 10, resp, 20);
    /* 响应送达 tx(节点10) */
    vbus_deliver(&tx);

    EXPECT_TRUE(g_resp_hit);
    EXPECT_INT_EQ(g_resp_status, CANP_STATUS_OK);
    EXPECT_UINT_EQ(g_resp_len, 20);
    EXPECT_MEM_EQ(g_resp_buf, resp, 20);
}

void group_rx_service_runner(void)
{
    GROUP_BEGIN("G10 服务接收");
    RUN(svc_request_to_self);
    RUN(svc_request_to_other_ignored);
    RUN(svc_request_multi_frame);
    RUN(svc_response_multi_frame_match);
}
