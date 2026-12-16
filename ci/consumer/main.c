/**
 * @copyright (c) 2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX.h>
#include <stdio.h>

#if !defined(MRX_EXTERNAL_PORT_OK) || (MRX_EXTERNAL_PORT_OK != 1)
#error "MRX_PORT_TARGET did not propagate compile definitions"
#endif

#if !MR_HT_HAS_LABEL(led0)
#error "HTC generated header mr_hardgen.h missing expected node"
#endif

static int _init_seq = 0;

static void consumer_early_init(void) {
    _init_seq = (_init_seq * 10) + 1;
}
MR_INIT_EXPORT(consumer_early_init, MR_INIT_LEVEL_USER("0"));

static void consumer_late_init(void) {
    _init_seq = (_init_seq * 10) + 2;
}
MR_INIT_EXPORT(consumer_late_init, MR_INIT_LEVEL_USER("1"));

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);

    mr_user_init();
    if (_init_seq != 12) {
        fprintf(stderr, "[consumer] initcall order mismatch: %d\n", _init_seq);
        return 1;
    }

    mr_printf("[consumer] startup ok: init_seq=%d\n", _init_seq);
    return 0;
}
