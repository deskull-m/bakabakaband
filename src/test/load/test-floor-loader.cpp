#include "load/floor-loader.h"
#include "load/load-util.h"
#include "save/floor-writer.h"
#include "save/save-util.h"
#include "system/angband-system.h"
#include "system/angband-version.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/floor/monster-corpse.h"
#include "system/grid-type-definition.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-populations.h"
#include "system/player-type-definition.h"
#include "test/save/scoped-save-io.h"
#include "test/scoped-restore.h"
#include "util/finalizer.h"
#include "util/point-2d.h"
#include <array>
#include <doctest/doctest.h>
#include <memory>
#include <sstream>
#include <utility>

TEST_CASE("An empty monster slot in a saved floor is kept without a grid, a count or a population")
{
    auto &monraces = MonraceList::get_instance();
    monraces.emplace(MonraceId::PLAYER);
    monraces.emplace(MonraceId::FILTHY_URCHIN);

    auto floor_ptr = std::make_unique<FloorType>();
    auto &floor = *floor_ptr;
    PlayerType player;
    player.set_floor(&floor);
    floor.width = 5;
    floor.height = 5;
    floor.o_list.resize(1); // 0 番のダミーだけにして、アイテムを書かない

    // 1 番と 3 番が生きていて、2 番は倒されたモンスターの跡 (空きの番号)
    const Pos2D pos1{ 1, 1 };
    const Pos2D pos3{ 2, 3 };
    for (const auto &[m_idx, pos] : { std::pair{ 1, pos1 }, std::pair{ 3, pos3 } }) {
        auto &monster = floor.m_list[m_idx];
        monster.set_r_idx(MonraceId::FILTHY_URCHIN);
        monster.set_ap_r_idx(MonraceId::FILTHY_URCHIN);
        monster.y = pos.y;
        monster.x = pos.x;
        floor.get_grid(pos).m_idx = static_cast<short>(m_idx);
    }

    floor.m_max = 4;
    floor.m_cnt = 2;

    std::stringstream file;
    const auto restore_io = test::preserve_save_io();
    const auto restore_version = test::scoped_restore(loading_savefile_version);
    auto &system = AngbandSystem::get_instance();
    const auto restore_system_version = util::make_finalizer([&system, old_version = system.get_version()] { system.set_version(old_version); });

    saving_savefile = &file;
    save_xor_byte = 0;
    v_stamp = x_stamp = 0;
    wr_saved_floor(player, nullptr);

    loading_savefile = &file;
    load_xor_byte = 0;
    v_check = x_check = 0;
    loading_savefile_version = SAVEFILE_VERSION;
    system.set_version({ H_VER_MAJOR, H_VER_MINOR, H_VER_PATCH, H_VER_EXTRA });
    REQUIRE(rd_saved_floor(player, nullptr) == 0);

    CHECK(floor.m_max == 4);
    CHECK(floor.m_cnt == 2);
    CHECK(floor.m_list[1].is_valid());
    CHECK_FALSE(floor.m_list[2].is_valid());
    CHECK(floor.m_list[3].is_valid());
    CHECK(floor.get_grid(pos1).m_idx == 1);
    CHECK(floor.get_grid(pos3).m_idx == 3);
    CHECK(floor.get_grid({ 0, 0 }).m_idx == 0);
    const auto &populations = MonracePopulations::get_instance();
    CHECK(populations.get_population(MonraceId::FILTHY_URCHIN).get_current_number() == 2);
    CHECK(populations.get_population(MonraceId::PLAYER).get_current_number() == 0);
}

