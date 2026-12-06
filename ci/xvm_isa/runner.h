/* SPDX-License-Identifier: Apache-2.0 */
#include <mrX/test/mr_test.h>
#include <mrX/modules/xvm/mr_xvm.h>
#include <stdio.h>

#if !defined(MR_USE_TEST) || !defined(MR_USE_MODULE_XVM_RISCV32_C)
#error "The upstream RV32 suite requires MR_USE_TEST and XVM with RV32C"
#endif

static void run_riscv_test(volatile mr_uint32_t *__test_status,
                           const mr_uint8_t *code, mr_size_t code_size,
                           const mr_uint8_t *data, mr_size_t data_size) {
    const mr_uint32_t ram_base = 0x10000U;
    mr_uint8_t ram[0x1000];
    mr_xvm_t xvm;
    mr_xvm_event_t event = {0};
    mr_err_t setup;
    mr_xvm_return_t result = MR_XVM_NONE;

    MR_TEST_ASSERT_EQ_INT(mr_xvm_init(&xvm, "riscv32", ram, sizeof(ram)), 0);
    setup = mr_xvm_load(&xvm, code, code_size, ram_base);
    if ((setup == 0) && (data_size != 0U)) {
        mr_ssize_t written = mr_xvm_datamem_store(&xvm, ram_base, data, data_size);
        MR_TEST_EXPECT_EQ_INT(written, data_size);
        if (written != (mr_ssize_t)data_size) {
            setup = -MR_EIO;
        }
    }

    if (setup == 0) {
        result = mr_xvm_execute(&xvm, &event, 100000U);
        if ((result != MR_XVM_SYSCALL) || (event.syscall.nr != 93U)) {
            mr_uint64_t pc = 0, testnum = 0;
            mr_xvm_reg_load(&xvm, 32, &pc);
            mr_xvm_reg_load(&xvm, 3, &testnum);
            printf("riscv-tests: pc=0x%lx TESTNUM=%lu: ",
                   (unsigned long)pc, (unsigned long)testnum);
            if (result == MR_XVM_NONE) {
                puts("instruction budget exhausted");
            } else if (result == MR_XVM_EXCEPT) {
                printf("guest exception %u\n", (unsigned int)event.except.nr);
            } else if (result == MR_XVM_SYSCALL) {
                printf("guest syscall %u\n", (unsigned int)event.syscall.nr);
            } else {
                puts("unexpected guest exit");
            }
        }
    }
    MR_TEST_EXPECT_EQ_INT(mr_xvm_del(&xvm), 0);
    MR_TEST_ASSERT_EQ_INT(setup, 0);
    MR_TEST_ASSERT_EQ_INT(result, MR_XVM_SYSCALL);
    MR_TEST_EXPECT_EQ_UINT(event.syscall.nr, 93U);
}
