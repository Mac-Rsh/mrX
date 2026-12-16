/**
 * @copyright (c) 2024-2026, MacRsh
 *
 * @license SPDX-License-Identifier: Apache-2.0
 */

#include <mrX/test/mr_test.h>
#if defined(MR_USE_TEST) && defined(MR_USE_DRIVER_FLASH)
#include <mrX/drivers/flash/mr_flash.h>
#include <mrX/libc/mr_malloc.h>

static mr_flash_info_t flash_probe_info;
static mr_err_t flash_probe_ret;
static mr_uint64_t flash_offset;
static mr_uint64_t flash_erase_size;
static unsigned int flash_io_calls;

static mr_err_t flash_probe(const mr_driver_t *drv, mr_flash_info_t *info) {
    MR_IGNORE(drv);
    if (flash_probe_ret == 0) {
        *info = flash_probe_info;
    }
    return flash_probe_ret;
}

static mr_err_t flash_region(const mr_driver_t *drv, mr_uint32_t index,
                             mr_flash_region_t *region) {
    MR_IGNORE(drv);
    region->offset = (mr_uint64_t)index * 128U;
    region->size = 128U;
    region->erase_size = 16U;
    return 0;
}

static mr_ssize_t flash_read(const mr_driver_t *drv, mr_uint64_t offset,
                             mr_uint8_t *buf, mr_size_t size) {
    MR_IGNORE(drv);
    flash_io_calls++;
    flash_offset = offset;
    if (size != 0U) {
        buf[0] = 0x5aU;
    }
    return (mr_ssize_t)size;
}

static mr_ssize_t flash_program(const mr_driver_t *drv, mr_uint64_t offset,
                                const mr_uint8_t *buf, mr_size_t size) {
    MR_IGNORE(drv);
    MR_IGNORE(buf);
    flash_io_calls++;
    flash_offset = offset;
    return (mr_ssize_t)size;
}

static mr_err_t flash_erase(const mr_driver_t *drv, mr_uint64_t offset,
                            mr_uint64_t size) {
    MR_IGNORE(drv);
    flash_io_calls++;
    flash_offset = offset;
    flash_erase_size = size;
    return 0;
}

static const mr_flash_ops_t flash_ops = {
    .probe = flash_probe,
    .region = flash_region,
    .read = flash_read,
    .program = flash_program,
    .erase = flash_erase,
};

static void flash_reset(void) {
    flash_probe_info = (mr_flash_info_t){
        .size = 256U,
        .program_size = 4U,
        .page_size = 32U,
        .regions_num = 2U,
        .erased_value = {0xffU, 0xffU, 0xffU, 0xffU},
    };
    flash_probe_ret = 0;
    flash_offset = 0U;
    flash_erase_size = 0U;
    flash_io_calls = 0U;
}

static mr_driver_t *flash_create(const mr_flash_ops_t *ops) {
    mr_flash_data_t *data;
    mr_driver_t *drv;

    data = mr_malloc(sizeof(*data));

    if (data == MR_NULL) {
        return MR_NULL;
    }
    data->info = (mr_flash_info_t){0};
    drv = mr_flash_create(data, MR_NULL, (mr_flash_ops_t *)ops);
    if (!drv) {
        mr_free(data);
    }
    return drv;
}

MR_TEST(flash, probe_geometry_and_validation) {
    static const struct {
        mr_uint32_t size, program, page, regions;
        mr_err_t expected;
    } cases[] = {
        {256, 4, 32, 2,          0},
        {256, 4,  0, 2,          0},
        {256, 4,  4, 2,          0},
        {  0, 4, 32, 2, -MR_EINVAL},
        {256, 0, 32, 2, -MR_EINVAL},
        {256, 4, 32, 0, -MR_EINVAL},
        {256, 4,  2, 2, -MR_EINVAL},
    };
    mr_size_t i;

    for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
        mr_flash_info_t info;
        mr_driver_t *drv;
        mr_err_t ret;

        flash_reset();
        flash_probe_info.size = cases[i].size;
        flash_probe_info.program_size = cases[i].program;
        flash_probe_info.page_size = cases[i].page;
        flash_probe_info.regions_num = cases[i].regions;
        drv = flash_create(&flash_ops);
        MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
        ret = mr_driver_setup(drv);
        MR_TEST_EXPECT_EQ_INT(ret, cases[i].expected);
        if (ret == 0) {
            ret = mr_flash_info(drv, &info);
            MR_TEST_EXPECT_EQ_INT(ret, 0);
            if (ret == 0) {
                MR_TEST_EXPECT_EQ_UINT(info.size, cases[i].size);
                MR_TEST_EXPECT_EQ_UINT(info.program_size, cases[i].program);
                MR_TEST_EXPECT_EQ_UINT(info.page_size, cases[i].page);
                MR_TEST_EXPECT_EQ_UINT(info.regions_num, cases[i].regions);
            }
        }
        MR_TEST_EXPECT_EQ_INT(mr_flash_del(drv), 0);
    }
}

