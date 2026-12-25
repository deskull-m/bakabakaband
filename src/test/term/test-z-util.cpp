/*!
 * @brief 64 ビットの割り算のテスト
 *
 * term/z-util.h の s64b_div() が、上位 32 ビットの大きい被除数でも無限ループせずに商を返すことを確かめる。
 * 以前は除数の左シフトが桁あふれして 0 になり、除数の 2 のべき乗倍が 2^63 を超える組み合わせで戻ってこなかった。
 */

#include "term/z-util.h"
#include <doctest/doctest.h>
#include <utility>

namespace {
std::pair<int32_t, uint32_t> divide(int32_t a_high, uint32_t a_low, int32_t b_high, uint32_t b_low)
{
    s64b_div(&a_high, &a_low, b_high, b_low);
    return { a_high, a_low };
}
}

TEST_CASE("s64b_div returns the quotient")
{
    CHECK(divide(0, 100, 0, 7) == std::pair<int32_t, uint32_t>(0, 14));
    CHECK(divide(1, 0, 0, 2) == std::pair<int32_t, uint32_t>(0, 0x80000000U));
    CHECK(divide(100, 0, 10, 0) == std::pair<int32_t, uint32_t>(0, 10));
    CHECK(divide(0, 5, 1, 0) == std::pair<int32_t, uint32_t>(0, 0));
}

TEST_CASE("s64b_div terminates for a large dividend")
{
    // 経験値補正 255 のレベル54 (7000000 * 255) を 100 で割る
    CHECK_EQ(divide(1785000000, 0, 0, 100).first, 17850000);
    CHECK_EQ(divide(1785000000, 0, 100, 0).second, 17850000U);
    CHECK_EQ(divide(2147483647, 0xffffffffU, 0, 1).first, 2147483647);
}

TEST_CASE("s64b_div keeps the dividend when divided by zero and returns zero for negative values")
{
    CHECK(divide(3, 4, 0, 0) == std::pair<int32_t, uint32_t>(3, 4));
    CHECK(divide(-1, 0, 0, 100) == std::pair<int32_t, uint32_t>(0, 0));
    CHECK(divide(1, 0, -1, 0) == std::pair<int32_t, uint32_t>(0, 0));
}
