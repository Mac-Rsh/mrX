/* SPDX-License-Identifier: Apache-2.0 */
#ifndef MRX_CI_RISCV_TEST_H
#define MRX_CI_RISCV_TEST_H

#define TESTNUM gp
#define RVTEST_RV32U
#define RVTEST_RV64U
#define RVTEST_CODE_BEGIN .text; .globl _start; _start:
#define RVTEST_CODE_END
#define RVTEST_DATA_BEGIN
#define RVTEST_DATA_END

/* XVM reports nonzero a7 as a host syscall and snapshots a0. */
#define RVTEST_PASS li a7, 93; ecall
#define RVTEST_FAIL mv a0, TESTNUM; li a7, 94; ecall

#endif
