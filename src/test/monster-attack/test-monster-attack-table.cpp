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

TEST_CASE("calc_firecracker_stun_rank floors low-damage hits and caps high ones")
{
    // 爆竹はダメージが小さく素のランクが 0 でも、下限ランクで確実に朦朧させる
    CHECK(calc_firecracker_stun_rank(0) == FIRECRACKER_STUN_RANK_MIN);
    CHECK(calc_firecracker_stun_rank(1) == FIRECRACKER_STUN_RANK_MIN);

    // 素のランクが下限を上回る帯では加算ボーナスが乗る
    CHECK(calc_firecracker_stun_rank(2) == 2 + FIRECRACKER_STUN_RANK_BONUS);

    // 往年の変愚のような permanent-stun にならないよう上限で頭打ちにする
    CHECK(calc_firecracker_stun_rank(8) == FIRECRACKER_STUN_RANK_CAP);
    CHECK(calc_firecracker_stun_rank(100) == FIRECRACKER_STUN_RANK_CAP);

    // 全域で下限と上限の内側に収まる
    for (auto base = 0; base <= 20; base++) {
        CAPTURE(base);
        const auto rank = calc_firecracker_stun_rank(base);
        CHECK(rank >= FIRECRACKER_STUN_RANK_MIN);
        CHECK(rank <= FIRECRACKER_STUN_RANK_CAP);
    }
}
