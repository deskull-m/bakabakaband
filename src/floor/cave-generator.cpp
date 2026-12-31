#include "floor/cave-generator.h"
#include "dungeon/dungeon-flag-types.h"
#include "dungeon/quest-monster-placer.h"
#include "floor/dungeon-portal.h"
#include "floor/dungeon-tunnel-util.h"
#include "floor/floor-allocation-types.h"
#include "floor/floor-generator.h"
#include "floor/floor-streams.h"
#include "floor/geometry.h"
#include "floor/object-allocator.h"
#include "floor/tunnel-generator.h"
#include "game-option/birth-options.h"
#include "game-option/cheat-types.h"
#include "game-option/game-play-options.h"
#include "grid/door.h"
#include "grid/feature-generator.h"
#include "grid/grid.h"
#include "monster-floor/monster-generator.h"
#include "monster-floor/monster-summon.h"
#include "monster-floor/party-generator.h"
#include "monster-floor/place-monster-types.h"
#include "monster/monster-util.h"
#include "room/lake-types.h"
#include "room/room-generator.h"
#include "room/rooms-maze-vault.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/dungeon/dungeon-data-definition.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/dungeon-list.h"
#include "system/enums/dungeon/dungeon-id.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/enums/terrain/terrain-tag.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/terrain/terrain-definition.h"
#include "system/terrain/terrain-list.h"
#include "util/bit-flags-calculator.h"
#include "util/probability-table.h"
#include "view/display-messages.h"
#include "wizard/wizard-messages.h"
#include "world/world-collapsion.h"
#include <array>
#include <functional>
#include <vector>

// シンメトリックなフロア生成（左右対称）
static void make_symmetric_floor(FloorType &floor)
{
    // 左右対称化: 左半分を右半分にコピー
    for (int y = 0; y < floor.height; ++y) {
        for (int x = 0; x < floor.width / 2; ++x) {
            auto &left = floor.get_grid({ y, x });
            auto &right = floor.get_grid({ y, floor.width - 1 - x });
            right = left;
        }
    }
}

/*!
 * @brief BEGINNER持ち以外のダンジョンからランダムに1つを選択する
 * @return 選択されたダンジョンID、適切なダンジョンがない場合はnullopt
 */
static tl::optional<DungeonId> select_random_non_beginner_dungeon()
{
    std::vector<DungeonId> non_beginner_dungeons;
    const auto &dungeon_list = DungeonList::get_instance();

    // 全ダンジョンをチェックしてBEGINNER持ち以外を収集
    for (auto dungeon_id = i2enum<DungeonId>(1); enum2i(dungeon_id) <= DUNGEON_MAX; dungeon_id = i2enum<DungeonId>(enum2i(dungeon_id) + 1)) {
        const auto &dungeon = dungeon_list.get_dungeon(dungeon_id);
        if (dungeon.flags.has_not(DungeonFeatureType::BEGINNER)) {
            non_beginner_dungeons.push_back(dungeon_id);
        }
    }

    if (non_beginner_dungeons.empty()) {
        return tl::nullopt;
    }

    // ランダムに1つ選択
    const auto selected_index = randint0(non_beginner_dungeons.size());
    return non_beginner_dungeons[selected_index];
}

static void check_arena_floor(CreatureEntity &creature, DungeonData *dd_ptr)
{
    const auto &floor = *creature.get_floor();
    if (!dd_ptr->empty_level) {
        for (const auto &pos : floor.get_area()) {
            place_bold(creature, pos.y, pos.x, GB_EXTRA);
        }

        return;
    }

    for (const auto &pos : floor.get_area()) {
        place_bold(creature, pos.y, pos.x, GB_FLOOR);
    }

    floor.get_area().each_edge([&](const Pos2D &pos) {
        place_bold(creature, pos.y, pos.x, GB_EXTRA);
    });
}

static void place_cave_contents(CreatureEntity &creature, DungeonData *dd_ptr, const DungeonDefinition &dungeon)
{
    auto &floor = *creature.get_floor();
    if (floor.dun_level == 1) {
        constexpr auto density_moss = 2;
        while (one_in_(density_moss)) {
            const auto tmp_y = randint1(floor.height - 2);
            const auto tmp_x = randint1(floor.width - 2);
            place_trees(creature, { tmp_y, tmp_x }); //!< @details 乱数引数の評価順を固定する.
        }
    }

    if (dd_ptr->destroyed) {
        destroy_level(creature);
    }

    const auto always_river = dungeon.flags.has(DungeonFeatureType::ALWAYS_RIVER);
    if (always_river || (dungeon.has_river_flag() && one_in_(3) && (randint1(floor.dun_level) > 5))) {
        add_river(floor, dd_ptr);
    }

    // 追加でさらに川を増やす。
    if (always_river || one_in_(4)) {
        while (!one_in_(3)) {
            add_river(floor, dd_ptr);
        }
    }

    for (size_t i = 0; i < dd_ptr->cent_n; i++) {
        const auto pick = rand_range(0, i);
        std::swap(dd_ptr->centers[i], dd_ptr->centers[pick]);
    }
}

