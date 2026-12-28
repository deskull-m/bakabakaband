/*!
 * @brief AC による打撃のダメージの軽減と、痛恨の一撃のダメージの計算のテスト
 */

#include "combat/ac-damage-reduction.h"
#include <doctest/doctest.h>

TEST_CASE("reduce_damage_by_ac reduces damage in proportion to AC")
{
    CHECK(reduce_damage_by_ac(100, 0) == 100);
    CHECK(reduce_damage_by_ac(100, 50) == 80);
    CHECK(reduce_damage_by_ac(100, 150) == 40);
    CHECK(reduce_damage_by_ac(37, 100) == 23); // 端数は軽減の分を切り捨てる
}

TEST_CASE("reduce_damage_by_ac keeps the AC 150 behavior and is continuous there")
{
    // AC 150 以下は従来どおり (通常帯の被ダメージは不変)。
    CHECK(reduce_damage_by_ac(100, 149) == 41);
    CHECK(reduce_damage_by_ac(100, 150) == 40);
    // AC 150 を境に直線軽減と反比例軽減が連続する。
    CHECK(reduce_damage_by_ac(100, 151) == 39);
}

TEST_CASE("reduce_damage_by_ac reduces further above AC 150")
{
    // AC 150 超では残存ダメージ = damage * 60 / ac で AC に反比例して削られる。
    CHECK(reduce_damage_by_ac(100, 300) == 20);
    CHECK(reduce_damage_by_ac(100, 600) == 10);
    // 残存ダメージは AC が上がるほど単調に減る。
    CHECK(reduce_damage_by_ac(100, 300) > reduce_damage_by_ac(100, 600));
    CHECK(reduce_damage_by_ac(100, 600) > reduce_damage_by_ac(100, 1200));
}

TEST_CASE("reduce_damage_by_ac nearly nullifies physical damage at extreme AC")
{
    // はぐれメタル等の極端な AC (10000) は近接・射撃の物理をほぼ無効化する。
    CHECK(reduce_damage_by_ac(100, 10000) == 0);
    CHECK(reduce_damage_by_ac(166, 10000) == 0);
    // 1000 ダメージ級の一撃でもごく僅かしか通らない。
    CHECK(reduce_damage_by_ac(1000, 10000) == 6);
}

TEST_CASE("reduce_damage_by_ac increases damage with negative AC")
{
    CHECK(reduce_damage_by_ac(100, -50) == 120);
}

TEST_CASE("reduce_damage_by_high_ac only reduces damage above AC 150")
{
    CHECK(reduce_damage_by_high_ac(100, -50) == 100);
    CHECK(reduce_damage_by_high_ac(100, 0) == 100);
    CHECK(reduce_damage_by_high_ac(100, 150) == 100);
    CHECK(reduce_damage_by_high_ac(100, 151) == 99);
    CHECK(reduce_damage_by_high_ac(100, 300) == 50);
    CHECK(reduce_damage_by_high_ac(66, 10000) == 0);
    CHECK(reduce_damage_by_high_ac(1000, 10000) == 15);
}

TEST_CASE("calc_superhurt_damage doubles the damage reduced by AC")
{
    CHECK_EQ(calc_superhurt_damage(100, 0), 200);
    CHECK_EQ(calc_superhurt_damage(100, 50), 160);
    CHECK_EQ(calc_superhurt_damage(100, 124), 102);
}

TEST_CASE("calc_superhurt_damage never falls below the damage before the reduction")
{
    CHECK_EQ(calc_superhurt_damage(100, 125), 100);
    CHECK_EQ(calc_superhurt_damage(100, 140), 100);
    CHECK_EQ(calc_superhurt_damage(100, 150), 100);
    CHECK_EQ(calc_superhurt_damage(100, 300), 100);
}
