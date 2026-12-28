/*!
 * @file test-monster-drop-generator.cpp
 * @brief 一般ドロップの個数の決め方のテスト
 */

#include "monster-floor/monster-drop-generator.h"
#include "monster/monster-flag-types.h"
#include "system/creature-entity.h"
#include "system/monrace/monrace-definition.h"
#include <doctest/doctest.h>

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