/*!
 * @brief 環状水路を生成する
 * @param creature クリーチャーへの参照
 * @details マップの外周に沿ってマンハッタン距離で水地形の環状路を生成する
 */
static void generate_circular_waterway(CreatureEntity &creature)
{
    auto &floor = *creature.get_floor();
    const auto margin = 2; // 外壁からのマージン

    // 環状水路の座標を計算
    const auto start_y = margin;
    const auto end_y = floor.height - margin - 1;
    const auto start_x = margin;
    const auto end_x = floor.width - margin - 1;

    // 上辺: 左から右へ
    for (int x = start_x; x <= end_x; x++) {
        place_bold(creature, start_y, x, GB_WATER);
    }

    // 右辺: 上から下へ（角を重複させないため start_y+1 から）
    for (int y = start_y + 1; y <= end_y; y++) {
        place_bold(creature, y, end_x, GB_WATER);
    }

    // 下辺: 右から左へ（角を重複させないため end_x-1 から）
    for (int x = end_x - 1; x >= start_x; x--) {
        place_bold(creature, end_y, x, GB_WATER);
    }

    // 左辺: 下から上へ（角を重複させないため end_y-1 から start_y+1 まで）
    for (int y = end_y - 1; y > start_y; y--) {
        place_bold(creature, y, start_x, GB_WATER);
    }
}

static bool decide_tunnel_planned_site(CreatureEntity &creature, DungeonData *dd_ptr, const DungeonDefinition &dungeon, dt_type *dt_ptr, int i)
{
    dd_ptr->tunn_n = 0;
    dd_ptr->wall_n = 0;
    if (dungeon.flags.has(DungeonFeatureType::NO_TUNNEL)) {
        return true;
    }
    if (randint1(creature.get_floor()->dun_level) > dungeon.tunnel_percent) {
        (void)build_tunnel2(creature, dd_ptr, dd_ptr->centers[i], dd_ptr->tunnel_pos, 2, 2);
    } else if (!build_tunnel(creature, dd_ptr, dt_ptr, dd_ptr->centers[i], dd_ptr->tunnel_pos)) {
        dd_ptr->tunnel_fail_count++;
    }
    if (dd_ptr->tunnel_fail_count >= 200) {
        dd_ptr->why = _("トンネル接続に失敗", "Failed to generate tunnels");
        return false;
    } else {
        msg_print_wizard(creature, CHEAT_DUNGEON, _("トンネル失敗回数:{} ", "Failure Tunnels:{} "), dd_ptr->tunnel_fail_count);
    }

    return true;
}

static void make_tunnels(CreatureEntity &creature, DungeonData *dd_ptr)
{
    for (size_t i = 0; i < dd_ptr->tunn_n; i++) {
        dd_ptr->tunnel_pos = dd_ptr->tunnels[i];
        auto &grid = creature.get_floor()->get_grid(dd_ptr->tunnel_pos);
        const auto &terrain = grid.get_terrain();
        if (terrain.flags.has_not(TerrainCharacteristics::MOVE) || terrain.flags.has_none_of({ TerrainCharacteristics::WATER, TerrainCharacteristics::LAVA })) {
            grid.mimic = 0;
            place_grid(creature, grid, GB_FLOOR);
        }
    }
}

static void make_walls(CreatureEntity &creature, DungeonData *dd_ptr, const DungeonDefinition &dungeon, dt_type *dt_ptr)
{
    for (size_t j = 0; j < dd_ptr->wall_n; j++) {
        dd_ptr->tunnel_pos = dd_ptr->walls[j];
        auto &grid = creature.get_floor()->get_grid(dd_ptr->tunnel_pos);
        grid.mimic = 0;
        place_grid(creature, grid, GB_FLOOR);
        if (evaluate_percent(dt_ptr->dun_tun_pen) && dungeon.flags.has_not(DungeonFeatureType::NO_DOORS)) {
            place_random_door(creature, dd_ptr->tunnel_pos, true);
        }
    }
}

