/*!
 * @brief モンスター種族定義 (MonraceDefinition) のテスト
 *
 * 調査 (probe_lore()) で思い出にオーラが記録されること、
 * 闘技場の強さ (calc_power()) が大きな値でもあふれないこと、
 * 打撃を見た回数 (get_seen_blows()) がプレイヤーの枠でも呼ぶたびに消えないこと、
 * テレポートが必ず効かないかの判定 (is_teleport_immune())、
 * 魔法などへの抵抗 (try_saving_throw()) が必ず失敗・成功する範囲、
 * ラスボスがメル子くんだけであること (is_last_boss()) を検証する。
 */

#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "test/scoped-rng.h"
#include "test/system/monrace-records-test-access.h"

#include <doctest/doctest.h>

namespace {
constexpr auto SAVING_THROW_TRIALS = 200;

/*!
 * @brief 魔法などへの抵抗を繰り返し判定し、抵抗した回数を数える
 * @param level 種族のレベル
 * @param power 効果の強さ
 * @return SAVING_THROW_TRIALS 回のうち抵抗した回数
 */
int count_resistances(int level, int power)
{
    MonraceDefinition monrace;
    monrace.level = level;
    auto count = 0;
    for (auto i = 0; i < SAVING_THROW_TRIALS; i++) {
        count += monrace.try_saving_throw(power) ? 1 : 0;
    }

    return count;
}
}

TEST_CASE("MonraceDefinition::probe_lore() records auras")
{
    test::MonraceRecordsTestAccess records;
    MonraceDefinition monrace;
    monrace.idx = static_cast<MonraceId>(1);
    monrace.aura_flags.set(MonsterAuraType::FIRE).set(MonsterAuraType::ELEC);

    CHECK(monrace.probe_lore().has_value());
    CHECK(monrace.get_known_auras() == monrace.aura_flags);
}

TEST_CASE("MonraceDefinition::probe_lore() reports unknown auras as new information")
{
    test::MonraceRecordsTestAccess records;
    MonraceDefinition monrace;
    monrace.idx = static_cast<MonraceId>(1);
    monrace.aura_flags.set(MonsterAuraType::COLD);
    (void)monrace.probe_lore();

    SUBCASE("nothing is new after probing once")
    {
        CHECK_FALSE(monrace.probe_lore().has_value());
    }

    SUBCASE("an aura unknown to the lore is new")
    {
        monrace.get_known_auras().clear();
        CHECK(monrace.probe_lore().has_value());
        CHECK(monrace.get_known_auras().has(MonsterAuraType::COLD));
    }
}

namespace {
/*!
 * @brief 同梱の「メタルバブル」と同じ値で強さを計算するモンスター種族を作る
 * @details 3d2・レベル80・加速+80・全属性耐性で、闘技場の強さは430万になる。
 */
MonraceDefinition make_metal_babble_like()
{
    MonraceDefinition monrace;
    monrace.hit_dice = Dice(3, 2);
    monrace.level = 80;
    monrace.speed = 190;
    monrace.resistance_flags.set(MonsterResistanceType::RESIST_ALL);
    return monrace;
}
}

TEST_CASE("MonraceDefinition::calc_power() keeps the value without odds correction")
{
    const auto monrace = make_metal_babble_like();
    CHECK(monrace.calc_power() == 4300000);
}

TEST_CASE("MonraceDefinition::calc_power() does not overflow with a large odds correction")
{
    auto monrace = make_metal_babble_like();

    SUBCASE("a ratio that kept within int before")
    {
        monrace.arena_ratio = 150;
        CHECK(monrace.calc_power() == 6450000);
    }

    SUBCASE("the smallest ratio that overflowed int before")
    {
        monrace.arena_ratio = 500;
        CHECK(monrace.calc_power() == 21500000);
    }

    SUBCASE("the largest ratio accepted by the reader")
    {
        monrace.arena_ratio = 9999;
        CHECK(monrace.calc_power() == 429957000);
    }
}

TEST_CASE("MonraceDefinition::is_teleport_immune() requires teleport resistance and either uniqueness or resistance to all")
{
    MonraceDefinition monrace;
    EnumClassFlagGroup<MonsterResistanceType> flags;
    CHECK_FALSE(monrace.is_teleport_immune(flags));

    flags.set(MonsterResistanceType::RESIST_TELEPORT);
    CHECK_FALSE(monrace.is_teleport_immune(flags));

    flags.set(MonsterResistanceType::RESIST_ALL);
    CHECK(monrace.is_teleport_immune(flags));

    flags.reset(MonsterResistanceType::RESIST_ALL);
    monrace.kind_flags.set(MonsterKindType::UNIQUE);
    CHECK(monrace.is_teleport_immune(flags));

    flags.reset(MonsterResistanceType::RESIST_TELEPORT);
    CHECK_FALSE(monrace.is_teleport_immune(flags));
}

