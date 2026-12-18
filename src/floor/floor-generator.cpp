/*!
 * @brief ダンジョンの生成 / Dungeon generation
 * @date 2014/01/04
 * @author
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke\n
 * This software may be copied and distributed for educational, research,\n
 * and not for profit purposes provided that this copyright and statement\n
 * are included in all such copies.  Other copyrights may also apply.\n
 * 2014 Deskull rearranged comment for Doxygen. \n
 */

#include "floor/floor-generator.h"
#include "dungeon/dungeon-flag-types.h"
#include "dungeon/quest.h"
#include "floor/cave-generator.h"
#include "floor/fixed-map-generator.h"
#include "floor/floor-base-definitions.h"
#include "floor/floor-events.h"
#include "floor/floor-save.h" //!< @todo precalc_cur_num_of_pet() が依存している、違和感.
#include "floor/floor-util.h"
#include "floor/object-allocator.h"
#include "floor/wild.h"
#include "game-option/birth-options.h"
#include "game-option/cheat-types.h"
#include "game-option/game-play-options.h"
#include "game-option/play-record-options.h"
#include "grid/grid.h"
#include "io/write-diary.h"
#include "market/arena-entry.h"
#include "monster-floor/monster-generator.h"
#include "monster-floor/monster-remover.h"
#include "monster-floor/place-monster-types.h"
#include "monster/monster-flag-types.h"
#include "monster/monster-status-setter.h"
#include "monster/monster-status.h"
#include "monster/monster-timed-effects.h"
#include "monster/monster-update.h"
#include "monster/monster-util.h"
#include "rumor/rumor-definition.h"
#include "rumor/rumor-rarity.h"
#include "rumor/rumor-service.h"
#include "system/angband-system.h"
#include "system/building-type-definition.h"
#include "system/creature-entity.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/dungeon-list.h"
#include "system/dungeon/quest-definition.h"
#include "system/dungeon/quest-fixed-map.h"
#include "system/enums/terrain/terrain-tag.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/terrain/terrain-definition.h"
#include "system/terrain/terrain-list.h"
#include "term/z-rand.h"
#include "util/bit-flags-calculator.h"
#include "view/display-messages.h"
#include "window/main-window-util.h"
#include "wizard/wizard-messages.h"
#include "world/world.h"
#include <algorithm>
#include <array>
#include <stack>

/*!
 * @brief 闘技場用のアリーナ地形を作成する / Builds the on_defeat_arena_monster after it is entered -KMW-
 * @param creature クリーチャーへの参照
 */