static bool make_centers(CreatureEntity &creature, DungeonData *dd_ptr, const DungeonDefinition &dungeon, dt_type *dt_ptr)
{
    dd_ptr->tunnel_fail_count = 0;
    dd_ptr->door_n = 0;
    dd_ptr->tunnel_pos = dd_ptr->centers[dd_ptr->cent_n - 1];
    for (size_t i = 0; i < dd_ptr->cent_n; i++) {
        if (!decide_tunnel_planned_site(creature, dd_ptr, dungeon, dt_ptr, i)) {
            return false;
        }

        make_tunnels(creature, dd_ptr);
        make_walls(creature, dd_ptr, dungeon, dt_ptr);
        dd_ptr->tunnel_pos = dd_ptr->centers[i];
    }

    return true;
}

static void make_doors(CreatureEntity &creature, DungeonData *dd_ptr, dt_type *dt_ptr)
{
    for (size_t i = 0; i < dd_ptr->door_n; i++) {
        dd_ptr->tunnel_pos = dd_ptr->doors[i];
        for (const auto &d : Direction::directions_4()) {
            try_door(creature, dt_ptr, dd_ptr->tunnel_pos + d.vec());
        }
    }
}

/*!
 * @brief 部屋の無いフロアで、通路の起点と終点になる点を無作為に決める
 * @details 点は必ず外周の内側から選ぶ。通路は外周の内側にしか掘れないので、
 *          四隅を起点にすると build_tunnel() がどの方向へも進めず無限ループになり、
 *          外周を終点にすると決して届かない。
 */
static void make_only_tunnel_points(const FloorType &floor, DungeonData *dd_ptr)
{
    int point_num = (floor.width * floor.height) / 200 + randint1(3);
    dd_ptr->cent_n = point_num;
    for (int i = 0; i < point_num; i++) {
        dd_ptr->centers[i].y = rand_range(1, floor.height - 2);
        dd_ptr->centers[i].x = rand_range(1, floor.width - 2);
    }
}

/*!
 * @brief 対向配置階段 (`POLARIZED_STAIRS`) が有効なら、下り階段を寄せる辺を抽選する
 * @param dungeon ダンジョン定義への参照
 * @return 寄せる辺。無効なら tl::nullopt
 * @details 上り階段はこの正反対の辺へ寄せる。辺はフロアごとに抽選するので、
 *          同じダンジョンでも毎回向きが変わる。
 */
static tl::optional<FloorEdge> decide_polarized_stair_edge(const DungeonDefinition &dungeon)
{
    if (dungeon.flags.has_not(DungeonFeatureType::POLARIZED_STAIRS)) {
        return tl::nullopt;
    }

    return choose_random_floor_edge();
}

static bool make_one_floor(CreatureEntity &creature, DungeonData *dd_ptr, const DungeonDefinition &dungeon)
{
    auto &floor = *creature.get_floor();
    if (dungeon.flags.has(DungeonFeatureType::NO_ROOM)) {
        make_only_tunnel_points(floor, dd_ptr);
    } else {
        if (!generate_rooms(creature, dd_ptr)) {
            dd_ptr->why = _("部屋群の生成に失敗", "Failed to generate rooms");
            return false;
        }
    }

    place_cave_contents(creature, dd_ptr, dungeon);
    dt_type tmp_dt;
    dt_type *dt_ptr = initialize_dt_type(&tmp_dt);
    if (!make_centers(creature, dd_ptr, dungeon, dt_ptr)) {
        return false;
    }

    dt_ptr = initialize_dt_type(&tmp_dt);
    if (!make_centers(creature, dd_ptr, dungeon, dt_ptr)) {
        return false;
    }

    // 通路の過剰生成処理
    if (!dungeon.flags.has(DungeonFeatureType::NO_TUNNEL) && one_in_(8)) {
        int num = randint1((floor.width * floor.height) / 500);
        if (one_in_(2)) {
            num /= 2;
        }
        if (one_in_(2)) {
            num /= 3;
        }
        for (int i = 0; i < num; i++) {
            dt_ptr = initialize_dt_type(&tmp_dt);
            if (!make_centers(creature, dd_ptr, dungeon, dt_ptr)) {
                return false;
            }
        }
    }

    make_doors(creature, dd_ptr, dt_ptr);
    const auto &terrains = TerrainList::get_instance();

    // 対向配置階段: 下り階段を 1 辺へ、上り階段をその正反対の辺へ寄せる。
    // 通路の配置処理には手を付けないので、両者は既存の通路網で結ばれる。
    const auto edge_down_stairs = decide_polarized_stair_edge(dungeon);
    const auto edge_up_stairs = edge_down_stairs ? tl::make_optional(get_opposite_edge(*edge_down_stairs)) : tl::nullopt;
    if (!alloc_stairs(creature, terrains.get_terrain_id(TerrainTag::DOWN_STAIR), Dice::roll(std::max(floor.width * floor.height / 4000, 1), 3), 3, edge_down_stairs)) {
        dd_ptr->why = _("下り階段生成に失敗", "Failed to generate down stairs.");
        return false;
    }

    if (!alloc_stairs(creature, terrains.get_terrain_id(TerrainTag::UP_STAIR), Dice::roll(std::max(floor.width * floor.height / 4000, 1), 3), 3, edge_up_stairs)) {
        dd_ptr->why = _("上り階段生成に失敗", "Failed to generate up stairs.");
        return false;
    }

    // ポータルは「どちらの辺へ寄せるか」の意味を持たないので従来どおりフロア全体へ置く。
    if (one_in_(3)) {
        const auto portal_num = randint1(2);
        if (!alloc_stairs(creature, terrains.get_terrain_id(TerrainTag::PORTAL), portal_num, 3)) {
            // ポータル配置失敗は警告のみで処理継続
            msg_print_wizard(creature, CHEAT_DUNGEON, _("ポータル生成に失敗", "Failed to generate portals."));
        }

        assign_portal_destinations(floor);
    }

    return true;
}

