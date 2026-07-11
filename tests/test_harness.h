/**
 * @file    test_harness.h
 * @brief   自研轻量测试框架 —— 零依赖纯 C
 *
 * 设计:
 *   - TEST(name) 定义测试函数;EXPECT_* 断言
 *   - 测试组(group):一组相关用例,导出 group_runner()
 *   - main.c 聚合所有 group_runner
 *   - 统计通过/失败,失败明细带文件:行号
 *
 * 用法(在测试组 .c 中):
 *   #include "test_harness.h"
 *   static void my_case(void) {
 *       EXPECT_INT_EQ(1+1, 2);
 *   }
 *   void group_foo_runner(void) {
 *       RUN(my_case);
 *   }
 */

#ifndef TEST_HARNESS_H
#define TEST_HARNESS_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ==========================================================================
 * 全局统计(由 test_harness.c 维护)
 * ========================================================================== */

typedef struct {
    uint32_t passed;        /**< 累计通过断言数 */
    uint32_t failed;        /**< 累计失败断言数 */
    uint32_t cases_run;     /**< 已运行用例数 */
    const char *cur_group;  /**< 当前组名(用于输出) */
    const char *cur_case;   /**< 当前用例名 */
} test_stats_t;

extern test_stats_t g_stats;

/* ==========================================================================
 * 内部:记录失败(打印 file:line)
 * ========================================================================== */

void test_fail_record(const char *file, int line, const char *expr, const char *msg);
void test_case_begin(const char *group, const char *name);
void test_case_end(void);

/* ==========================================================================
 * 断言宏
 * ========================================================================== */

/** 通用断言:cond 为假则失败 */
#define EXPECT(cond, msg) \
    do { \
        if (cond) { g_stats.passed++; } \
        else { test_fail_record(__FILE__, __LINE__, #cond, msg); } \
    } while (0)

#define EXPECT_TRUE(cond)  EXPECT((cond) != 0, "expected true")
#define EXPECT_FALSE(cond) EXPECT((cond) == 0, "expected false")

/** 整型相等(long,兼容 int/枚举) */
#define EXPECT_INT_EQ(a, b) \
    do { \
        long _a = (long)(a), _b = (long)(b); \
        if (_a == _b) { g_stats.passed++; } \
        else { char _m[64]; snprintf(_m, sizeof(_m), "got %ld, want %ld", _a, _b); \
               test_fail_record(__FILE__, __LINE__, #a "==" #b, _m); } \
    } while (0)

/** 无符号相等 */
#define EXPECT_UINT_EQ(a, b) \
    do { \
        unsigned long _a = (unsigned long)(a), _b = (unsigned long)(b); \
        if (_a == _b) { g_stats.passed++; } \
        else { char _m[80]; snprintf(_m, sizeof(_m), "got %lu (0x%lX), want %lu (0x%lX)", \
               _a, _a, _b, _b); test_fail_record(__FILE__, __LINE__, #a "==" #b, _m); } \
    } while (0)

/** 内存相等 */
#define EXPECT_MEM_EQ(a, b, n) \
    do { \
        if (memcmp((a), (b), (n)) == 0) { g_stats.passed++; } \
        else { test_fail_record(__FILE__, __LINE__, "memcmp(" #a "," #b ")", "memory differs"); } \
    } while (0)

/** 字节值相等(用于帧字段) */
#define EXPECT_BYTE_EQ(a, b) EXPECT_UINT_EQ((unsigned)(a) & 0xFFu, (unsigned)(b) & 0xFFu)

/* ==========================================================================
 * 用例运行宏
 *
 * 在 group_runner 中调用 RUN(case_fn),自动登记用例名并执行。
 * 用例函数应为 void f(void)。
 * ========================================================================== */

#define RUN(case_fn) \
    do { \
        test_case_begin(g_stats.cur_group, #case_fn); \
        case_fn(); \
        test_case_end(); \
    } while (0)

/** 在 main 中设置当前组名,然后调用组 runner */
#define GROUP_BEGIN(name) \
    do { g_stats.cur_group = (name); \
         printf("\n========== [%s] ==========\n", (name)); } while (0)

/* ==========================================================================
 * 汇总输出(由 main 调用)
 * ========================================================================== */

/** 打印最终统计,返回退出码(0=全过,1=有失败) */
int test_summary(void);

#endif /* TEST_HARNESS_H */
