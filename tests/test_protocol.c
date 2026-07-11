/**
 * @file    test_protocol.c
 * @brief   [DEPRECATED] 早期单文件自测 —— 已被多文件测试套件取代
 *
 * @deprecated 本文件为最初的单文件自测,已被新的分组测试套件取代:
 *             test_harness / test_fixture / test_*.c + main.c
 *             新套件覆盖更全面(115 用例)。请勿将本文件加入新编译命令,
 *             否则会因重复定义 can_protocol.c 符号导致链接错误。
 *
 * 如需单独运行旧测试:
 *   gcc can_protocol.c tests/test_protocol.c -o test_old && ./test_old
 */

#include <stdio.h>
#include <string.h>
#include "../can_protocol.h"

/* ===================== 测试虚拟总线 ===================== */

#define VBUS_MAX_FRAMES  64
typedef struct {
    uint32_t can_id;
    uint8_t  dlc;
    uint8_t  data[8];
} vframe_t;

static vframe_t g_frames[VBUS_MAX_FRAMES];
static int      g_frame_cnt;
static uint32_t g_tick_ms;

/* 捕获发送方(hw_send):记录帧到虚拟总线 */
static canp_t *g_tx_can;
static canp_t *g_rx_can;

static int test_hw_send(uint32_t can_id, uint8_t ide,
                        const uint8_t *data, uint8_t dlc, void *user)
{
    (void)ide; (void)user;
    if (g_frame_cnt >= VBUS_MAX_FRAMES) return -1;
    g_frames[g_frame_cnt].can_id = can_id;
    g_frames[g_frame_cnt].dlc    = dlc;
    memcpy(g_frames[g_frame_cnt].data, data, dlc);
    g_frame_cnt++;
    return 0;
}

static uint32_t test_now_ms(void *user) { (void)user; return g_tick_ms; }

/* ===================== 测试用例辅助 ===================== */

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; printf("  [FAIL] %s\n", msg); } \
} while (0)

/* 把虚拟总线上的帧逐个喂给接收方 */
static void vbus_deliver(void)
{
    int i;
    for (i = 0; i < g_frame_cnt; ++i) {
        canp_rx_feed(g_rx_can, g_frames[i].can_id, g_frames[i].data, g_frames[i].dlc);
    }
    g_frame_cnt = 0;
}

/* ===================== 回调记录 ===================== */

static uint8_t  g_recv_buf[CANP_MAX_PAYLOAD];
static uint32_t g_recv_len;
static int      g_recv_hit;
static uint16_t g_recv_type;
static uint8_t  g_recv_src;

static void on_bc(const canp_broadcast_meta_t *meta,
                  const uint8_t *payload, uint32_t len, void *user)
{
    (void)user;
    g_recv_hit = 1;
    g_recv_type = meta->msg_type_id;
    g_recv_src = meta->src_node;
    g_recv_len = len;
    memcpy(g_recv_buf, payload, len);
}

static int g_svc_req_hit;
static uint8_t g_svc_req_buf[8];
static uint32_t g_svc_req_len;
static void on_svc_req(const canp_service_meta_t *meta,
                       const uint8_t *payload, uint32_t len, void *user)
{
    (void)meta; (void)user;
    g_svc_req_hit = 1;
    g_svc_req_len = len;
    memcpy(g_svc_req_buf, payload, len);
}

static int g_svc_resp_hit;
static canp_status_t g_svc_resp_status;
static uint32_t g_svc_resp_len;
static void on_svc_resp(const canp_service_meta_t *meta,
                        const uint8_t *payload, uint32_t len,
                        canp_status_t status, void *user)
{
    (void)meta; (void)user;
    g_svc_resp_hit = 1;
    g_svc_resp_status = status;
    g_svc_resp_len = len;
    if (status == CANP_STATUS_OK && payload && len <= CANP_MAX_PAYLOAD) {
        memcpy(g_recv_buf, payload, len);
    }
}

/* ===================== 测试用例 ===================== */

static void test_id_encode(void)
{
    printf("[test] ID 编解码\n");
    /* service=0 标志位:广播 */
    CHECK(canp_id_is_service(0x10000000u) == 0, "broadcast service flag");
    CHECK(canp_id_is_service(0x10000080u) == 1, "service flag set");
}