static bool switch_making_floor(CreatureEntity &creature, DungeonData *dd_ptr, const DungeonDefinition &dungeon)
{
    if (dungeon.flags.has(DungeonFeatureType::MAZE)) {
        const auto &floor = *creature.get_floor();
        build_maze_vault(creature, { floor.height / 2 - 1, floor.width / 2 - 1 }, { floor.height - 4, floor.width - 4 }, false);
        const auto &terrains = TerrainList::get_instance();
        const auto edge_down_stairs = decide_polarized_stair_edge(dungeon);
        const auto edge_up_stairs = edge_down_stairs ? tl::make_optional(get_opposite_edge(*edge_down_stairs)) : tl::nullopt;
        if (!alloc_stairs(creature, terrains.get_terrain_id(TerrainTag::DOWN_STAIR), rand_range(2, 3), 3, edge_down_stairs)) {
            dd_ptr->why = _("迷宮ダンジョンの下り階段生成に失敗", "Failed to alloc up stairs in maze dungeon.");
            return false;
        }

        if (!alloc_stairs(creature, terrains.get_terrain_id(TerrainTag::UP_STAIR), 1, 3, edge_up_stairs)) {
            dd_ptr->why = _("迷宮ダンジョンの上り階段生成に失敗", "Failed to alloc down stairs in maze dungeon.");
            return false;
        }

        // 迷宮ダンジョンでもポータル配置処理（1/3の確率で1～2個配置）
        if (one_in_(3)) {
            const auto portal_num = randint1(2);
            if (!alloc_stairs(creature, terrains.get_terrain_id(TerrainTag::PORTAL), portal_num, 3)) {
                // ポータル配置失敗は警告のみで処理継続
                msg_print_wizard(creature, CHEAT_DUNGEON, _("迷宮ダンジョンのポータル生成に失敗", "Failed to generate portals in maze dungeon."));
            }

            assign_portal_destinations(*creature.get_floor());
        }

        return true;
    }

    if (!make_one_floor(creature, dd_ptr, dungeon)) {
        return false;
    }

    return true;
}

static void make_aqua_streams(CreatureEntity &creature, DungeonData *dd_ptr, const DungeonDefinition &dungeon)
{
    if (dd_ptr->laketype != 0) {
        return;
    }

    for (const auto &stream : dungeon.streams) {
        if (stream.terrain_id <= 0) {
            continue;
        }
        for (auto i = 0; i < stream.count; i++) {
            build_streamer(creature, stream.terrain_id, stream.chance);
        }
    }
}

/*!
 * @brief マスにフロア端用の永久壁を配置する / Set boundary mimic and add "solid" perma-wall
 * @param grid 永久壁を配置したいグリッドへの参照
 */
