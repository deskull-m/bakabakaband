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

TEST_CASE("is_blow_reduced_only_by_high_ac excludes physical blows and blows that do not hurt")
{
    CHECK(is_blow_reduced_only_by_high_ac(RaceBlowEffectType::POISON));
    CHECK(is_blow_reduced_only_by_high_ac(RaceBlowEffectType::FIRE));
    CHECK(is_blow_reduced_only_by_high_ac(RaceBlowEffectType::LOSE_STR));
    CHECK(is_blow_reduced_only_by_high_ac(RaceBlowEffectType::DR_LIFE));
    CHECK_FALSE(is_blow_reduced_only_by_high_ac(RaceBlowEffectType::HURT));
    CHECK_FALSE(is_blow_reduced_only_by_high_ac(RaceBlowEffectType::SUPERHURT));
    CHECK_FALSE(is_blow_reduced_only_by_high_ac(RaceBlowEffectType::SHATTER));
    CHECK_FALSE(is_blow_reduced_only_by_high_ac(RaceBlowEffectType::DR_MANA));
    CHECK_FALSE(is_blow_reduced_only_by_high_ac(RaceBlowEffectType::FLAVOR));
}
