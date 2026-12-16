/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 *
 * @date 2024-09-06        MacRsh        First version
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST)
#include <mrX/libc/mr_assert.h>
#include <mrX/libc/mr_string.h>

/* Linker sentinels delimit the registry and are never run. */
static void sentinel(volatile mr_uint32_t *__test_status) {
    MR_IGNORE(__test_status);
}
__MR_TEST_EXPORT(sys, start, sentinel, "0.end");
__MR_TEST_EXPORT(sys, end, sentinel, "1.end");

static mr_bool_t testcase_run(const mr_testcase_t *cs) {
    volatile mr_uint32_t status;

    /* Init test status */
    status = __MR_TEST_MAGIC_PASS;

    /* Check parameter */
    MR_ASSERT(cs->entry != MR_NULL);

    /* Test case begin */
    mr_printf("[ RUN      ] %s.%s\n", cs->suite, cs->name);

    /* Call test entry */
    cs->entry(&status);

    /* Test case end */
    if (status == __MR_TEST_MAGIC_PASS) {
        mr_printf("[       " MR_COLOR(MR_COLOR_GREEN, "OK") " ] %s.%s\n",
                  cs->suite, cs->name);
        return MR_TRUE;
    } else {
        mr_printf("[  " MR_COLOR(MR_COLOR_RED, "FAILED") "  ] %s.%s\n",
                  cs->suite, cs->name);
        return MR_FALSE;
    }
}

static mr_bool_t run_tests(const char *suite, const char *name) {
    const mr_testcase_t *cs;
    const mr_uintptr_t start = (mr_uintptr_t)&__mr_testcase_sys_start;
    const mr_uintptr_t end = (mr_uintptr_t)&__mr_testcase_sys_end;
    mr_uintptr_t addr;
    int pass = 0, fail = 0;

    MR_ASSERT(start < end);
    if (!suite) {
        mr_printf("[==========] Running 'all' tests\n");
    } else if (!name) {
        mr_printf("[==========] Running '%s' suite\n", suite);
    }

    for (addr = start + sizeof(*cs); addr < end; addr += sizeof(*cs)) {
        cs = (const mr_testcase_t *)addr;
        MR_ASSERT(cs->suite != MR_NULL);
        MR_ASSERT(cs->name != MR_NULL);

        if (suite && (mr_strcmp(cs->suite, suite) != 0)) {
            continue;
        }
        if (name) {
            if (mr_strcmp(cs->name, name) == 0) {
                return testcase_run(cs);
            }
            continue;
        }
        if (testcase_run(cs)) {
            pass++;
        } else {
            fail++;
        }
    }

    if (name) {
        mr_printf("[ NOT FOUND ] %s.%s\n", suite, name);
        return MR_FALSE;
    }
    mr_printf("[==========]\n");
    mr_printf("[  PASSED  ] %d tests\n", pass);
    mr_printf("[  FAILED  ] %d tests\n", fail);
    if ((pass + fail) == 0) {
        mr_printf("[ NOT FOUND ] %s\n", suite ? suite : "No test cases");
        return MR_FALSE;
    }
    return (fail == 0) ? MR_TRUE : MR_FALSE;
}

mr_bool_t mr_testcase_run(const char *suite, const char *name) {
    if (!suite || !name) {
        return MR_FALSE;
    }
    return run_tests(suite, name);
}

mr_bool_t mr_testsuite_run(const char *suite) {
    return suite ? run_tests(suite, MR_NULL) : MR_FALSE;
}

mr_bool_t mr_test_run(void) {
    return run_tests(MR_NULL, MR_NULL);
}
#endif /* defined(MR_USE_TEST) */