static void place_bound_perm_wall(CreatureEntity &creature, Grid &grid)
{
    if (bound_walls_perm) {
        grid.mimic = 0;
        place_grid(creature, grid, GB_SOLID_PERM);
        return;
    }

    const auto &terrain = grid.get_terrain();
    if (terrain.flags.has_any_of({ TerrainCharacteristics::HAS_GOLD, TerrainCharacteristics::HAS_ITEM }) && terrain.flags.has_not(TerrainCharacteristics::SECRET)) {
        grid.feat = creature.get_floor()->get_dungeon_definition().convert_terrain_id(grid.feat, TerrainCharacteristics::ENSECRET);
    }

    grid.mimic = grid.feat;
    place_grid(creature, grid, GB_SOLID_PERM);
}

static void make_perm_walls(CreatureEntity &creature)
{
    auto &floor = *creature.get_floor();
    floor.get_area().each_edge([&](const Pos2D &pos) {
        place_bound_perm_wall(creature, floor.get_grid(pos));
    });
}

static bool check_place_necessary_objects(CreatureEntity &creature, DungeonData *dd_ptr)
{
    const auto p_pos = new_player_spot(creature);
    if (!p_pos) {
        dd_ptr->why = _("プレイヤー配置に失敗", "Failed to place a creature");
        return false;
    }

    creature.set_position(*p_pos);
    if (!place_quest_monsters(creature)) {
        dd_ptr->why = _("クエストモンスター配置に失敗", "Failed to place a quest monster");
        return false;
    }

    return true;
}

static void decide_dungeon_data_allocation(CreatureEntity &creature, DungeonData *dd_ptr, const DungeonDefinition &dungeon)
{
    const auto &floor = *creature.get_floor();
    dd_ptr->alloc_object_num = floor.dun_level / 3 + 5;
    if (dd_ptr->alloc_object_num > 30) {
        dd_ptr->alloc_object_num = 30;
    }

    if (one_in_(12)) {
        dd_ptr->alloc_object_num += randint1(50);
    }

    dd_ptr->alloc_monster_num = dungeon.min_monster_count_on_floor * dungeon.monster_rate / 100;
    if (floor.height >= MAX_HGT && floor.width >= MAX_WID) {
        return;
    }

    int small_tester = dd_ptr->alloc_monster_num * dungeon.monster_rate / 100;
    dd_ptr->alloc_monster_num = (dd_ptr->alloc_monster_num * floor.height) / MAX_HGT;
    dd_ptr->alloc_monster_num = (dd_ptr->alloc_monster_num * floor.width) / MAX_WID;
    dd_ptr->alloc_monster_num *= DUNGEON_MONSTER_MULTIPLE;
    dd_ptr->alloc_monster_num += 1;
    if (dd_ptr->alloc_monster_num > small_tester) {
        dd_ptr->alloc_monster_num = small_tester;
    } else {
        msg_print_wizard(creature, CHEAT_DUNGEON, _("モンスター数基本値を {} から {} に減らします", "Reduced monsters base from {} to {}"), small_tester,
            dd_ptr->alloc_monster_num);
    }
}

/*!
 * @brief クリーチャーパーティの中心に使える座標を決める
 * @param floor フロアへの参照
 * @return モンスターを配置できる座標。見つからなければnullopt
 * @details 一様乱数の座標をそのまま中心に使ってはいけない。フロアの大半は岩盤で、
 *          `mon_scatter()` は中心からの `projectable()` を要求するため、岩盤の中を
 *          引くと候補が全滅し 1 体も置けないまま失敗する (実測では選ばれた
 *          パーティがほぼ毎回配置に失敗していた)。`alloc_monster()` が使う
 *          `decide_monster_allocation_position()` と同じく、配置可能な床を
 *          引くまで振り直す。
 */
static tl::optional<Pos2D> decide_creature_party_center(const FloorType &floor)
{
    for (auto attempts_left = 10000; attempts_left > 0; attempts_left--) {
        const Pos2D pos(randint0(floor.height), randint0(floor.width));
        const auto can_place = floor.is_underground() ? floor.can_generate_monster_at(pos) : floor.is_empty_at(pos);
        if (can_place) {
            return pos;
        }
    }

    return tl::nullopt;
}