MR_TEST(flash, probe_error_and_retry) {
    mr_driver_t *drv;

    flash_reset();
    flash_probe_ret = -MR_EIO;
    drv = flash_create(&flash_ops);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);

    MR_TEST_EXPECT_EQ_INT(mr_driver_setup(drv), -MR_EIO);
    MR_TEST_EXPECT_EQ_INT(MR_DRIVER_IS_SETUP(drv), 0);
    flash_probe_ret = 0;
    MR_TEST_EXPECT_EQ_INT(mr_driver_setup(drv), 0);
    MR_TEST_EXPECT_EQ_INT(mr_flash_del(drv), 0);
}

MR_TEST(flash, invalid_ranges_skip_backend) {
    static const struct {
        mr_uint64_t offset;
        mr_size_t size;
    } cases[] = {
        {          255,           2},
        {          256,           1},
        {          257,           0},
        {MR_UINT64_MAX,           1},
        {            1, MR_SIZE_MAX},
    };
    mr_uint8_t buf[2] = {0};
    mr_driver_t *drv;
    mr_err_t ret;
    mr_size_t i;

    flash_reset();
    drv = flash_create(&flash_ops);
    MR_TEST_ASSERT_NE_PTR(drv, MR_NULL);
    ret = mr_driver_setup(drv);
    MR_TEST_EXPECT_EQ_INT(ret, 0);
    if (ret == 0) {
        for (i = 0; i < MR_ARRAY_SIZE(cases); i++) {
            mr_uint64_t off = cases[i].offset;
            mr_size_t size = cases[i].size;
            MR_TEST_EXPECT_EQ_INT(mr_flash_read(drv, off, buf, size),
                                  -MR_EINVAL);
            MR_TEST_EXPECT_EQ_INT(mr_flash_program(drv, off, buf, size),
                                  -MR_EINVAL);
            MR_TEST_EXPECT_EQ_INT(mr_flash_erase(drv, off, size), -MR_EINVAL);
        }
        MR_TEST_EXPECT_EQ_INT(mr_flash_erase(drv, 1, MR_UINT64_MAX),
                              -MR_EINVAL);
        MR_TEST_EXPECT_EQ_UINT(flash_io_calls, 0);
        MR_TEST_EXPECT_EQ_INT(mr_flash_read(drv, 256, MR_NULL, 0), 0);
        MR_TEST_EXPECT_EQ_INT(mr_flash_program(drv, 256, MR_NULL, 0), 0);
        MR_TEST_EXPECT_EQ_INT(mr_flash_erase(drv, 256, 0), 0);
    }
    MR_TEST_EXPECT_EQ_INT(mr_flash_del(drv), 0);
}

MR_TEST(flash, region_io_and_optional_operations) {
    mr_flash_ops_t optional_ops;
    mr_flash_region_t region;
    mr_flash_data_t data;
    mr_uint8_t value;
    mr_driver_t drv;

    /* Prepare test data */
    optional_ops = flash_ops;
    data = (mr_flash_data_t){0};
    value = 0U;

    /* Reset test state */
    flash_reset();
    MR_TEST_ASSERT_EQ_INT(mr_flash_init(&drv, &data, MR_NULL, &optional_ops),
                          0);
    MR_TEST_ASSERT_EQ_INT(mr_driver_setup(&drv), 0);
    MR_TEST_ASSERT_EQ_INT(mr_flash_region(&drv, 1U, &region), 0);
    MR_TEST_ASSERT_EQ_UINT(region.offset, 128U);
    MR_TEST_ASSERT_EQ_INT(mr_flash_region(&drv, 2U, &region), -MR_EINVAL);
    MR_TEST_ASSERT_EQ_INT(mr_flash_read(&drv, 255U, &value, 1U), 1);
    MR_TEST_ASSERT_EQ_INT(value, 0x5aU);
    MR_TEST_ASSERT_EQ_INT(mr_flash_program(&drv, 4U, &value, 1U), 1);
    MR_TEST_ASSERT_EQ_UINT(flash_offset, 4U);
    MR_TEST_ASSERT_EQ_INT(mr_flash_erase(&drv, 32U, 64U), 0);
    MR_TEST_ASSERT_EQ_UINT(flash_offset, 32U);
    MR_TEST_ASSERT_EQ_UINT(flash_erase_size, 64U);

    /* Check flash region */
    optional_ops.region = MR_NULL;
    optional_ops.read = MR_NULL;
    optional_ops.program = MR_NULL;
    optional_ops.erase = MR_NULL;
    MR_TEST_ASSERT_EQ_INT(mr_flash_region(&drv, 0U, &region), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_flash_read(&drv, 0U, &value, 1U), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_flash_program(&drv, 0U, &value, 1U), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_INT(mr_flash_erase(&drv, 0U, 16U), -MR_ENOSYS);
    MR_TEST_ASSERT_EQ_PTR(mr_flash_get(&drv), &drv);

    /* Delete flash driver */
    MR_TEST_EXPECT_EQ_INT(mr_flash_del(&drv), 0);
    MR_TEST_EXPECT_EQ_INT(mr_flash_put(&drv), MR_TRUE);
}
#endif /* defined(MR_USE_TEST) && defined(MR_USE_DRIVER_FLASH) */