static Pos2D build_arena(CreatureEntity &creature)
{

    const auto yval = ARENA_HGT / 2;
    const auto xval = ARENA_WID / 2;
    const auto y_height = yval - 15;
    const auto y_depth = yval + 15;
    const auto x_left = xval - 15;
    const auto x_right = xval + 15;
    auto &floor = *creature.get_floor();
    for (auto y = y_height; y <= y_height + 5; y++) {
        for (auto x = x_left; x <= x_right; x++) {
            const Pos2D pos(y, x);
            place_bold(creature, pos.y, pos.x, GB_EXTRA_PERM);
            floor.get_grid(pos).info |= (CAVE_GLOW | CAVE_MARK);
        }
    }

    for (auto y = y_depth; y >= y_depth - 5; y--) {
        for (auto x = x_left; x <= x_right; x++) {
            const Pos2D pos(y, x);
            place_bold(creature, pos.y, pos.x, GB_EXTRA_PERM);
            floor.get_grid(pos).info |= (CAVE_GLOW | CAVE_MARK);
        }
    }

    for (auto x = x_left; x <= x_left + 5; x++) {
        for (auto y = y_height; y <= y_depth; y++) {
            const Pos2D pos(y, x);
            place_bold(creature, pos.y, pos.x, GB_EXTRA_PERM);
            floor.get_grid(pos).info |= (CAVE_GLOW | CAVE_MARK);
        }
    }

    for (auto x = x_right; x >= x_right - 5; x--) {
        for (auto y = y_height; y <= y_depth; y++) {
            const Pos2D pos(y, x);
            place_bold(creature, pos.y, pos.x, GB_EXTRA_PERM);
            floor.get_grid(pos).info |= (CAVE_GLOW | CAVE_MARK);
        }
    }

    // 柱っぽいもの
    place_bold(creature, y_height + 6, x_left + 18, GB_EXTRA_PERM);
    floor.get_grid({ y_height + 6, x_left + 18 }).info |= CAVE_GLOW | CAVE_MARK;
    place_bold(creature, y_depth - 6, x_left + 18, GB_EXTRA_PERM);
    floor.get_grid({ y_depth - 6, x_left + 18 }).info |= CAVE_GLOW | CAVE_MARK;
    place_bold(creature, y_height + 6, x_right - 18, GB_EXTRA_PERM);
    floor.get_grid({ y_height + 6, x_right - 18 }).info |= CAVE_GLOW | CAVE_MARK;
    place_bold(creature, y_depth - 6, x_right - 18, GB_EXTRA_PERM);
    floor.get_grid({ y_depth - 6, x_right - 18 }).info |= CAVE_GLOW | CAVE_MARK;

    place_bold(creature, y_height + 9, x_left + 21, GB_EXTRA_PERM);
    floor.get_grid({ y_height + 9, x_left + 21 }).info |= CAVE_GLOW | CAVE_MARK;
    place_bold(creature, y_depth - 9, x_left + 21, GB_EXTRA_PERM);
    floor.get_grid({ y_depth - 9, x_left + 21 }).info |= CAVE_GLOW | CAVE_MARK;
    place_bold(creature, y_height + 9, x_right - 21, GB_EXTRA_PERM);
    floor.get_grid({ y_height + 9, x_right - 21 }).info |= CAVE_GLOW | CAVE_MARK;
    place_bold(creature, y_depth - 9, x_right - 21, GB_EXTRA_PERM);
    floor.get_grid({ y_depth - 9, x_right - 21 }).info |= CAVE_GLOW | CAVE_MARK;

    const Pos2D pos(y_height + 10, xval);
    auto &grid = floor.get_grid(pos);
    grid.feat = TerrainList::get_instance().get_terrain_id("ARENA_GATE");
    grid.info |= CAVE_GLOW | CAVE_MARK;
    return pos;
}

/*!
 * @brief 挑戦時闘技場への入場処理
 * @param creature クリーチャーへの参照
 * @details 互換性のため、『森トロル』など地上と闘技場の両方に出現するユニークを撃破した際の不戦勝処理を残している
 * @todo v3.0正式版リリース以降に上記を削除する
 */
static void generate_challenge_arena(CreatureEntity &creature)
{

    auto &floor = *creature.get_floor();
    floor.height = ARENA_HGT;
    floor.width = ARENA_WID;
    for (auto y = 0; y < MAX_HGT; y++) {
        for (auto x = 0; x < MAX_WID; x++) {
            place_bold(creature, y, x, GB_SOLID_PERM);
            floor.get_grid({ y, x }).add_info(CAVE_GLOW | CAVE_MARK);
        }
    }

    for (auto y = 1; y < ARENA_HGT - 1; y++) {
        for (auto x = 1; x < ARENA_WID - 1; x++) {
            floor.get_grid({ y, x }).set_terrain_id(TerrainTag::FLOOR);
        }
    }

    const auto pos = build_arena(creature);
    if (!creature.try_set_position(pos)) {
        return;
    }

    auto &entries = ArenaEntryList::get_instance();
    const auto &monrace = entries.get_monrace();
    if (place_specific_monster(creature, creature.y + 5, creature.x, monrace.idx, PM_NO_KAGE | PM_NO_PET)) {
        return;
    }

    AngbandWorld::get_instance().set_arena(true);
    entries.increment_entry();
    msg_print(_("相手は欠場した。あなたの不戦勝だ。", "The enemy is unable to appear. You won by default."));
}

/*!
 * @brief モンスター闘技場のフロア生成 / Builds the on_defeat_arena_monster after it is entered -KMW-
 * @param creature クリーチャーへの参照
 */