static bool allocate_dungeon_data(CreatureEntity &creature, DungeonData *dd_ptr, const DungeonDefinition &dungeon)
{
    dd_ptr->alloc_monster_num += randint1(8);
    auto &floor = *creature.get_floor();

    for (dd_ptr->alloc_monster_num = dd_ptr->alloc_monster_num + dd_ptr->alloc_object_num; dd_ptr->alloc_monster_num > 0; dd_ptr->alloc_monster_num--) {
        if (one_in_(30)) {
            // パーティの中心は「モンスターを配置できる床」から選ぶ
            const auto pos_center = decide_creature_party_center(floor);
            if (pos_center && alloc_creature_party(creature, *pos_center)) {
                // パーティ生成に成功した場合、このイテレーションをスキップ
                continue;
            }
        }

        // 通常のモンスター生成
        (void)alloc_monster(creature, 0, PM_ALLOW_SLEEP, summon_specific);
    }

    alloc_object(creature, ALLOC_SET_BOTH, ALLOC_TYP_TRAP, randint1(dd_ptr->alloc_object_num * dungeon.trap_rate / 100));
    if (dungeon.flags.has_not(DungeonFeatureType::NO_CAVE)) {
        alloc_object(creature, ALLOC_SET_CORR, ALLOC_TYP_RUBBLE, randint1(dd_ptr->alloc_object_num));
    }

    if (floor.is_entering_dungeon() && floor.dun_level > 1) {
        floor.object_level = 1;
    }

    constexpr auto alloc_room = 45;
    alloc_object(creature, ALLOC_SET_ROOM, ALLOC_TYP_OBJECT, randnor(alloc_room, 3));
    constexpr auto alloc_item = 15;
    alloc_object(creature, ALLOC_SET_BOTH, ALLOC_TYP_OBJECT, randnor(alloc_item, 3));
    constexpr auto alloc_gold = 15;
    alloc_object(creature, ALLOC_SET_BOTH, ALLOC_TYP_GOLD, randnor(alloc_gold, 3));

    // 特定階層でのダイスベースアイテム生成
    alloc_specific_floor_items(creature);

    floor.object_level = floor.base_level;
    if (alloc_guardian(creature, true)) {
        return true;
    }

    dd_ptr->why = _("ダンジョンの主配置に失敗", "Failed to place a dungeon guardian");
    return false;
}

static void decide_grid_glowing(FloorType &floor, DungeonData *dd_ptr, const DungeonDefinition &dungeon)
{
    constexpr auto chanle_wholly_dark = 5;
    auto is_empty_or_dark = dd_ptr->empty_level;
    is_empty_or_dark &= !one_in_(chanle_wholly_dark) || (randint1(100) > floor.dun_level);
    is_empty_or_dark &= dungeon.flags.has_not(DungeonFeatureType::DARKNESS);
    is_empty_or_dark = dungeon.flags.has(DungeonFeatureType::ALWAYS_LIGHT);
    if (!is_empty_or_dark) {
        return;
    }

    for (const auto &pos : floor.get_area()) {
        floor.get_grid(pos).add_info(CAVE_GLOW);
    }
}

/*!
 * @brief ダンジョンID・レベルから地形生成用のシード値を計算する
 * @param dungeon_id ダンジョンID
 * @param dun_level ダンジョン階層
 * @return 計算されたシード値
 * @details 同じダンジョンの同じ階層では常に同じシード値を返す。
 * std::hashを使用してダンジョンIDとレベルを組み合わせたシード値を生成する。
 */
uint32_t calculate_terrain_seed(int dungeon_id, int dun_level)
{
    // ダンジョンIDとレベルを64ビット値に結合
    uint64_t combined = (static_cast<uint64_t>(dungeon_id) << 32) | static_cast<uint32_t>(dun_level);

    // std::hashでハッシュ値を計算
    std::hash<uint64_t> hasher;
    uint64_t hash_value = hasher(combined);

    // 32ビットに圧縮（上位32ビットと下位32ビットをXOR）
    return static_cast<uint32_t>((hash_value >> 32) ^ (hash_value & 0xFFFFFFFF));
}

/*!
 * @brief ダンジョン生成のメインルーチン
 * @param creature クリーチャーへの参照
 * @param seed 乱数の種（オプショナル）。指定された場合は固定ダンジョンを生成
 * @return ダンジョン生成が全て無事に成功したらnullopt、何かエラーがあったらその文字列
 */
