/*!
 * @file test-monster-drop-generator.cpp
 * @brief 一般ドロップの個数と、武装度による充填の品揃え・品質のテスト
 */

#include "monster-floor/monster-drop-generator.h"
#include "monster/monster-flag-types.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/creature-entity.h"
#include "system/monrace/monrace-definition.h"
#include <doctest/doctest.h>
#include <utility>

TEST_CASE("decide_drop_numbers: サンタと化した個体は 3d3 個を余分に持つ")
{
    const MonraceDefinition monrace;
    CreatureEntity monster;
    monster.init_monster_profile();

    SUBCASE("サンタでなければ種族の指定どおり (指定なしなら 0 個)")
    {
        CHECK(decide_drop_numbers(monster, monrace, false) == 0);
    }

    SUBCASE("ドロップ指定の無い種族でも 3〜9 個になる")
    {
        monster.set_constant_flag(MonsterConstantFlagType::SANTA);
        for (auto i = 0; i < 100; i++) {
            const auto num = decide_drop_numbers(monster, monrace, false);
            CHECK(num >= 3);
            CHECK(num <= 9);
        }
    }

    SUBCASE("クローンとアリーナではサンタの分も落とさない")
    {
        monster.set_constant_flag(MonsterConstantFlagType::SANTA);
        CHECK(decide_drop_numbers(monster, monrace, true) == 0);
        monster.set_constant_flag(MonsterConstantFlagType::CLONED);
        CHECK(decide_drop_numbers(monster, monrace, false) == 0);
    }
}

TEST_CASE("calc_armament_stock_percent: 希少度の逆数で候補に並ぶ")
{
    BaseitemDefinition baseitem;

    SUBCASE("生成階層の無い品は並ばない")
    {
        CHECK(calc_armament_stock_percent(baseitem) == 0);
    }

    SUBCASE("希少度 1 は必ず並び、ネタ装備 (11) は 9%")
    {
        baseitem.alloc_tables[0] = { 10, 1 };
        CHECK(calc_armament_stock_percent(baseitem) == 100);
        baseitem.alloc_tables[0] = { 10, 11 };
        CHECK(calc_armament_stock_percent(baseitem) == 9);
    }

    SUBCASE("通常生成されない希少度 (100 超) の品は並ばない")
    {
        baseitem.alloc_tables[0] = { 0, 255 };
        CHECK(calc_armament_stock_percent(baseitem) == 0);
    }

    SUBCASE("複数の階層があれば最も希少度の低いものを使う")
    {
        baseitem.alloc_tables[0] = { 30, 30 };
        baseitem.alloc_tables[1] = { 50, 18 };
        CHECK(calc_armament_stock_percent(baseitem) == 5);
    }
}

TEST_CASE("calc_armament_quality_percents: 武装度が高いほど上質・高級品になりやすい")
{
    CHECK(calc_armament_quality_percents(0) == std::pair(5, 3));
    CHECK(calc_armament_quality_percents(2000) == std::pair(25, 16));
    CHECK(calc_armament_quality_percents(4950) == std::pair(54, 36));

    SUBCASE("武装度の上限でも 75% で頭打ちになる")
    {
        CHECK(calc_armament_quality_percents(MonraceDefinition::ARMAMENT_LEVEL_MAX) == std::pair(75, 50));
    }
}