static Pos2D build_battle(CreatureEntity &creature)
{

    const auto yval = MELEE_ARENA_HGT / 2;
    const auto xval = MELEE_ARENA_WID / 2;
    const auto y_height = yval - 15;
    const auto y_depth = yval + 15;
    const auto x_left = xval - 32;
    const auto x_right = xval + 32;
    auto &floor = *creature.get_floor();
    for (auto y = y_height; y <= y_height + 5; y++) {
        for (auto x = x_left; x <= x_right; x++) {
            const Pos2D pos(y, x);
            place_bold(creature, pos.y, pos.x, GB_EXTRA_PERM);
            floor.get_grid(pos).info |= (CAVE_GLOW | CAVE_MARK);
        }
    }

    for (auto y = y_depth; y >= y_depth - 3; y--) {
        for (auto x = x_left; x <= x_right; x++) {
            const Pos2D pos(y, x);
            place_bold(creature, pos.y, pos.x, GB_EXTRA_PERM);
            floor.get_grid(pos).info |= (CAVE_GLOW | CAVE_MARK);
        }
    }

    for (auto x = x_left; x <= x_left + 17; x++) {
        for (auto y = y_height; y <= y_depth; y++) {
            const Pos2D pos(y, x);
            place_bold(creature, pos.y, pos.x, GB_EXTRA_PERM);
            floor.get_grid(pos).info |= (CAVE_GLOW | CAVE_MARK);
        }
    }

    for (auto x = x_right; x >= x_right - 17; x--) {
        for (auto y = y_height; y <= y_depth; y++) {
            const Pos2D pos(y, x);
            place_bold(creature, pos.y, pos.x, GB_EXTRA_PERM);
            floor.get_grid(pos).info |= (CAVE_GLOW | CAVE_MARK);
        }
    }

    place_bold(creature, y_height + 6, x_left + 18, GB_EXTRA_PERM);
    floor.get_grid({ y_height + 6, x_left + 18 }).info |= CAVE_GLOW | CAVE_MARK;
    place_bold(creature, y_depth - 4, x_left + 18, GB_EXTRA_PERM);
    floor.get_grid({ y_depth - 4, x_left + 18 }).info |= CAVE_GLOW | CAVE_MARK;
    place_bold(creature, y_height + 6, x_right - 18, GB_EXTRA_PERM);
    floor.get_grid({ y_height + 6, x_right - 18 }).info |= CAVE_GLOW | CAVE_MARK;
    place_bold(creature, y_depth - 4, x_right - 18, GB_EXTRA_PERM);
    floor.get_grid({ y_depth - 4, x_right - 18 }).info |= CAVE_GLOW | CAVE_MARK;

    for (auto y = y_height + 1; y <= y_height + 5; y++) {
        for (auto x = x_left + 20 + 2 * (y_height + 5 - y); x <= x_right - 20 - 2 * (y_height + 5 - y); x++) {
            floor.get_grid({ y, x }).set_terrain_id(TerrainTag::PERMANENT_GLASS_WALL);
        }
    }

    const Pos2D pos(y_height + 1, xval);
    floor.get_grid(pos).feat = TerrainList::get_instance().get_terrain_id("BUILDING_3");
    floor.get_grid(pos).info |= CAVE_GLOW | CAVE_MARK;
    return pos;
}

/*!
 * @brief モンスター闘技場への導入処理 / Town logic flow for generation of on_defeat_arena_monster -KMW-
 */
static void generate_gambling_arena(CreatureEntity &creature)
{

    auto &floor = *creature.get_floor();
    floor.height = MELEE_ARENA_HGT;
    floor.width = MELEE_ARENA_WID;
    for (auto y = 0; y < MAX_HGT; y++) {
        for (auto x = 0; x < MAX_WID; x++) {
            const Pos2D pos(y, x);
            place_bold(creature, y, x, GB_SOLID_PERM);
            floor.get_grid(pos).info |= (CAVE_GLOW | CAVE_MARK);
        }
    }

    // 闘技場は中央から上下 15 マス・左右 32 マスの範囲 (build_battle() と同じ) に作る
    for (Pos2D pos_arena(MELEE_ARENA_HGT / 2 - 15, 0); pos_arena.y <= MELEE_ARENA_HGT / 2 + 15; pos_arena.y++) {
        for (pos_arena.x = MELEE_ARENA_WID / 2 - 32; pos_arena.x <= MELEE_ARENA_WID / 2 + 32; pos_arena.x++) {
            floor.get_grid(pos_arena).set_terrain_id(TerrainTag::FLOOR);
        }
    }

    const auto pos = build_battle(creature);
    if (!creature.try_set_position(pos)) {
        return;
    }

    const auto &melee_arena = MeleeArena::get_instance();
    for (auto i = 0; i < NUM_GLADIATORS; i++) {
        const auto &gladiator = melee_arena.get_gladiator(i);
        const Pos2D m_pos(creature.y + 8 + (i / 2) * 4, creature.x - 2 + (i % 2) * 4);
        constexpr auto mode = PM_NO_KAGE | PM_NO_PET;
        const auto m_idx = place_specific_monster(creature, m_pos.y, m_pos.x, gladiator.monrace_id, mode);
        if (m_idx > 0) {
            floor.get_monster(*m_idx).set_friendly();
        }
    }

    for (short i = 1; i < floor.m_max; i++) {
        auto &monster = floor.get_monster(i);
        if (!monster.is_valid()) {
            continue;
        }

        monster.set_constant_flags({ MonsterConstantFlagType::MARK, MonsterConstantFlagType::SHOW });
        update_monster(creature, i, false);
    }
}

