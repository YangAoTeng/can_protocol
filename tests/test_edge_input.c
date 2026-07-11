/**
 * @file    test_edge_input.c
 * @brief   G17 — 异常/边界输入(不崩溃,返回正确错误码)
 */

#include "test_harness.h"
#include "test_fixture.h"
#include <string.h>

static void rx_feed_dlc_zero(void)
{
    canp_t can;
    uint8_t d[1] = {0};
    vbus_reset(); make_can(&can, 10, 0);
    EXPECT_INT_EQ(canp_rx_feed(&can, 0x10000000u, d, 0), CANP_ERR_PARAM);
}

static void rx_feed_dlc_too_big(void)
{
    canp_t can;
    uint8_t d[9] = {0};
    vbus_reset(); make_can(&can, 10, 0);
    EXPECT_INT_EQ(canp_rx_feed(&can, 0x10000000u, d, 9), CANP_ERR_PARAM);
}

static void rx_feed_null_data(void)
{
    canp_t can;
    vbus_reset(); make_can(&can, 10, 0);
    EXPECT_INT_EQ(canp_rx_feed(&can, 0x10000000u, NULL, 1), CANP_ERR_PARAM);
}

static void rx_feed_null_handle(void)
{
    uint8_t d[1] = {0};
    EXPECT_INT_EQ(canp_rx_feed(NULL, 0x10000000u, d, 1), CANP_ERR_PARAM);
}

static void rx_feed_not_initialized(void)
{
    canp_t can;
    uint8_t d[1] = {0};
    memset(&can, 0, sizeof(can));
    EXPECT_INT_EQ(canp_rx_feed(&can, 0x10000000u, d, 1), CANP_ERR_PARAM);
}

static void send_too_big_payload(void)
{
    canp_t can;
    uint8_t buf[CANP_MAX_PAYLOAD + 1];
    vbus_reset(); make_can(&can, 10, 0);
    EXPECT_INT_EQ(canp_send_broadcast(&can, 4, 0x100, buf, CANP_MAX_PAYLOAD + 1),
                  CANP_ERR_TOO_BIG);
    EXPECT_INT_EQ(canp_send_service_response(&can, 4, 0x40, 20, buf, CANP_MAX_PAYLOAD + 1),
                  CANP_ERR_TOO_BIG);
}

static void send_request_too_big(void)
{
    canp_t can;
    uint8_t buf[CANP_MAX_PAYLOAD + 1];
    vbus_reset(); make_can(&can, 10, 0);
    EXPECT_INT_EQ(canp_send_service_request(&can, 4, 0x40, 20,
                                            buf, CANP_MAX_PAYLOAD + 1,
                                            NULL, NULL, 100),
                  CANP_TOKEN_INVALID);
}

static void send_null_handle_all(void)
{
    uint8_t d = 1;
    EXPECT_INT_EQ(canp_send_broadcast(NULL, 4, 0x100, &d, 1), CANP_ERR_PARAM);
    EXPECT_INT_EQ(canp_send_service_response(NULL, 4, 0x40, 20, &d, 1), CANP_ERR_PARAM);
    EXPECT_INT_EQ(canp_send_service_request(NULL, 4, 0x40, 20, &d, 1,
                                            NULL, NULL, 100),
                  CANP_TOKEN_INVALID);
    EXPECT_INT_EQ(canp_set_node_id(NULL, 5), CANP_ERR_PARAM);
}

static void send_null_data_service(void)
{
    canp_t can;
    vbus_reset(); make_can(&can, 10, 0);
    EXPECT_INT_EQ(canp_send_service_response(&can, 4, 0x40, 20, NULL, 4), CANP_ERR_PARAM);
}

static void poll_all_nulls(void)
{
    /* poll 对 NULL/未初始化不崩溃 */
    canp_poll(NULL);
    {
        canp_t can;
        memset(&can, 0, sizeof(can));
        canp_poll(&can);
    }
    EXPECT_TRUE(1);
}

void group_edge_input_runner(void)
{
    GROUP_BEGIN("G17 异常输入");
    RUN(rx_feed_dlc_zero);
    RUN(rx_feed_dlc_too_big);
    RUN(rx_feed_null_data);
    RUN(rx_feed_null_handle);
    RUN(rx_feed_not_initialized);
    RUN(send_too_big_payload);
    RUN(send_request_too_big);
    RUN(send_null_handle_all);
    RUN(send_null_data_service);
    RUN(poll_all_nulls);
}
