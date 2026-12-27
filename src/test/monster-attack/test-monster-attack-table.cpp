/*!
 * @brief モンスターの打撃の表のテスト
 */

#include "monster-attack/monster-attack-table.h"
#include "util/enum-converter.h"
#include <doctest/doctest.h>

TEST_CASE("mbe_info does not use the melee attribute for explosions")
{
    // MONSTER_MELEE は全属性への完全な耐性を素通しするので、爆発に使ってはいけない
    for (const auto &info : mbe_info) {
        CHECK(info.explode_type != AttributeType::MONSTER_MELEE);
    }
}

TEST_CASE("mbe_info uses the physical explosion for blows without an element")
{
    CHECK(mbe_info[enum2i(RaceBlowEffectType::HURT)].explode_type == AttributeType::EXPLOSION);
    CHECK(mbe_info[enum2i(RaceBlowEffectType::SUPERHURT)].explode_type == AttributeType::EXPLOSION);
    CHECK(mbe_info[enum2i(RaceBlowEffectType::BLIND)].explode_type == AttributeType::EXPLOSION);
    CHECK(mbe_info[enum2i(RaceBlowEffectType::FIRE)].explode_type == AttributeType::FIRE);
    CHECK(mbe_info[enum2i(RaceBlowEffectType::SHATTER)].explode_type == AttributeType::ROCKET);
}