/*!
 * @brief 固定マップクエストのフロア生成 / Generate a quest level
 * @param creature クリーチャーへの参照
 */
static void generate_fixed_floor(CreatureEntity &creature)
{

    auto &floor = *creature.get_floor();
    for (const auto &pos : floor.get_area()) {
        place_bold(creature, pos.y, pos.x, GB_SOLID_PERM);
    }

    auto &quest = QuestList::get_instance().get_quest(floor.quest_number);
    const auto fixed_map = QuestFixedMapList::get_instance().find(floor.quest_number);
    if (fixed_map) {
        apply_quest_metadata(*fixed_map, quest);
    }

    floor.base_level = quest.level;
    floor.dun_level = floor.base_level;
    floor.object_level = floor.base_level;
    floor.monster_level = floor.base_level;
    if (record_stair) {
        exe_write_diary_quest(creature, DiaryKind::TO_QUEST, floor.quest_number);
    }

    get_mon_num_prep_enum(creature, floor.get_monrace_hook());
    init_flags = INIT_CREATE_DUNGEON;
    if (fixed_map && fixed_map->has_map()) {
        generate_quest_floor_from_json(creature, quest, *fixed_map);
    }
}

/*!
 * @brief ダンジョン時のランダムフロア生成 / Make a real level
 * @param creature クリーチャーへの参照
 * @param seed 乱数の種（オプショナル）。指定された場合は固定ダンジョンを生成
 * @return フロアの生成に成功したらTRUE
 */
