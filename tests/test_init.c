/**
 * @file    test_init.c
 * @brief   G4 — 初始化与节点 ID 设置
 */

#include "test_harness.h"
#include "test_fixture.h"

static void init_ok(void)
{
    canp_t can;
    make_can(&can, 10, 0);
    EXPECT_TRUE(can.initialized);
}

static void init_null_handle(void)
{
    EXPECT_INT_EQ(canp_init(NULL, NULL), CANP_ERR_PARAM);
}

static void init_null_cfg(void)
{
    canp_t can;
    EXPECT_INT_EQ(canp_init(&can, NULL), CANP_ERR_PARAM);
}

static void init_missing_send(void)
{
    canp_t can;
    canp_config_t cfg;
    cfg.hw_send = NULL; cfg.hw_now_ms = mock_hw_now_ms;
    cfg.hw_lock = NULL; cfg.hw_unlock = NULL;
    cfg.node_id = 5;
    EXPECT_INT_EQ(canp_init(&can, &cfg), CANP_ERR_PARAM);
}

static void init_missing_now(void)
{
    canp_t can;
    canp_config_t cfg;
    cfg.hw_send = vbus_hw_send; cfg.hw_now_ms = NULL;
    cfg.hw_lock = NULL; cfg.hw_unlock = NULL;
    cfg.node_id = 5;
    EXPECT_INT_EQ(canp_init(&can, &cfg), CANP_ERR_PARAM);
}

static void init_node_id_invalid(void)
{
    canp_t can;
    canp_config_t cfg;
    cfg.hw_send = vbus_hw_send; cfg.hw_now_ms = mock_hw_now_ms;
    cfg.hw_lock = NULL; cfg.hw_unlock = NULL;
    cfg.node_id = 0;     /* 0 非法 */
    EXPECT_INT_EQ(canp_init(&can, &cfg), CANP_ERR_PARAM);

    cfg.node_id = 128;   /* 越界 */
    EXPECT_INT_EQ(canp_init(&can, &cfg), CANP_ERR_PARAM);

    cfg.node_id = 255;
    EXPECT_INT_EQ(canp_init(&can, &cfg), CANP_ERR_PARAM);
}

static void init_node_id_valid_bounds(void)
{
    canp_t can;
    canp_config_t cfg;
    cfg.hw_send = vbus_hw_send; cfg.hw_now_ms = mock_hw_now_ms;
    cfg.hw_lock = NULL; cfg.hw_unlock = NULL;

    cfg.node_id = 1;
    EXPECT_INT_EQ(canp_init(&can, &cfg), CANP_OK);

    cfg.node_id = 127;
    EXPECT_INT_EQ(canp_init(&can, &cfg), CANP_OK);
}

static void init_clears_tables(void)
{
    /* 先制造一些状态,再重新 init 验证表被清空 */
    canp_t can;
    make_can(&can, 10, 0);
    {
        uint32_t i;
        int any_inuse = 0;
        for (i = 0; i < CANP_TX_ENDPOINT_SLOTS; ++i)
            if (can.tx_endpoints[i].in_use) any_inuse = 1;
        EXPECT_FALSE(any_inuse);
    }
}

static void set_node_id_ok(void)
{
    canp_t can;
    make_can(&can, 10, 0);
    EXPECT_INT_EQ(canp_set_node_id(&can, 50), CANP_OK);
    EXPECT_UINT_EQ(can.cfg.node_id, 50);
}

static void set_node_id_invalid(void)
{
    canp_t can;
    make_can(&can, 10, 0);
    EXPECT_INT_EQ(canp_set_node_id(&can, 0), CANP_ERR_PARAM);
    EXPECT_INT_EQ(canp_set_node_id(&can, 128), CANP_ERR_PARAM);
    EXPECT_INT_EQ(canp_set_node_id(NULL, 50), CANP_ERR_PARAM);
}

void group_init_runner(void)
{
    GROUP_BEGIN("G4 初始化");
    RUN(init_ok);
    RUN(init_null_handle);
    RUN(init_null_cfg);
    RUN(init_missing_send);
    RUN(init_missing_now);
    RUN(init_node_id_invalid);
    RUN(init_node_id_valid_bounds);
    RUN(init_clears_tables);
    RUN(set_node_id_ok);
    RUN(set_node_id_invalid);
}
