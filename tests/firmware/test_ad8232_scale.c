/**
 * @file    test_ad8232_scale.c
 * @brief   AD8232 码值转 µV：常数乘法+移位与原 64 位除法逐点一致。
 */
#include "test_util.h"
#include "ad8232_scale.h"
#include "board_config.h"

/* 旧实现（64 位中间量、末尾整数除法），只用于比对，不进入固件。 */
static int32_t reference_uv(uint16_t code)
{
    int64_t delta;
    int64_t numerator;
    int64_t denominator;

    delta = (int64_t)code - (int64_t)BOARD_AD8232_OUTPUT_MIDPOINT_CODE;
    numerator = delta * (int64_t)BOARD_AD8232_ADC_VREF_UV;
    denominator = (int64_t)BOARD_AD8232_ADC_FULL_SCALE_CODES *
                  (int64_t)BOARD_AD8232_MODULE_GAIN;
    return (int32_t)(numerator / denominator);
}

void test_ad8232_scale_run(void)
{
    static const uint16_t codes[] = {
        0u, 1u, 15u, 16u, 17u, 100u, 1023u, 1024u,
        2047u, 2048u, 2049u, 3000u, 4095u
    };
    uint32_t i;

    for (i = 0u; i < (uint32_t)(sizeof(codes) / sizeof(codes[0])); ++i) {
        TEST_ASSERT_EQ_I32(reference_uv(codes[i]), ad8232_code_to_uv(codes[i]));
    }

    /* 中点必须严格为 0，负偏差按向 0 截断（与旧除法一致） */
    TEST_ASSERT_EQ_I32(0, ad8232_code_to_uv((uint16_t)BOARD_AD8232_OUTPUT_MIDPOINT_CODE));
    TEST_ASSERT_EQ_I32(reference_uv(2047u), ad8232_code_to_uv(2047u));
    TEST_ASSERT_EQ_I32(reference_uv(2046u), ad8232_code_to_uv(2046u));
}