TEST_CASE("Scent trails round-trip through a saved floor")
{
    auto &monraces = MonraceList::get_instance();
    monraces.emplace(MonraceId::PLAYER);

    auto floor_ptr = std::make_unique<FloorType>();
    auto &floor = *floor_ptr;
    PlayerType player;
    player.set_floor(&floor);
    floor.width = 8;
    floor.height = 8;
    floor.o_list.resize(1);
    floor.m_max = 1;
    floor.m_cnt = 0;
    floor.scent_when = 42;

    // 足跡のまわりに匂いを付ける。付いていないマスも混ぜる。
    const std::array<std::pair<Pos2D, byte>, 3> scents = { {
        { Pos2D{ 2, 3 }, static_cast<byte>(40) },
        { Pos2D{ 2, 4 }, static_cast<byte>(41) },
        { Pos2D{ 3, 4 }, static_cast<byte>(42) },
    } };
    for (const auto &[pos, when] : scents) {
        floor.get_grid(pos).when = when;
    }

    std::stringstream file;
    const auto restore_io = test::preserve_save_io();
    const auto restore_version = test::scoped_restore(loading_savefile_version);
    auto &system = AngbandSystem::get_instance();
    const auto restore_system_version = util::make_finalizer([&system, old_version = system.get_version()] { system.set_version(old_version); });

    saving_savefile = &file;
    save_xor_byte = 0;
    v_stamp = x_stamp = 0;
    wr_saved_floor(player, nullptr);

    // 読み込み先は匂いのない別のフロアにして、復元された値だけを確かめる
    auto loaded_floor_ptr = std::make_unique<FloorType>();
    auto &loaded_floor = *loaded_floor_ptr;
    PlayerType loaded_player;
    loaded_player.set_floor(&loaded_floor);
    loaded_floor.width = 8;
    loaded_floor.height = 8;
    loaded_floor.o_list.resize(1);
    loaded_floor.scent_when = 42;

    loading_savefile = &file;
    load_xor_byte = 0;
    v_check = x_check = 0;
    loading_savefile_version = SAVEFILE_VERSION;
    system.set_version({ H_VER_MAJOR, H_VER_MINOR, H_VER_PATCH, H_VER_EXTRA });
    REQUIRE(rd_saved_floor(loaded_player, nullptr) == 0);

    for (const auto &[pos, when] : scents) {
        CHECK(loaded_floor.get_grid(pos).when == when);
    }
    // 匂いを付けていないマスは 0 のまま
    CHECK(loaded_floor.get_grid({ 0, 0 }).when == 0);
    CHECK(loaded_floor.get_grid({ 5, 5 }).when == 0);
}

TEST_CASE("Whether a corpse has been found round-trips through a saved floor")
{
    auto &monraces = MonraceList::get_instance();
    monraces.emplace(MonraceId::PLAYER);
    monraces.emplace(MonraceId::FILTHY_URCHIN);

    auto floor_ptr = std::make_unique<FloorType>();
    auto &floor = *floor_ptr;
    PlayerType player;
    player.set_floor(&floor);
    floor.width = 5;
    floor.height = 5;
    floor.o_list.resize(1);
    floor.m_max = 1;
    floor.m_cnt = 0;

    const Pos2D pos_found{ 1, 1 };
    const Pos2D pos_unfound{ 2, 3 };
    for (const auto &[pos, found] : { std::pair{ pos_found, true }, std::pair{ pos_unfound, false } }) {
        const auto corpse_idx = floor.pop_empty_index_corpse();
        auto &corpse = floor.get_corpse(corpse_idx);
        corpse.body.set_r_idx(MonraceId::FILTHY_URCHIN);
        corpse.body.set_ap_r_idx(MonraceId::FILTHY_URCHIN);
        corpse.body.set_position(pos);
        corpse.found = found;
        floor.get_grid(pos).corpse_idx = corpse_idx;
    }

    std::stringstream file;
    const auto restore_io = test::preserve_save_io();
    const auto restore_version = test::scoped_restore(loading_savefile_version);
    auto &system = AngbandSystem::get_instance();
    const auto restore_system_version = util::make_finalizer([&system, old_version = system.get_version()] { system.set_version(old_version); });

    saving_savefile = &file;
    save_xor_byte = 0;
    v_stamp = x_stamp = 0;
    wr_saved_floor(player, nullptr);

    auto loaded_floor_ptr = std::make_unique<FloorType>();
    auto &loaded_floor = *loaded_floor_ptr;
    PlayerType loaded_player;
    loaded_player.set_floor(&loaded_floor);
    loaded_floor.width = 5;
    loaded_floor.height = 5;
    loaded_floor.o_list.resize(1);

    loading_savefile = &file;
    load_xor_byte = 0;
    v_check = x_check = 0;
    loading_savefile_version = SAVEFILE_VERSION;
    system.set_version({ H_VER_MAJOR, H_VER_MINOR, H_VER_PATCH, H_VER_EXTRA });
    REQUIRE(rd_saved_floor(loaded_player, nullptr) == 0);

    CHECK(loaded_floor.get_grid(pos_found).has_corpse());
    CHECK(loaded_floor.find_found_corpse(pos_found) != nullptr);
    CHECK(loaded_floor.get_grid(pos_unfound).has_corpse());
    CHECK(loaded_floor.find_found_corpse(pos_unfound) == nullptr);
}
