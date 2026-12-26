/*!
 * @brief 施設の性格変更サービス (market/building-personality.cpp) のテスト (#3208)
 */

#include "market/building-personality.h"
#include "mutation/mutation-flag-types.h"
#include "player/player-personality.h"
#include "system/creature-entity.h"
#include "util/dice.h"
#include <algorithm>
#include <doctest/doctest.h>

namespace {
//! 指定した性格と一定の伸び (1 レベルにつき sides 点) の HP テーブルを持つクリーチャーを作る
void set_up(CreatureEntity &creature, player_personality_type personality, int sides)
{
    creature.set_personality(personality);
    creature.hit_dice = Dice(1, sides);
    for (auto i = 0; i < PY_MAX_LEVEL; i++) {
        creature.set_hp_table(i, (i + 1) * sides);
    }
}
}

TEST_CASE("can_acquire_personality: 後天的に得られない性格がある")
{
    for (const auto psex : { SEX_FEMALE, SEX_MALE, SEX_BISEXUAL, SEX_ASEXUAL }) {
        CHECK_FALSE(can_acquire_personality(PERSONALITY_MUNCHKIN, psex));
        CHECK_FALSE(can_acquire_personality(PERSONALITY_LAZY, psex));
        CHECK_FALSE(can_acquire_personality(PERSONALITY_SUSHI_EATER, psex));
        CHECK_FALSE(can_acquire_personality(PERSONALITY_EMPTY, psex));
        CHECK_FALSE(can_acquire_personality(PERSONALITY_NONE, psex));
        CHECK(can_acquire_personality(PERSONALITY_ORDINARY, psex));
    }
}

TEST_CASE("can_acquire_personality: 性別の合わない性格は得られない")
{
    CHECK(can_acquire_personality(PERSONALITY_SEXY, SEX_FEMALE));
    CHECK_FALSE(can_acquire_personality(PERSONALITY_SEXY, SEX_MALE));
    CHECK(can_acquire_personality(PERSONALITY_LUCKY, SEX_MALE));
    CHECK_FALSE(can_acquire_personality(PERSONALITY_LUCKY, SEX_FEMALE));
    CHECK_FALSE(can_acquire_personality(PERSONALITY_MESUGAKI, SEX_ASEXUAL));
}

TEST_CASE("can_abandon_personality: いかさま・なまけもの・無心は変えられない")
{
    CHECK_FALSE(can_abandon_personality(PERSONALITY_MUNCHKIN));
    CHECK_FALSE(can_abandon_personality(PERSONALITY_LAZY));
    CHECK_FALSE(can_abandon_personality(PERSONALITY_EMPTY));
    CHECK_FALSE(can_abandon_personality(PERSONALITY_NONE));
    CHECK(can_abandon_personality(PERSONALITY_ORDINARY));
    CHECK(can_abandon_personality(PERSONALITY_SUSHI_EATER));
}

TEST_CASE("collect_acquirable_personalities: 現在の性格と得られない性格を除く")
{
    const auto personalities = collect_acquirable_personalities(PERSONALITY_ORDINARY, SEX_MALE);
    CHECK_FALSE(personalities.empty());
    CHECK(std::find(personalities.begin(), personalities.end(), PERSONALITY_ORDINARY) == personalities.end());
    for (const auto personality : personalities) {
        CHECK(can_acquire_personality(personality, SEX_MALE));
    }
}

TEST_CASE("apply_personality_change: 性格とHPが新しい性格のものになり、元に戻せばHPも戻る")
{
    CreatureEntity creature;
    set_up(creature, PERSONALITY_ORDINARY, 20);
    apply_personality_change(creature, PERSONALITY_MIGHTY);
    CHECK(creature.get_ppersonality() == PERSONALITY_MIGHTY);
    CHECK(creature.get_personality_info() == &personality_info[PERSONALITY_MIGHTY]);
    CHECK(creature.hit_dice.sides == 21);
    CHECK(creature.get_hp_table(0) == 21);
    CHECK(creature.get_hp_table(PY_MAX_LEVEL - 1) == PY_MAX_LEVEL * 21);

    apply_personality_change(creature, PERSONALITY_ORDINARY);
    CHECK(creature.hit_dice.sides == 20);
    CHECK(creature.get_hp_table(PY_MAX_LEVEL - 1) == PY_MAX_LEVEL * 20);
}

TEST_CASE("apply_personality_change: ラッキーマンになると黒いオーラが消える")
{
    CreatureEntity creature;
    set_up(creature, PERSONALITY_ORDINARY, 20);
    creature.add_mutation(PlayerMutationType::BAD_LUCK);
    creature.add_mutation(PlayerMutationType::REGEN);
    apply_personality_change(creature, PERSONALITY_LUCKY);
    CHECK_FALSE(creature.has_mutation(PlayerMutationType::BAD_LUCK));
    CHECK(creature.has_mutation(PlayerMutationType::REGEN));
}
