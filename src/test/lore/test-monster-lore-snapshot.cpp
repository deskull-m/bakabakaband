/*!
 * @brief 思い出の表示を決める値の写しのテスト
 */

#include "game-option/cheat-options.h"
#include "game-option/text-display-options.h"
#include "lore/monster-lore-snapshot.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-populations.h"
#include "system/monrace/monrace-records.h"
#include "system/player-type-definition.h"
#include "test/scoped-restore.h"
#include "test/system/monrace-list-test-access.h"
#include "test/system/monrace-records-test-access.h"
#include "world/world.h"
#include <doctest/doctest.h>
#include <functional>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

TEST_CASE("MonsterLoreSnapshot compares the values shown in the monster recall")
{
    test::MonraceRecordsTestAccess records;
    test::MonraceListTestAccess monraces_access;
    auto &monraces = MonraceList::get_instance();
    monraces.emplace(static_cast<MonraceId>(1)).idx = static_cast<MonraceId>(1);
    monraces.emplace(static_cast<MonraceId>(2)).idx = static_cast<MonraceId>(2);
    const auto restore_options = test::scoped_restore(cheat_know);
    cheat_know = false;
    auto player_ptr = std::make_unique<PlayerType>();
    auto &player = *player_ptr;
    player.set_level(10);
    player.hp = 100;
    auto &monrace = monraces.get_monrace(static_cast<MonraceId>(1));
    const MonsterLoreSnapshot snapshot(player, monrace);
    CHECK(snapshot == MonsterLoreSnapshot(player, monrace));

    SUBCASE("Each lore value is compared")
    {
        // 初期化子の写し間違いに気づけるよう、値を 1 つずつ変えて比べる
        const std::vector<std::pair<std::string_view, std::function<void(MonraceDefinition &)>>> changes{
            { "r_deaths", [](auto &r) { r.increment_killed_player_count(); } },
            { "r_pkills", [](auto &r) { r.increment_witnessed_kills_this_game(); } },
            { "r_akills", [](auto &r) { r.increment_kills_this_game(); } },
            { "r_tkills", [](auto &r) { r.increment_kills_all_games(); } },
            { "r_wake", [](auto &r) { r.increment_woken_count(); } },
            { "r_ignore", [](auto &r) { r.increment_unnoticed_count(); } },
            { "r_can_evolve", [](auto &r) { r.notice_evolution(); } },
            { "r_drop_gold", [](auto &r) { r.raise_most_gold_dropped(1); } },
            { "r_drop_item", [](auto &r) { r.raise_most_items_dropped(1); } },
            { "r_cast_spell", [](auto &r) { r.increment_seen_spell_kinds_count(); } },
            { "r_blows", [](auto &r) { r.get_seen_blows().push_back(1); } },
            { "r_ability_flags", [](auto &r) { r.get_known_abilities().set(MonsterAbilityType::SHRIEK); } },
            { "r_aura_flags", [](auto &r) { r.get_known_auras().set(MonsterAuraType::FIRE); } },
            { "r_behavior_flags", [](auto &r) { r.get_known_habits().set(MonsterBehaviorType::NEVER_MOVE); } },
            { "r_resistance_flags", [](auto &r) { r.get_known_resistances().set(MonsterResistanceType::RESIST_FIRE); } },
            { "r_drop_flags", [](auto &r) { r.get_known_drops().set(MonsterDropType::DROP_GOOD); } },
            { "r_feature_flags", [](auto &r) { r.get_known_movements().set(MonsterFeatureType::CAN_FLY); } },
            { "r_special_flags", [](auto &r) { r.get_known_special_traits().set(MonsterSpecialType::DIMINISH_MAX_DAMAGE); } },
            { "r_misc_flags", [](auto &r) { r.get_known_other_traits().set(MonsterMiscType::HAS_FRIENDS); } },
        };
        MonraceDefinition other_race;
        other_race.idx = static_cast<MonraceId>(2);
        CHECK(snapshot != MonsterLoreSnapshot(player, other_race));

        // CAPTURE() は内部でラムダを生成するが、構造化束縛の名前はそこへ取り込めない
        // (clang はエラーにする) ため、通常の変数で受ける
        for (const auto &name_and_change : changes) {
            const auto name = name_and_change.first;
            const auto &change = name_and_change.second;
            CAPTURE(name);
            MonraceDefinition changed;
            changed.idx = monrace.idx;
            change(changed);
            CHECK(snapshot != MonsterLoreSnapshot(player, changed));
        }

        // max_num は存在数 (MonracePopulation) 側へ移ったので、そちらを一時的に変えて比べる
        {
            auto &population = MonracePopulations::get_instance().get_population(monrace.idx);
            const auto old_max_num = population.get_max_number();
            population.set_max_number(old_max_num + 1);
            CHECK(snapshot != MonsterLoreSnapshot(player, monrace));
            population.set_max_number(old_max_num);
        }
    }

    SUBCASE("Each value of the player and the options is compared")
    {
        auto &world = AngbandWorld::get_instance();
        const auto restore_world = test::scoped_restore(world.wizard, show_lore_summary, depth_in_feet);
        const std::vector<std::pair<std::string_view, std::function<void(bool)>>> changes{
            { "lev", [&player, old = player.get_level()](bool is_changed) { player.set_level(is_changed ? static_cast<int16_t>(old + 1) : old); } },
            { "max_plv", [&player, old = player.get_max_plv()](bool is_changed) { player.set_max_plv(is_changed ? static_cast<int16_t>(old + 1) : old); } },
            { "wizard", [&world](bool is_changed) { world.wizard = is_changed; } },
            { "cheat_know", [](bool is_changed) { cheat_know = is_changed; } },
            { "show_lore_summary", [](bool is_changed) { show_lore_summary = is_changed; } },
            { "depth_in_feet", [](bool is_changed) { depth_in_feet = is_changed; } },
        };
        world.wizard = false;
        show_lore_summary = false;
        depth_in_feet = false;
        const MonsterLoreSnapshot snapshot_default(player, monrace);
        // CAPTURE() は内部でラムダを生成するが、構造化束縛の名前はそこへ取り込めない
        // (clang はエラーにする) ため、通常の変数で受ける
        for (const auto &name_and_change : changes) {
            const auto name = name_and_change.first;
            const auto &change = name_and_change.second;
            CAPTURE(name);
            change(true);
            CHECK(snapshot_default != MonsterLoreSnapshot(player, monrace));
            change(false);
            CHECK(snapshot_default == MonsterLoreSnapshot(player, monrace));
        }
    }

    SUBCASE("The kind flags are not shown, so they are not compared")
    {
        monrace.get_known_creature_kinds().set(MonsterKindType::EVIL);
        CHECK(snapshot == MonsterLoreSnapshot(player, monrace));
    }

    SUBCASE("The sightings are compared")
    {
        MonraceRecords::get_instance().increment_seen_count(monrace.idx);
        CHECK(snapshot != MonsterLoreSnapshot(player, monrace));
    }

    SUBCASE("The hit points are not compared even for a race with the hand of doom")
    {
        // 思い出の破滅の手の威力は固定の文言で、HP によらない
        monrace.ability_flags.set(MonsterAbilityType::HAND_DOOM);
        monrace.get_known_abilities().set(MonsterAbilityType::HAND_DOOM);
        monrace.set_seen_spell_kinds_count(MAX_UCHAR);
        const MonsterLoreSnapshot snapshot_doom(player, monrace);
        player.hp = 50;
        CHECK(snapshot_doom == MonsterLoreSnapshot(player, monrace));
    }
}