static tl::optional<std::string> level_gen(CreatureEntity &creature, tl::optional<uint32_t> seed = tl::nullopt)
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
            _("乱数種を固定してフロア生成: 0x{:08X}", "Generating floor with fixed seed: 0x{:08X}"),
            *seed);
    }

    constexpr auto chance_small_floor = 10;
    auto &floor = *creature.get_floor();
    const auto &dungeon = floor.get_generated_dungeon_definition();
    int level_height, level_width;
    if (dungeon.flags.has(DungeonFeatureType::ALWAY_MAX_SIZE)) {
        level_height = MAX_DUNGEON_HGT / SCREEN_HGT;
        level_width = MAX_DUNGEON_WID / SCREEN_WID;
    } else if (always_small_floor || ironman_smallest_floor || (allow_smallest_floor && !always_large_floor && one_in_(chance_small_floor)) || dungeon.flags.has(DungeonFeatureType::SMALLEST)) {
        level_height = MIN_HGT_MULTIPLE;
        level_width = MIN_WID_MULTIPLE;
        // 鉄人「常に最小フロア」+ 鉄人「常に普通でない部屋」+ NO_VAULT 無し の組み合わせで
        // 1x1 ブロックに VAULT を生成しようとして無限ループに陥るのを回避するため、
        // VAULT が出現可能なら最低 2x1 ブロックを保証する (上流 hengband#5369 相当)。
        if (ironman_smallest_floor && ironman_rooms && dungeon.flags.has_not(DungeonFeatureType::NO_VAULT)) {
            level_height = MIN_HGT_MULTIPLE * 2;
            level_width = MIN_WID_MULTIPLE;
        }
    } else if (always_large_floor) {
        // 常に大きめのフロアを生成する (上流 #5423 相当)。
        // always_small_floor 等の「小さめ」系が優先されるよう、それらより後に判定する。
        level_height = MAX_DUNGEON_HGT / SCREEN_HGT;
        level_width = MAX_DUNGEON_WID / SCREEN_WID;
    } else if (dungeon.flags.has(DungeonFeatureType::BEGINNER)) {
        level_height = MIN_HGT_MULTIPLE * 2;
        level_width = MIN_WID_MULTIPLE * 2;
    } else {
        // 抽選の下限は SMALLEST 系と同じ MIN_*_MULTIPLE。これを下回るフロアは
        // generate_rooms() が「部屋群の生成に失敗」で弾いてサイズごと振り直しになるので、
        // 抽選の段階で作らない。
        constexpr auto min_level_height = MIN_HGT_MULTIPLE;
        constexpr auto min_level_width = MIN_WID_MULTIPLE;
        constexpr auto limit_level_height = MAX_DUNGEON_HGT / SCREEN_HGT;
        constexpr auto limit_level_width = MAX_DUNGEON_WID / SCREEN_WID;

        // サイズの段階を決める。HUGE_DUNGEON_RATE / LARGE_DUNGEON_RATE の抽選で
        // 段階ごとの上限ブロック数が変わり、クソデカフロアは稀になる。
        // 上限そのものを 2 / 3 で割ると下限を下回りうるため、「下限からの幅」を縮める。
        auto max_level_height = limit_level_height;
        auto max_level_width = limit_level_width;
        if (one_in_(HUGE_DUNGEON_RATE)) {
            // クソデカダンジョン。上限をそのまま使う。
        } else if (one_in_(LARGE_DUNGEON_RATE) || dungeon.flags.has(DungeonFeatureType::LARGEST)) {
            max_level_height = min_level_height + (limit_level_height - min_level_height) / 2;
            max_level_width = min_level_width + (limit_level_width - min_level_width) / 2;
        } else {
            max_level_height = min_level_height + (limit_level_height - min_level_height) / 3;
            max_level_width = min_level_width + (limit_level_width - min_level_width) / 3;
        }

        // 最大面積のフロアは allow_largest_floor が OFF なら除外し、同じ段階の範囲で
        // 振り直す (上流 #5423 相当)。最大面積になり得るのはクソデカダンジョンの段階だけ。
        while (true) {
            level_height = rand_range(min_level_height, max_level_height);
            level_width = rand_range(min_level_width, max_level_width);
            const auto is_max_area = (level_height == limit_level_height) && (level_width == limit_level_width);
            if (allow_largest_floor || !is_max_area) {
                break;
            }
        }
    }
    floor.height = level_height * SCREEN_HGT;
    floor.width = level_width * SCREEN_WID;
    panel_row_min = floor.height;
    panel_col_min = floor.width;

    auto result = cave_gen(creature, seed);

    // 乱数状態を復元
    if (seed_was_fixed) {
        AngbandSystem::get_instance().get_rng().seed(original_state.cbegin(), original_state.cend());
    }

    return result;
}

static FEAT_IDX select_terrain_generation_change(FEAT_IDX terrain_id)
{
    const auto &terrain = TerrainList::get_instance().get_terrain(terrain_id);
    if (terrain.generation_changes.empty()) {
        return terrain_id;
    }

    const auto chance = randint1(100);
    auto cumulative_probability = 0;
    for (const auto &change : terrain.generation_changes) {
        cumulative_probability += change.probability;
        if (chance <= cumulative_probability) {
            return change.result;
        }
    }

    return terrain_id;
}

/*!
 * @brief 生成時の確率的な地形変化をフロア全体に適用する (上流 #5393 相当)
 * @param floor フロアへの参照
 */
void apply_terrain_generation_changes(FloorType &floor)
{
    for (const auto &pos : floor.get_area()) {
        auto &grid = floor.get_grid(pos);
        grid.feat = select_terrain_generation_change(grid.feat);
    }
}

/*!
 * @brief フロアに存在する全マスの記憶状態を初期化する / Wipe all unnecessary flags after grid_array generation
 */