tl::optional<std::string> cave_gen(CreatureEntity &creature, tl::optional<uint32_t> seed)
{
    // 乱数種の保存と復元用
    std::array<uint32_t, xso::rng32::word_count()> original_state{};
    bool seed_was_fixed = false;

    // 乱数種が指定された場合は固定
    if (seed) {
        auto &rng = AngbandSystem::get_instance().get_rng();
        rng.get_state(original_state.begin()); // 現在の乱数状態を保存
        rng = xso::rng32(*seed); // 指定された種で乱数を初期化
        seed_was_fixed = true;
        msg_print_wizard(creature, CHEAT_DUNGEON,
            _("乱数種を固定してダンジョンを生成: 0x{:08X}", "Generating dungeon with fixed seed: 0x{:08X}"),
            *seed);
    }

    auto &floor = *creature.get_floor();
    floor.reset_lite_area();
    get_mon_num_prep_enum(creature, floor.get_monrace_hook());

    // 鉄獄（ANGBAND）では一定確率で他のダンジョンの生成処理を使用
    constexpr auto chance_random_dungeon = 10; // 10%の確率
    if (floor.dungeon_id == DungeonId::ANGBAND && one_in_(chance_random_dungeon)) {
        if (auto random_dungeon_id = select_random_non_beginner_dungeon()) {
            floor.dungeon_generated_id = *random_dungeon_id;
            msg_print_wizard(creature, CHEAT_DUNGEON,
                fmt::format(_("鉄獄で他ダンジョンの生成処理を使用: {}", "Using random dungeon generation in Angband: {}"),
                    floor.get_generated_dungeon_definition().name));
        } else {
            floor.dungeon_generated_id = floor.dungeon_id;
        }
    } else {
        floor.dungeon_generated_id = floor.dungeon_id;
    }

    DungeonData dd({ floor.height, floor.width });
    auto &dungeon = floor.get_generated_dungeon_definition();
    floor.allianceID = dungeon.alliance_idx;

    constexpr auto chance_empty_floor = 24;
    if (ironman_force_arena_floor || (dungeon.flags.has(DungeonFeatureType::ARENA) && (allow_arena_floor && one_in_(chance_empty_floor)))) {
        dd.empty_level = true;
        msg_print_wizard(creature, CHEAT_DUNGEON, _("アリーナレベルを生成。", "Arena level."));
    }

    // ALWAY_ARENAフラグがある場合は常にアリーナ地形にする
    if (dungeon.flags.has(DungeonFeatureType::ALWAY_ARENA)) {
        dd.empty_level = true;
        msg_print_wizard(creature, CHEAT_DUNGEON, _("常時アリーナレベルを生成。", "Always arena level."));
    }

    check_arena_floor(creature, &dd);
    gen_caverns_and_lakes(creature, dungeon, &dd);
    if (!switch_making_floor(creature, &dd, dungeon)) {
        // 乱数状態を復元
        if (seed_was_fixed) {
            AngbandSystem::get_instance().get_rng().seed(original_state.cbegin(), original_state.cend());
        }
        return dd.why;
    }

    make_aqua_streams(creature, &dd, dungeon);
    make_perm_walls(creature);
    apply_terrain_generation_changes(floor);

    // 環状水路の生成（WATERWAYフラグを持つダンジョンで1/8の確率）
    constexpr int waterway_chance = 8;
    if (dungeon.flags.has(DungeonFeatureType::WATERWAY) && one_in_(waterway_chance) && !dd.empty_level) {
        generate_circular_waterway(creature);
        msg_print_wizard(creature, CHEAT_DUNGEON, _("環状水路を生成。", "Circular waterway generated."));
    }

    // 地形生成完了後、モンスター・アイテム配置前に左右対称化
    constexpr int symmetric_chance = 25;
    if (one_in_(symmetric_chance)) {
        make_symmetric_floor(floor);
        msg_print_wizard(creature, CHEAT_DUNGEON, _("シンメトリックなフロアを生成。", "Symmetric floor generated."));
    }

    if (!check_place_necessary_objects(creature, &dd)) {
        // 乱数状態を復元
        if (seed_was_fixed) {
            AngbandSystem::get_instance().get_rng().seed(original_state.cbegin(), original_state.cend());
        }
        return dd.why;
    }

    // VESTIGEフラグを持つダンジョンで地形をランダムに差し替える
    if (dungeon.flags.has(DungeonFeatureType::VESTIGE)) {
        apply_vestige_terrain_replacement(creature);
    }

    // 時空崩壊度に応じて虚空地形を配置
    apply_void_terrain_placement(creature);

    // ★地形生成完了：ここで乱数状態を復元し、以降のモンスター/アイテム配置は元の乱数で実行★
    if (seed_was_fixed) {
        AngbandSystem::get_instance().get_rng().seed(original_state.cbegin(), original_state.cend());
        msg_print_wizard(creature, CHEAT_DUNGEON,
            _("地形生成完了、乱数状態を復元してモンスター/アイテム配置へ",
                "Terrain generation complete, restoring RNG for monster/item placement"));
    }

    decide_dungeon_data_allocation(creature, &dd, dungeon);
    if (!allocate_dungeon_data(creature, &dd, dungeon)) {
        return dd.why;
    }

    decide_grid_glowing(floor, &dd, dungeon);

    return tl::nullopt;
}