static void test_single_frame(void)
{
    canp_t tx, rx;
    canp_config_t cfg = { .hw_send = test_hw_send, .hw_now_ms = test_now_ms,
                          .hw_lock = 0, .hw_unlock = 0, .node_id = 10 };
    int rc;
    uint8_t data[4] = {0xDE, 0xAD, 0xBE, 0xEF};

    printf("[test] 单帧广播\n");
    g_frame_cnt = 0; g_tick_ms = 0;
    g_recv_hit = 0;
    canp_init(&tx, &cfg);
    canp_init(&rx, &cfg);
    rx.cfg.node_id = 20;
    g_tx_can = &tx; g_rx_can = &rx;

    canp_subscribe_broadcast(&rx, 0x0100u, on_bc, NULL);

    rc = canp_send_broadcast(&tx, CANP_PRIORITY_DEFAULT, 0x0100u, data, 4);
    CHECK(rc == CANP_OK, "send_broadcast rc");
    CHECK(g_frame_cnt == 1, "single frame count");

    vbus_deliver();
    CHECK(g_recv_hit == 1, "bc callback hit");
    CHECK(g_recv_type == 0x0100u, "bc type id");
    CHECK(g_recv_src == 10, "bc src node");
    CHECK(g_recv_len == 4, "bc len");
    CHECK(memcmp(g_recv_buf, data, 4) == 0, "bc data match");
}

static void test_multi_frame(void)
{
    canp_t tx, rx;
    canp_config_t cfg = { .hw_send = test_hw_send, .hw_now_ms = test_now_ms,
                          .hw_lock = 0, .hw_unlock = 0, .node_id = 10 };
    uint8_t big[40];
    uint32_t i;
    int rc;

    printf("[test] 多帧广播分段/重组\n");
    g_frame_cnt = 0; g_tick_ms = 0; g_recv_hit = 0;
    for (i = 0; i < sizeof(big); ++i) big[i] = (uint8_t)(i + 1);

    canp_init(&tx, &cfg);
    canp_init(&rx, &cfg);
    rx.cfg.node_id = 20;
    g_tx_can = &tx; g_rx_can = &rx;
    canp_subscribe_broadcast(&rx, 0x0200u, on_bc, NULL);

    rc = canp_send_broadcast(&tx, CANP_PRIORITY_DEFAULT, 0x0200u, big, sizeof(big));
    CHECK(rc == CANP_OK, "multi send rc");
    /* 40B: 首帧5 + 中间7*5=35 → 总 5+35=40, 即首帧+5中帧+末帧?
       实际:首帧 5B,剩余 35B → 5 个 7B 中间帧=35,末帧 0? 不,
       35/7=5 整除 → 第5帧恰好为末帧。总帧数 = 1(首) + 5(含末) = 6 */
    CHECK(g_frame_cnt == 6, "multi frame count (expected 6)");

    vbus_deliver();
    CHECK(g_recv_hit == 1, "multi bc hit");
    CHECK(g_recv_len == 40, "multi bc len");
    CHECK(memcmp(g_recv_buf, big, 40) == 0, "multi bc data match");
}

static void test_crc_corruption(void)
{
    canp_t tx, rx;
    canp_config_t cfg = { .hw_send = test_hw_send, .hw_now_ms = test_now_ms,
                          .hw_lock = 0, .hw_unlock = 0, .node_id = 10 };
    uint8_t big[20];
    uint32_t i;

    printf("[test] 多帧 CRC 校验(篡改末帧数据)\n");
    g_frame_cnt = 0; g_tick_ms = 0; g_recv_hit = 0;
    for (i = 0; i < sizeof(big); ++i) big[i] = (uint8_t)i;

    canp_init(&tx, &cfg);
    canp_init(&rx, &cfg);
    rx.cfg.node_id = 20;
    g_tx_can = &tx; g_rx_can = &rx;
    canp_subscribe_broadcast(&rx, 0x0300u, on_bc, NULL);

    canp_send_broadcast(&tx, CANP_PRIORITY_DEFAULT, 0x0300u, big, sizeof(big));
    /* 篡改最后一帧的数据字节(非 tail),破坏 CRC */
    g_frames[g_frame_cnt - 1].data[0] ^= 0xFF;
    vbus_deliver();
    CHECK(g_recv_hit == 0, "crc corruption rejected");
}