void wipe_generate_random_floor_flags(FloorType &floor)
{
    for (const auto &pos : floor.get_area()) {
        auto &grid = floor.get_grid(pos);
        grid.info &= ~(CAVE_MASK);
    }

    // 一定件数の噂をランダムに散りばめる
    const int rumor_count = randint0(10);
    for (int i = 0; i < rumor_count; i++) {
        // ランダムな位置を選択
        const int max_attempts = 100; // 無限ループ防止
        for (int attempt = 0; attempt < max_attempts; attempt++) {
            const int y = randint0(floor.height);
            const int x = randint0(floor.width);
            auto &grid = floor.get_grid({ y, x });

            // 移動可能で、まだ噂が刻まれていない地形に配置
            if (grid.get_terrain().has(TerrainCharacteristics::MOVE) && grid.terrain_description.empty()) {
                // 床に刻むのは世間話 (GOSSIP) のみ。街・ダンジョン等の情報系の噂は
                // 文面が「〜の場所はココだ： -続く-」等の後続処理前提になっているため用いない
                const auto &rumor = RumorService::pick_rumor(RumorRarity::LOW).get_description();
                if (!rumor.empty()) {
                    grid.terrain_description = rumor;
                    break; // 配置成功、次の噂へ
                }
            }
        }
    }

    if (floor.is_underground()) {
        for (const auto &pos : floor.get_area(FloorBoundary::OUTER_WALL_EXCLUSIVE)) {
            floor.get_grid(pos).info |= CAVE_UNSAFE;
        }
    }
}

/*!
 * @brief フロアの全情報を初期化する / Clear and empty floor.
 * @param creature クリーチャーへの参照
 */
void clear_cave(CreatureEntity &creature)
{

    auto &floor = *creature.get_floor();
    floor.o_list.clear();
    floor.o_list.push_back(std::make_shared<ItemEntity>()); // 0番にダミーアイテムを用意

    floor.corpses.clear();
    floor.corpses.push_back(nullptr); // 0番にダミーを用意

    MonraceList::get_instance().reset_current_numbers();
    for (auto &monster : floor.m_list) {
        monster.wipe();
    }
    floor.m_max = 1;
    floor.m_cnt = 0;
    for (const auto mte : MONSTER_TIMED_EFFECT_LIST) {
        floor.mproc_max[mte] = 0;
    }

    precalc_cur_num_of_pet();
    for (POSITION y = 0; y < MAX_HGT; y++) {
        for (POSITION x = 0; x < MAX_WID; x++) {
            auto &grid = floor.grid_array[y][x];
            grid.info = 0;
            grid.feat = 0;
            grid.o_idx_list.clear();
            grid.m_idx = 0;
            grid.corpse_idx = 0;
            grid.special = 0;
            grid.mimic = 0;
            grid.reset_costs();
            grid.reset_dists();
            grid.when = 0;
            grid.terrain_description = "";
        }
    }

    floor.base_level = floor.dun_level;
    floor.monster_level = floor.base_level;
    floor.object_level = floor.base_level;
}

typedef bool (*IsWallFunc)(const FloorType &, int, int);

// (y,x) がプレイヤーが通れない永久地形かどうかを返す。
static bool is_permanent_blocker(const FloorType &floor, const int y, const int x)
{
    const auto &flags = floor.get_grid({ y, x }).get_terrain().flags;
    return flags.has(TerrainCharacteristics::PERMANENT) && flags.has_not(TerrainCharacteristics::MOVE);
}

static void floor_is_connected_dfs(const FloorType &floor, const IsWallFunc is_wall, const int y_start, const int x_start, bool *const visited)
{
    // clang-format off
    static const int DY[8] = { -1, -1, -1,  0, 0,  1, 1, 1 };
    static const int DX[8] = { -1,  0,  1, -1, 1, -1, 0, 1 };
    // clang-format on

    const int h = floor.height;
    const int w = floor.width;
    const int start = w * y_start + x_start;

    // 深さ優先探索用のスタック。
    // 最大フロアサイズが h=66, w=198 なので、スタックオーバーフロー防止のため再帰は使わない。
    std::stack<int> stk;

    stk.emplace(start);
    visited[start] = true;

    while (!stk.empty()) {
        const int cur = stk.top();
        stk.pop();
        const int y = cur / w;
        const int x = cur % w;

        for (int i = 0; i < 8; ++i) {
            const int y_nxt = y + DY[i];
            const int x_nxt = x + DX[i];
            if (y_nxt < 0 || h <= y_nxt || x_nxt < 0 || w <= x_nxt) {
                continue;
            }
            const int nxt = w * y_nxt + x_nxt;
            if (visited[nxt]) {
                continue;
            }
            if (is_wall(floor, y_nxt, x_nxt)) {
                continue;
            }

            stk.emplace(nxt);
            visited[nxt] = true;
        }
    }
}

