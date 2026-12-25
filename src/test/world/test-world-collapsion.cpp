/*!
 * @brief 時空崩壊度の増減のテスト
 *
 * world/world-collapsion.h の比率による増減が 32 ビットの桁あふれで逆向きにならないことと、
 * 時空崩壊度が 0 未満にならないことを確かめる。
 */

#include "world/world-collapsion.h"
#include <doctest/doctest.h>
#include <limits>

TEST_CASE("plus_perm_collapsion always increases the degree for a positive rate")
{
    // 万分率 22 以上では、残り 100% に掛けた値が 32 ビットに収まらない
    for (auto permyriad = 1; permyriad <= 200; permyriad++) {
        WorldCollapsion collapsion;
        collapsion.plus_perm_collapsion(permyriad);
        CHECK_EQ(collapsion.collapse_degree, permyriad * 10000);
    }
}

TEST_CASE("plus_perm_collapsion decreases the degree for a negative rate")
{
    WorldCollapsion collapsion;
    collapsion.set_degree(50000000);
    collapsion.plus_perm_collapsion(-100);
    CHECK_EQ(collapsion.collapse_degree, 49500000);
}

TEST_CASE("The world collapsion degree never becomes negative")
{
    WorldCollapsion collapsion;
    collapsion.plus_collapsion(-1);
    CHECK_EQ(collapsion.collapse_degree, 0);
    collapsion.set_degree(-214748);
    CHECK_EQ(collapsion.collapse_degree, 0);
    collapsion.set_degree(std::numeric_limits<int32_t>::max());
    collapsion.plus_collapsion(1);
    CHECK_EQ(collapsion.collapse_degree, std::numeric_limits<int32_t>::max());
}