static void test_service_request_response(void)
{
    canp_t cli, srv;
    canp_config_t cfg = { .hw_send = test_hw_send, .hw_now_ms = test_now_ms,
                          .hw_lock = 0, .hw_unlock = 0, .node_id = 10 };
    canp_req_token_t tok;
    uint8_t req[2] = {0x11, 0x22};

    printf("[test] 服务请求/响应\n");
    g_frame_cnt = 0; g_tick_ms = 0;
    g_svc_req_hit = 0; g_svc_resp_hit = 0;

    canp_init(&cli, &cfg);
    canp_init(&srv, &cfg);
    srv.cfg.node_id = 20;
    cli.cfg.node_id = 10;
    g_tx_can = &cli; g_rx_can = &srv;

    /* srv 订阅服务 0x40 */
    canp_subscribe_service(&srv, 0x40u, on_svc_req, NULL);

    /* cli 向 srv(节点20)发起请求,登记响应回调 */
    tok = canp_send_service_request(&cli, CANP_PRIORITY_DEFAULT, 0x40u, 20u,
                                    req, 2, on_svc_resp, NULL, 500u);
    CHECK(tok >= 0, "request token valid");

    /* 把请求帧送到 srv */
    g_rx_can = &srv;
    vbus_deliver();
    CHECK(g_svc_req_hit == 1, "service request delivered");
    CHECK(g_svc_req_len == 2, "service request len");
    CHECK(memcmp(g_svc_req_buf, req, 2) == 0, "service request data");

    /* srv 回复响应 */
    {
        uint8_t resp[3] = {0xAA, 0xBB, 0xCC};
        g_tx_can = &srv;
        g_rx_can = &cli;
        canp_send_service_response(&srv, CANP_PRIORITY_DEFAULT, 0x40u, 10u,
                                   resp, 3);
        vbus_deliver();
    }
    CHECK(g_svc_resp_hit == 1, "response hit");
    CHECK(g_svc_resp_status == CANP_STATUS_OK, "response status OK");
    CHECK(g_svc_resp_len == 3, "response len");
}

static void test_service_timeout(void)
{
    canp_t cli, srv;
    canp_config_t cfg = { .hw_send = test_hw_send, .hw_now_ms = test_now_ms,
                          .hw_lock = 0, .hw_unlock = 0, .node_id = 10 };
    canp_req_token_t tok;

    printf("[test] 服务请求超时\n");
    g_frame_cnt = 0; g_tick_ms = 0; g_svc_resp_hit = 0;

    canp_init(&cli, &cfg);
    canp_init(&srv, &cfg);
    srv.cfg.node_id = 20; cli.cfg.node_id = 10;

    /* 发起请求但 srv 不回复,等待超时 */
    g_tx_can = &cli;
    tok = canp_send_service_request(&cli, CANP_PRIORITY_DEFAULT, 0x50u, 20u,
                                    (uint8_t*)"hi", 2, on_svc_resp, NULL, 100u);
    CHECK(tok >= 0, "timeout test token");
    g_frame_cnt = 0;

    /* 时间未到 */
    g_tick_ms = 50;
    canp_poll(&cli);
    CHECK(g_svc_resp_hit == 0, "no timeout before deadline");

    /* 时间到 */
    g_tick_ms = 150;
    canp_poll(&cli);
    CHECK(g_svc_resp_hit == 1, "timeout callback fired");
    CHECK(g_svc_resp_status == CANP_STATUS_TIMEOUT, "status TIMEOUT");
}

/* ===================== main ===================== */

int main(void)
{
    printf("===== can_protocol 自测 =====\n");
    test_id_encode();
    test_single_frame();
    test_multi_frame();
    test_crc_corruption();
    test_service_request_response();
    test_service_timeout();
    printf("\n===== 结果: %d 通过, %d 失败 =====\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