/*!
 * @brief VESTIGEフラグを持つダンジョンで地形をランダムに差し替える
 * @param creature クリーチャーへの参照
 * @details フロア全体を走査し、4%の確率でPERMANENTフラグを持たない地形をランダムに差し替える
 */
void apply_vestige_terrain_replacement(CreatureEntity &creature)
{
    auto &floor = *creature.get_floor();
    auto &terrains = TerrainList::get_instance();

    // PERMANENTフラグを持たない地形IDのリストを作成
    std::vector<int> replaceable_terrain_ids;
    for (const auto &terrain : terrains) {
        if (terrain.flags.has_not(TerrainCharacteristics::PERMANENT)) {
            replaceable_terrain_ids.push_back(terrain.idx);
        }
    }

    if (replaceable_terrain_ids.empty()) {
        return; // 差し替え可能な地形がない場合は何もしない
    }

    // フロア全体を走査して地形を差し替え
    constexpr int replacement_chance = 25; // 4% = 1/25
    int replacement_count = 0;

    for (const auto &pos : floor.get_area()) {
        auto &grid = floor.get_grid(pos);
        const auto &current_terrain = terrains.get_terrain(grid.feat);

        // PERMANENTフラグを持つ地形はスキップ
        if (current_terrain.flags.has(TerrainCharacteristics::PERMANENT)) {
            continue;
        }

        // 4%の確率で地形を差し替え
        if (one_in_(replacement_chance)) {
            const auto terrain = rand_choice(replaceable_terrain_ids);
            set_terrain_id_to_grid(creature, pos, static_cast<short>(terrain));
            replacement_count++;
        }
    }

    msg_print_wizard(creature, CHEAT_DUNGEON,
        fmt::format(_("VESTIGE効果: {}箇所の地形を差し替えました", "VESTIGE effect: Replaced {} terrain features"),
            replacement_count));
}

/*!
 * @brief 時空崩壊度に応じて虚空地形を配置する
 * @param creature クリーチャーへの参照
 * @details 時空崩壊度が70%を超えると、線形的に増加する確率で地形を虚空に置き換える
 */
void apply_void_terrain_placement(CreatureEntity &creature)
{
    // 時空崩壊度が70%（70,000,000百万分率）を超えているかチェック
    const int32_t collapse_threshold = 70000000; // 70%
    if (wc_ptr->collapse_degree <= collapse_threshold) {
        return;
    }

    auto &floor = *creature.get_floor();
    auto &terrains = TerrainList::get_instance();

    // 時空崩壊度から配置率を計算
    // 70%時点で3%、100%時点で30%まで線形的に増加
    const int32_t excess_collapse = wc_ptr->collapse_degree - collapse_threshold;
    const int32_t max_excess = 100000000 - collapse_threshold; // 30%分の範囲

    // 配置率を計算（3%～30%の範囲で線形補間）
    int placement_rate_percent = 3 + (27 * excess_collapse / max_excess); // 3%～30%

    // 上限チェック
    if (placement_rate_percent > 30) {
        placement_rate_percent = 30;
    }

    // ゼロ除算回避
    if (placement_rate_percent <= 0) {
        placement_rate_percent = 1;
    }

    const int placement_chance = 100 / placement_rate_percent; // 確率の逆数

    // 虚空地形のID (VOID_ZONE = 236)
    constexpr int void_terrain_id = 236;

    int placement_count = 0;

    // フロア全体を走査して地形を虚空に置き換え
    for (const auto &pos : floor.get_area()) {
        auto &grid = floor.get_grid(pos);
        const auto &current_terrain = terrains.get_terrain(grid.feat);

        // PERMANENTフラグを持つ地形はスキップ
        if (current_terrain.flags.has(TerrainCharacteristics::PERMANENT)) {
            continue;
        }

        // 計算された確率で地形を虚空に置き換え
        if (one_in_(placement_chance)) {
            set_terrain_id_to_grid(creature, pos, void_terrain_id);
            placement_count++;
        }
    }

    msg_print_wizard(creature, CHEAT_DUNGEON,
        fmt::format(_("時空崩壊効果: {}箇所を虚空地形に置き換えました（崩壊度: {}.{:06}%、配置率: {}%）",
                        "World collapse effect: Replaced {} terrain features with void (collapse: {}.{:06}%, rate: {}%)"),
            placement_count,
            wc_ptr->collapse_degree / 1000000, wc_ptr->collapse_degree % 1000000,
            placement_rate_percent));
}