TEST_CASE("MonraceDefinition::is_teleport_immune() uses the given flags instead of the race's flags")
{
    MonraceDefinition monrace;
    monrace.resistance_flags.set({ MonsterResistanceType::RESIST_TELEPORT, MonsterResistanceType::RESIST_ALL });
    EnumClassFlagGroup<MonsterResistanceType> known_flags;
    known_flags.set(MonsterResistanceType::RESIST_TELEPORT);
    CHECK_FALSE(monrace.is_teleport_immune(known_flags));
    CHECK(monrace.is_teleport_immune(monrace.resistance_flags));
}

TEST_CASE("CreatureEntity::apply_monrace_stat_modifiers は fixed_stats を優先する")
{
    MonraceDefinition monrace;
    monrace.level = 6;
    monrace.fixed_stats[A_STR] = 120;
    monrace.stat_modifiers[A_STR] = 50;
    monrace.stat_modifiers[A_INT] = 50;

    CreatureEntity creature;
    for (auto stat = 0; stat < A_MAX; stat++) {
        creature.set_stat_max(stat, 150);
        creature.set_stat_max_max(stat, 150);
    }
    creature.apply_monrace_stat_modifiers(monrace);

    CHECK(creature.get_stat_max(A_STR) == 120);
    CHECK(creature.get_stat_cur(A_STR) == 120);
    CHECK(creature.get_stat_use(A_STR) == 120);
    CHECK(creature.get_stat_max(A_INT) == 200);
    CHECK(creature.get_stat_max(A_CON) == 210);
}

TEST_CASE("MonraceDefinition::clear_defeat() clears the recorded level and time")
{
    test::MonraceRecordsTestAccess records;
    MonraceDefinition monrace;
    monrace.idx = static_cast<MonraceId>(1);
    monrace.set_defeat_level(25);
    monrace.set_defeat_time(3661);

    monrace.clear_defeat();

    CHECK_EQ(monrace.get_defeat_level(), 0);
    CHECK_EQ(monrace.get_defeat_time(), 0);
}

TEST_CASE("MonraceDefinition::get_seen_blows() keeps its size between calls even for the player's entry")
{
    // rd_lore() は種族 ID 0 (プレイヤー) の分も「広げてから添字で書く」ため、呼ぶたびに空にしてはならない
    test::MonraceRecordsTestAccess records;
    MonraceDefinition monrace;
    REQUIRE(monrace.idx == MonraceId::PLAYER);

    monrace.get_seen_blows().resize(4);
    CHECK_EQ(monrace.get_seen_blows().size(), 4);
}

TEST_CASE("MonraceDefinition::is_last_boss() is true only for Melko")
{
    // 上流のラスボスは『混沌のサーペント』だが、本作では50階のメル子くん (上流のマージで戻さないこと)
    MonraceDefinition monrace;
    monrace.idx = MonraceId::MELKO;
    CHECK(monrace.is_last_boss());

    for (const auto monrace_id : { MonraceId::PLAYER, MonraceId::OBERON, MonraceId::MORGOTH, MonraceId::SERPENT }) {
        monrace.idx = monrace_id;
        CHECK_FALSE(monrace.is_last_boss());
    }
}

TEST_CASE("MonraceDefinition::try_saving_throw() always fails or succeeds outside the random range")
{
    const auto restore_rng = test::scoped_rng();

    SUBCASE("a race of level 11 never resists even a weak power")
    {
        CHECK_EQ(count_resistances(11, -5), 0);
        CHECK_EQ(count_resistances(11, 11), 0);
        CHECK_EQ(count_resistances(11, 100), 0);
    }

    SUBCASE("a race of level 12 always resists a power of 11 or lower")
    {
        CHECK_EQ(count_resistances(12, -5), SAVING_THROW_TRIALS);
        CHECK_EQ(count_resistances(12, 11), SAVING_THROW_TRIALS);
    }

    SUBCASE("a race whose level is higher than the power always resists")
    {
        CHECK_EQ(count_resistances(51, 50), SAVING_THROW_TRIALS);
    }

    SUBCASE("a race whose level equals the power sometimes fails and sometimes resists")
    {
        const auto resistances = count_resistances(20, 20);
        CHECK_GT(resistances, 0);
        CHECK_LT(resistances, SAVING_THROW_TRIALS);
    }
}