// 現在のフロアが連結かどうかを返す。
// 各セルの8近傍は互いに移動可能とし、is_wall が真を返すセルのみを壁とみなす。
//
// 連結成分数が 0 の場合、偽を返す。
static bool floor_is_connected(const FloorType &floor, const IsWallFunc is_wall)
{
    static std::array<bool, MAX_HGT * MAX_WID> visited;

    const int h = floor.height;
    const int w = floor.width;

    std::fill(begin(visited), end(visited), false);

    int n_component = 0; // 連結成分数

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int idx = w * y + x;
            if (visited[idx]) {
                continue;
            }
            if (is_wall(floor, y, x)) {
                continue;
            }

            if (++n_component >= 2) {
                break;
            }
            floor_is_connected_dfs(floor, is_wall, y, x, visited.data());
        }
    }

    return n_component == 1;
}

/*!
 * ダンジョンのランダムフロアを生成する / Generates a random dungeon level -RAK-
 * @param creature クリーチャーへの参照
 * @note Hack -- regenerate any "overflow" levels
 */
void generate_floor(CreatureEntity &creature)
{
    auto &floor = *creature.get_floor();
    const auto is_wild_mode = AngbandWorld::get_instance().is_wild_mode();
    for (int num = 0; true; num++) {
        tl::optional<std::string> why;
        auto should_apply_terrain_generation_changes = true;
        clear_cave(creature);
        creature.x = creature.y = 0;
        if (floor.inside_arena) {
            generate_challenge_arena(creature);
        } else if (AngbandSystem::get_instance().is_phase_out()) {
            generate_gambling_arena(creature);
        } else if (floor.is_in_quest()) {
            generate_fixed_floor(creature);
        } else if (!floor.is_underground()) {
            if (is_wild_mode) {
                wilderness_gen_small(creature);
            } else {
                wilderness_gen(creature);
            }
        } else {
            why = level_gen(creature);
            should_apply_terrain_generation_changes = false;
        }

        if (!why && should_apply_terrain_generation_changes) {
            apply_terrain_generation_changes(floor);
        }

        if (creature.is_sushi_eater()) {
            alloc_object(creature, ALLOC_SET_BOTH, ALLOC_TYP_SUSHI, randnor(floor.width * floor.height / 20, 3));
        }

        if (floor.o_list.size() >= MAX_FLOOR_ITEMS) {
            why = _("アイテムが多すぎる", "too many objects");
        } else if (floor.m_max >= MAX_FLOOR_MONSTERS) {
            why = _("モンスターが多すぎる", "too many monsters");
        }

        // ダンジョン内フロアが連結でない(永久壁で区切られた孤立部屋がある)場合、
        // 狂戦士でのプレイに支障をきたしうるので再生成する。
        // 地上、荒野マップ、クエストでは連結性判定は行わない。
        // TODO: 本来はダンジョン生成アルゴリズム自身で連結性を保証するのが理想ではある。
        const auto check_conn = !why && floor.is_underground() && !floor.is_in_quest();
        if (check_conn && !floor_is_connected(floor, is_permanent_blocker)) {
            // 一定回数試しても連結にならないなら諦める。
            if (num >= 1000) {
                plog("cannot generate connected floor. giving up...");
            } else {
                why = _("フロアが連結でない", "floor is not connected");
            }
        }

        if (!why) {
            break;
        }

        msg_print(_("生成やり直し({})", "Generation restarted ({})"), *why);
        wipe_o_list(floor);
        wipe_monsters_list(creature);
    }

    glow_deep_lava_and_bldg(creature);
    floor.enter_dungeon(false);
    wipe_generate_random_floor_flags(floor);
}
