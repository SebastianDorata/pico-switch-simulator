#ifndef TEST_UTIL_H
#define TEST_UTIL_H

/*
 * test_util.h - a tiny header-only unit-test harness.
 *
 * Usage in a test file:
 *     #include "test_util.h"
 *     int main(void) {
 *         CHECK(1 + 1 == 2);
 *         CHECK_EQ_INT(mac_table_count(), 0);
 *         CHECK_STR_EQ(name, "Apple");
 *         TEST_SUMMARY();     // last statement: returns from main
 *     }
 * Each failing check prints file:line and the expression, and is counted; the
 * test keeps running so one run shows every failure. TEST_SUMMARY() prints a
 * result line and returns non-zero from main when anything failed (CTest
 * treats a non-zero exit code as a failed test).
 */

#include <stdio.h>
#include <string.h>

static int test_failures = 0;
static int test_checks   = 0;

#define CHECK(cond) \
    do { \
        test_checks++; \
        if (!(cond)) { \
            test_failures++; \
            printf("FAIL %s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

#define CHECK_EQ_INT(a, b) \
    do { \
        long long test_a_ = (long long)(a); \
        long long test_b_ = (long long)(b); \
        test_checks++; \
        if (test_a_ != test_b_) { \
            test_failures++; \
            printf("FAIL %s:%d: %s == %s (got %lld, expected %lld)\n", \
                   __FILE__, __LINE__, #a, #b, test_a_, test_b_); \
        } \
    } while (0)

#define CHECK_STR_EQ(a, b) \
    do { \
        const char *test_sa_ = (a); \
        const char *test_sb_ = (b); \
        test_checks++; \
        if (test_sa_ == NULL || test_sb_ == NULL || \
            strcmp(test_sa_, test_sb_) != 0) { \
            test_failures++; \
            printf("FAIL %s:%d: %s == %s (got \"%s\", expected \"%s\")\n", \
                   __FILE__, __LINE__, #a, #b, \
                   test_sa_ ? test_sa_ : "(null)", \
                   test_sb_ ? test_sb_ : "(null)"); \
        } \
    } while (0)

#define TEST_SUMMARY() \
    do { \
        printf("%s: %d checks, %d failed\n", __FILE__, test_checks, \
               test_failures); \
        return test_failures != 0; \
    } while (0)

#endif /* TEST_UTIL_H */
