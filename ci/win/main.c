/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX.h>
#include <mrX/test/mr_test.h>
#if defined(MR_USE_MODULE_XTRACE_PROTO_CTF)
#include <mrX/modules/xtrace/mr_xtrace.h>
#endif
#include <stdio.h>

int main(int argc, char *argv[]) {
    /* Unbuffer stdout so CI logs stream in order */
    setvbuf(stdout, NULL, _IONBF, 0);

    /* Initialize platform, kernel services and all initcalls */
    mr_user_init();

#if defined(MR_USE_TEST)
    mr_bool_t ok;

#if defined(MR_USE_MODULE_XTRACE_PROTO_CTF)
    /* The CTF tests read the FIFO directly; stop the Windows file consumer. */
    if (mr_xtrace_output_unregister() != 0) {
        fputs("[ci] ERROR: failed to detach CTF file output\n", stderr);
        return 1;
    }
#endif

    if (argc == 2) {
        ok = mr_testsuite_run(argv[1]);
    } else if (argc >= 3) {
        ok = mr_testcase_run(argv[1], argv[2]);
    } else {
        ok = mr_test_run();
    }
    return ok ? 0 : 1;
#else
    MR_IGNORE(argc);
    MR_IGNORE(argv);
    fputs("[ci] ERROR: MR_USE_TEST is disabled\n", stderr);
    return 1;
#endif /* defined(MR_USE_TEST) */
}
