/**
 * @file    test_subscribe.c
 * @brief   G12 — 订阅管理
 */

#include "test_harness.h"
#include "test_fixture.h"

static int g_hit;

static void cb_bc(const canp_broadcast_meta_t *m, const uint8_t *p,
                  uint32_t l, void *u) { (void)m;(void)p;(void)l;(void)u; g_hit++; }
static void cb_svc(const canp_service_meta_t *m, const uint8_t *p,
                   uint32_t l, void *u) { (void)m;(void)p;(void)l;(void)u; g_hit++; }

static void setup(canp_t *can)
{
    vbus_reset(); g_mock_tick = 0; g_hit = 0;
    make_can(can, 10, 0);
}

static void sub_broadcast_ok(void)
{
    canp_t can; setup(&can);
    EXPECT_INT_EQ(canp_subscribe_broadcast(&can, 0x100, cb_bc, NULL), CANP_OK);
}

static void sub_service_ok(void)
{
    canp_t can; setup(&can);
    EXPECT_INT_EQ(canp_subscribe_service(&can, 0x40, cb_svc, NULL), CANP_OK);
}

static void sub_duplicate_overwrites(void)
{
    /* 重复订阅同 type_id 应覆盖,不占用新槽 */
    canp_t can; setup(&can);
    canp_subscribe_broadcast(&can, 0x100, cb_bc, NULL);
    canp_subscribe_broadcast(&can, 0x100, cb_bc, NULL);
    /* 再订阅 CANP_SUB_BC_SLOTS-1 个不同 type_id 应都成功(说明没重复占槽) */
    {
        uint32_t i;
        for (i = 1; i < CANP_SUB_BC_SLOTS; ++i) {
            EXPECT_INT_EQ(canp_subscribe_broadcast(&can, (uint16_t)(0x100 + i),
                                                   cb_bc, NULL), CANP_OK);
        }
    }
}

static void sub_broadcast_table_full(void)
{
    canp_t can; setup(&can);
    uint32_t i;
    int rc = CANP_OK;
    for (i = 0; i < CANP_SUB_BC_SLOTS; ++i) {
        rc = canp_subscribe_broadcast(&can, (uint16_t)(0x100 + i), cb_bc, NULL);
    }
    EXPECT_INT_EQ(rc, CANP_OK);
    rc = canp_subscribe_broadcast(&can, 0x1FF, cb_bc, NULL);
    EXPECT_INT_EQ(rc, CANP_ERR_FULL);
}

static void sub_service_table_full(void)
{
    canp_t can; setup(&can);
    uint32_t i;
    int rc = CANP_OK;
    for (i = 0; i < CANP_SUB_SVC_SLOTS; ++i) {
        rc = canp_subscribe_service(&can, (uint8_t)(0x40 + i), cb_svc, NULL);
    }
    EXPECT_INT_EQ(rc, CANP_OK);
    rc = canp_subscribe_service(&can, 0x7F, cb_svc, NULL);
    EXPECT_INT_EQ(rc, CANP_ERR_FULL);
}

static void sub_null_callback(void)
{
    canp_t can; setup(&can);
    EXPECT_INT_EQ(canp_subscribe_broadcast(&can, 0x100, NULL, NULL), CANP_ERR_PARAM);
    EXPECT_INT_EQ(canp_subscribe_service(&can, 0x40, NULL, NULL), CANP_ERR_PARAM);
    EXPECT_INT_EQ(canp_subscribe_broadcast(NULL, 0x100, cb_bc, NULL), CANP_ERR_PARAM);
}

void group_subscribe_runner(void)
{
    GROUP_BEGIN("G12 订阅");
    RUN(sub_broadcast_ok);
    RUN(sub_service_ok);
    RUN(sub_duplicate_overwrites);
    RUN(sub_broadcast_table_full);
    RUN(sub_service_table_full);
    RUN(sub_null_callback);
}
