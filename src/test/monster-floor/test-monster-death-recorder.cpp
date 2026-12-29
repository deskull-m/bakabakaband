/*!
 * @file test-monster-death-recorder.cpp
 * @brief プレイヤー以外の手で死んだモンスターの記録 (Issue #3380) のテスト
 */

#include "alliance/alliance.h"
#include "monster-floor/monster-death-recorder.h"
#include "monster-race/race-kind-flags.h"
#include "monster/monster-flag-types.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/player-type-definition.h"
#include "test/system/monrace-list-test-access.h"
#include "test/system/monrace-records-test-access.h"
#include <doctest/doctest.h>
#include <memory>

namespace {
constexpr auto SOLDIER_ID = static_cast<MonraceId>(1);
constexpr auto UNIQUE_ID = static_cast<MonraceId>(2);

std::unique_ptr<CreatureEntity> make_monster(MonraceId monrace_id, bool visible)
{
    auto monster = std::make_unique<CreatureEntity>();
    monster->init_monster_profile();
    monster->set_r_idx(monrace_id);
    monster->set_ap_r_idx(monrace_id);
    monster->set_visible_on_map(visible);
    return monster;
}
}

TEST_CASE("Deaths by other hands are counted apart from the kills of the player")
{
    test::MonraceRecordsTestAccess records_guard;
    test::MonraceListTestAccess monraces_guard;
    auto &monraces = MonraceList::get_instance();
    auto &soldier = monraces.emplace(SOLDIER_ID);
    soldier.alliance_idx = AllianceType::GOLAN;
    auto &unique = monraces.emplace(UNIQUE_ID);
    unique.kind_flags.set(MonsterKindType::UNIQUE);
    auto player_ptr = std::make_unique<PlayerType>();
    auto &player = *player_ptr;

    SUBCASE("The total, the alliance and the race are counted, and the kills are left alone")
    {
        const auto akills = soldier.get_kills_this_game();
        const auto pkills = soldier.get_witnessed_kills_this_game();
        record_monster_death_by_others(player, *make_monster(SOLDIER_ID, true));
        record_monster_death_by_others(player, *make_monster(SOLDIER_ID, false));
        CHECK(get_death_by_others_count(player) == 2);
        CHECK(get_death_by_others_count_of_alliance(player, AllianceType::GOLAN) == 2);
        CHECK(get_death_by_others_count_of_monrace(player, SOLDIER_ID) == 2);
        CHECK(soldier.get_kills_this_game() == akills);
        CHECK(soldier.get_witnessed_kills_this_game() == pkills);
        CHECK(player.incident_tree.count("KILL") == 0);

        // 見えていない死は「見た数」に入らない
        CHECK(get_witnessed_death_by_others_count(player) == 1);
        CHECK(get_witnessed_death_by_others_count_of_monrace(player, SOLDIER_ID) == 1);
    }

    SUBCASE("A shadower is witnessed as a shadower")
    {
        const auto monster = make_monster(SOLDIER_ID, true);
        monster->set_constant_flag(MonsterConstantFlagType::KAGE);
        record_monster_death_by_others(player, *monster);
        CHECK(get_death_by_others_count_of_monrace(player, SOLDIER_ID) == 1);
        CHECK(get_witnessed_death_by_others_count_of_monrace(player, SOLDIER_ID) == 0);
        CHECK(get_witnessed_death_by_others_count_of_monrace(player, MonraceId::KAGE) == 1);
    }

    SUBCASE("A unique is not counted unless it is a clone")
    {
        const auto monster = make_monster(UNIQUE_ID, true);
        record_monster_death_by_others(player, *monster);
        CHECK(get_death_by_others_count(player) == 0);
        CHECK(player.incident_tree.empty());

        monster->set_constant_flag(MonsterConstantFlagType::CLONED);
        record_monster_death_by_others(player, *monster);
        CHECK(get_death_by_others_count(player) == 1);
    }

    SUBCASE("The gambling arena is not counted")
    {
        auto &system = AngbandSystem::get_instance();
        system.set_phase_out(true);
        record_monster_death_by_others(player, *make_monster(SOLDIER_ID, true));
        system.set_phase_out(false);
        CHECK(get_death_by_others_count(player) == 0);
    }
}
