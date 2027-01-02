#include "view/observable-world.h"
#include "dungeon/dungeon-flag-types.h"
#include "effect/effect-characteristics.h"
#include "monster-race/race-brightness-flags.h"
#include "monster/monster-flag-types.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/dungeon-list.h"
#include "system/dungeon/quest-definition.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/terrain/terrain-definition.h"
#include "system/terrain/terrain-list.h"
#include "target/projection-path-calculator.h"
#include "util/bit-flags-calculator.h"
#include "util/enum-converter.h"
#include "view/display-map.h"
#include "view/map-info-cache.h"
#include "world/world.h"
#include <utility>

const ObservedGrid &ObservableWorld::get_grid(const Pos2D &pos) const
{
    return this->grids.at(static_cast<size_t>(pos.y * this->width + pos.x));
}

namespace {
/*!
 * @brief 見た目に関わる地形フラグと、外部へ渡す名前 (TerrainDefinitions.jsonc のトークンと同じ綴り)
 * @details 名前の綴りは単体テストでトークン表と突き合わせている
 */
const std::vector<std::pair<TerrainCharacteristics, std::string_view>> &visual_terrain_traits()
{
    static const std::vector<std::pair<TerrainCharacteristics, std::string_view>> traits = {
        { TerrainCharacteristics::LOS, "LOS" },
        { TerrainCharacteristics::PROJECTION, "PROJECTION" },
        { TerrainCharacteristics::MOVE, "MOVE" },
        { TerrainCharacteristics::FLOOR, "FLOOR" },
        { TerrainCharacteristics::WALL, "WALL" },
        { TerrainCharacteristics::PERMANENT, "PERMANENT" },
        { TerrainCharacteristics::GLOW, "GLOW" },
        { TerrainCharacteristics::GLASS, "GLASS" },
        { TerrainCharacteristics::STONE, "STONE" },
        { TerrainCharacteristics::TUNNEL, "TUNNEL" },
        { TerrainCharacteristics::MAY_HAVE_GOLD, "MAY_HAVE_GOLD" },
        { TerrainCharacteristics::HAS_GOLD, "HAS_GOLD" },
        { TerrainCharacteristics::HAS_ITEM, "HAS_ITEM" },
        { TerrainCharacteristics::WATER, "WATER" },
        { TerrainCharacteristics::LAVA, "LAVA" },
        { TerrainCharacteristics::SHALLOW, "SHALLOW" },
        { TerrainCharacteristics::DEEP, "DEEP" },
        { TerrainCharacteristics::POISON_PUDDLE, "POISON_PUDDLE" },
        { TerrainCharacteristics::ACID_PUDDLE, "ACID_PUDDLE" },
        { TerrainCharacteristics::COLD_PUDDLE, "COLD_PUDDLE" },
        { TerrainCharacteristics::ELEC_PUDDLE, "ELEC_PUDDLE" },
        { TerrainCharacteristics::DUNG_POOL, "DUNG_POOL" },
        { TerrainCharacteristics::PLASMA, "PLASMA" },
        { TerrainCharacteristics::ICE, "ICE" },
        { TerrainCharacteristics::TREE, "TREE" },
        { TerrainCharacteristics::PLANT, "PLANT" },
        { TerrainCharacteristics::THORN, "THORN" },
        { TerrainCharacteristics::MOUNTAIN, "MOUNTAIN" },
        { TerrainCharacteristics::DOOR, "DOOR" },
        { TerrainCharacteristics::STAIRS, "STAIRS" },
        { TerrainCharacteristics::SHAFT, "SHAFT" },
        { TerrainCharacteristics::TRAP, "TRAP" },
        { TerrainCharacteristics::STORE, "STORE" },
        { TerrainCharacteristics::BLDG, "BLDG" },
        { TerrainCharacteristics::ENTRANCE, "ENTRANCE" },
        { TerrainCharacteristics::TOWN, "TOWN" },
        { TerrainCharacteristics::QUEST_ENTER, "QUEST_ENTER" },
        { TerrainCharacteristics::QUEST_EXIT, "QUEST_EXIT" },
        { TerrainCharacteristics::PATTERN, "PATTERN" },
        { TerrainCharacteristics::MIRROR, "MIRROR" },
        { TerrainCharacteristics::VOID, "VOID" },
        { TerrainCharacteristics::CHAOS_TAINTED, "CHAOS_TAINTED" },
        { TerrainCharacteristics::TENTACLE, "TENTACLE" },
        { TerrainCharacteristics::SPIDER_SILK_NET, "SPIDER_SILK_NET" },
        { TerrainCharacteristics::PORTAL, "PORTAL" },
        { TerrainCharacteristics::RAILWAY, "RAILWAY" },
        { TerrainCharacteristics::ANTI_MAGIC, "ANTI_MAGIC" },
        { TerrainCharacteristics::ANTI_MELEE, "ANTI_MELEE" },
    };
    return traits;
}

/*!
 * @brief 雰囲気に関わるダンジョンのフラグと、外部へ渡す名前 (DungeonDefinitions.jsonc のトークンと同じ綴り)
 */
const std::vector<std::pair<DungeonFeatureType, std::string_view>> &atmosphere_dungeon_traits()
{
    static const std::vector<std::pair<DungeonFeatureType, std::string_view>> traits = {
        { DungeonFeatureType::ALWAYS_LIGHT, "ALWAYS_LIGHT" },
        { DungeonFeatureType::DARKNESS, "DARKNESS" },
        { DungeonFeatureType::ARTIFICIAL, "ARTIFICIAL" },
        { DungeonFeatureType::CAVE, "CAVE" },
        { DungeonFeatureType::CAVERN, "CAVERN" },
        { DungeonFeatureType::MAZE, "MAZE" },
        { DungeonFeatureType::ARENA, "ARENA" },
        { DungeonFeatureType::NO_ROOM, "NO_ROOM" },
        { DungeonFeatureType::NO_CAVE, "NO_CAVE" },
        { DungeonFeatureType::NO_DOORS, "NO_DOORS" },
        { DungeonFeatureType::DESTROY, "DESTROY" },
        { DungeonFeatureType::GLASS_ROOM, "GLASS_ROOM" },
        { DungeonFeatureType::GLASS_DOOR, "GLASS_DOOR" },
        { DungeonFeatureType::CURTAIN, "CURTAIN" },
        { DungeonFeatureType::WATERWAY, "WATERWAY" },
        { DungeonFeatureType::ARTIFICIAL_RIVER, "ARTIFICIAL_RIVER" },
        { DungeonFeatureType::NO_MAGIC, "NO_MAGIC" },
        { DungeonFeatureType::NO_MELEE, "NO_MELEE" },
    };
    return traits;
}

template <typename Pairs>
std::vector<std::string_view> collect_trait_names(const Pairs &pairs)
{
    std::vector<std::string_view> names;
    names.reserve(pairs.size());
    for (const auto &[_, name] : pairs) {
        names.push_back(name);
    }
    return names;
}

/*!
 * @brief フロアの種類を決める
 */
ObservedFloorKind decide_observed_floor_kind(const CreatureEntity &player, const FloorType &floor, bool is_wild_mode)
{
    if (is_wild_mode) {
        return ObservedFloorKind::WILDERNESS_MAP;
    }
    if (floor.inside_arena || AngbandSystem::get_instance().is_phase_out()) {
        return ObservedFloorKind::ARENA;
    }
    if (floor.is_in_quest() && QuestType::is_fixed(floor.quest_number)) {
        return ObservedFloorKind::QUEST;
    }
    if (floor.is_underground()) {
        return ObservedFloorKind::DUNGEON;
    }
    return player.get_town_num() != 0 ? ObservedFloorKind::TOWN : ObservedFloorKind::WILDERNESS;
}
}

std::string_view describe_observed_floor_kind(ObservedFloorKind kind)
{
    switch (kind) {
    case ObservedFloorKind::DUNGEON:
        return "DUNGEON";
    case ObservedFloorKind::TOWN:
        return "TOWN";
    case ObservedFloorKind::WILDERNESS:
        return "WILDERNESS";
    case ObservedFloorKind::WILDERNESS_MAP:
        return "WILDERNESS_MAP";
    case ObservedFloorKind::QUEST:
        return "QUEST";
    case ObservedFloorKind::ARENA:
        return "ARENA";
    case ObservedFloorKind::UNKNOWN:
    default:
        return "UNKNOWN";
    }
}

const std::vector<std::string_view> &get_visual_terrain_trait_names()
{
    static const auto names = collect_trait_names(visual_terrain_traits());
    return names;
}

const std::vector<std::string_view> &get_atmosphere_dungeon_trait_names()
{
    static const auto names = collect_trait_names(atmosphere_dungeon_traits());
    return names;
}

std::vector<std::string_view> describe_terrain_traits(short terrain_id)
{
    std::vector<std::string_view> names;
    if (terrain_id < 0) {
        return names;
    }

    const auto &flags = TerrainList::get_instance().get_terrain(terrain_id).flags;
    for (const auto &[flag, name] : visual_terrain_traits()) {
        if (flags.has(flag)) {
            names.push_back(name);
        }
    }
    return names;
}

/*!
 * @brief 地形 ID から形状の大分類を求める
 * @param terrain_id 見かけの地形 ID (ミミック考慮後)。負なら未知
 */
ObservedTerrainShape classify_observed_terrain(short terrain_id)
{
    if (terrain_id < 0) {
        return ObservedTerrainShape::UNKNOWN;
    }

    const auto &flags = TerrainList::get_instance().get_terrain(terrain_id).flags;
    if (flags.has(TerrainCharacteristics::UP_STAIRS)) {
        return ObservedTerrainShape::STAIRS_UP;
    }
    if (flags.has(TerrainCharacteristics::DOWN_STAIRS)) {
        return ObservedTerrainShape::STAIRS_DOWN;
    }
    if (flags.has(TerrainCharacteristics::TRAP)) {
        return ObservedTerrainShape::TRAP;
    }
    if (flags.has(TerrainCharacteristics::DOOR)) {
        // 閉じた扉は開けられ、開いた扉は閉じられる。壊れた扉はどちらでもなく通れる
        return flags.has(TerrainCharacteristics::MOVE) ? ObservedTerrainShape::DOOR_OPEN : ObservedTerrainShape::DOOR_CLOSED;
    }
    if (flags.has_any_of({ TerrainCharacteristics::STORE, TerrainCharacteristics::BLDG })) {
        return ObservedTerrainShape::ENTRANCE;
    }
    if (flags.has(TerrainCharacteristics::WALL)) {
        return ObservedTerrainShape::WALL;
    }
    if (flags.has_any_of({ TerrainCharacteristics::WATER, TerrainCharacteristics::LAVA, TerrainCharacteristics::POISON_PUDDLE })) {
        return ObservedTerrainShape::LIQUID;
    }
    if (flags.has_any_of({ TerrainCharacteristics::TREE, TerrainCharacteristics::PLANT })) {
        return ObservedTerrainShape::TREE;
    }
    if (flags.has(TerrainCharacteristics::FLOOR)) {
        return ObservedTerrainShape::FLOOR;
    }

    return flags.has(TerrainCharacteristics::MOVE) ? ObservedTerrainShape::OTHER_PASSABLE : ObservedTerrainShape::OTHER_OBSTACLE;
}

/*!
 * @brief 体力の段階を求める (端末版・ボット出力の体力表示と同じ区切り)
 */
ObservedHealth classify_observed_health(int hp, int maxhp)
{
    if (hp >= maxhp) {
        return ObservedHealth::UNHURT;
    }

    const auto percent = maxhp > 0 ? 100L * hp / maxhp : 0;
    if (percent >= 60) {
        return ObservedHealth::LIGHTLY_WOUNDED;
    }
    if (percent >= 25) {
        return ObservedHealth::WOUNDED;
    }
    if (percent >= 10) {
        return ObservedHealth::BADLY_WOUNDED;
    }

    return ObservedHealth::ALMOST_DEAD;
}

namespace {
bool is_lit_grid(const Grid &grid)
{
    return any_bits(grid.info, CAVE_LITE | CAVE_MNLT) || match_bits(grid.info, CAVE_GLOW | CAVE_MNDK, CAVE_GLOW);
}

/// いちばん上の見つけた床アイテム (端末の地図に描かれるもの)
const ItemEntity *find_found_object(const FloorType &floor, const Grid &grid)
{
    for (const auto o_idx : grid.o_idx_list) {
        const auto &item = *floor.o_list[o_idx];
        if (item.is_valid() && item.marked.has(OmType::FOUND)) {
            return &item;
        }
    }

    return nullptr;
}

}

/*!
 * @brief 1 グリッドの観測結果を作る
 * @param player プレイヤー (視点となるクリーチャー)
 * @param pos 階の中の座標
 * @param with_symbols 表示シンボル (map_info() の結果) も求めるか
 */
ObservedGrid observe_grid(CreatureEntity &player, const Pos2D &pos, bool with_symbols)
{
    const auto &floor = *player.get_floor();
    const auto &grid = floor.get_grid(pos);
    ObservedGrid observed;
    const auto is_known = is_map_terrain_visible(player, pos);
    if (is_known) {
        observed.terrain_id = grid.get_terrain_id(TerrainKind::MIMIC);
        observed.shape = classify_observed_terrain(observed.terrain_id);
        observed.flags |= OBSERVED_GRID_KNOWN;
        if (is_lit_grid(grid)) {
            observed.flags |= OBSERVED_GRID_LIT;
        }

        // 端末版の地図は地形の分からないグリッドの死体も描くが、
        // 3D 表示では地形と切り離して置くことになるので、地形が分かるグリッドに限る
        if (floor.find_found_corpse(pos) != nullptr) {
            observed.flags |= OBSERVED_GRID_CORPSE;
        }
    }

    if (grid.is_view()) {
        observed.flags |= OBSERVED_GRID_IN_VIEW;
    }

    // 見つけた床アイテムは地形が分からなくても端末版の地図に描かれる (感知の結果など)
    if (const auto *item = find_found_object(floor, grid); item != nullptr) {
        observed.flags |= OBSERVED_GRID_OBJECT;
        if (!player.is_hallucinated()) {
            observed.object_tval = static_cast<uint8_t>(enum2i(item->bi_key.tval()));
            // 前景 (fg_*) はプレイヤーやクリーチャーが上に乗ると '@' 等になるので、アイテム自身のシンボルを別に持つ
            const auto symbol = item->get_symbol();
            observed.object_color = symbol.color;
            observed.object_char = static_cast<uint8_t>(symbol.character);
        }
    }

    if (player.get_position() == pos) {
        observed.flags |= OBSERVED_GRID_PLAYER;
    }

    if (grid.has_monster() && floor.get_monster(grid.m_idx).is_visible_on_map()) {
        observed.flags |= OBSERVED_GRID_MONSTER;
    }

    if (!with_symbols) {
        return observed;
    }

    const auto symbol_pair = MapInfoCache::get_instance().get(player, MapVisibilityContext(player), pos);
    observed.fg_color = symbol_pair.symbol_foreground.color;
    observed.fg_char = static_cast<uint8_t>(symbol_pair.symbol_foreground.character);
    observed.bg_color = symbol_pair.symbol_background.color;
    observed.bg_char = static_cast<uint8_t>(symbol_pair.symbol_background.character);

    // 幻覚中のアイテムは地図と同じ (幻覚の) シンボルにする。ただし上に誰かいれば前景はその者なので使わない
    if (player.is_hallucinated() && (observed.flags & OBSERVED_GRID_OBJECT) && !(observed.flags & (OBSERVED_GRID_PLAYER | OBSERVED_GRID_MONSTER))) {
        observed.object_color = observed.fg_color;
        observed.object_char = observed.fg_char;
    }

    return observed;
}

namespace {

ObservedCreature observe_visible_creature(const CreatureEntity &player, short m_idx, const CreatureEntity &monster)
{
    ObservedCreature observed;
    observed.display_id = monster.get_display_id();
    observed.m_idx = m_idx;
    observed.pos = monster.get_position();
    // 視界内のグリッドでもテレパシーで感知しただけの個体は「直接見えている」にしない
    if (monster.is_in_view()) {
        observed.flags |= OBSERVED_CREATURE_IN_VIEW;
    }
    if (player.get_riding() == m_idx) {
        observed.flags |= OBSERVED_CREATURE_RIDDEN;
    }
    if (player.get_floor()->get_grid(observed.pos).is_view()) {
        observed.flags |= OBSERVED_CREATURE_ON_VIEW_GRID;
    }
    if (monster.has_temporary_flag(MonsterTemporaryFlagType::ESP)) {
        observed.flags |= OBSERVED_CREATURE_SENSED_BY_ESP;
    }
    if (monster.has_constant_flag(MonsterConstantFlagType::MARK)) {
        observed.flags |= OBSERVED_CREATURE_DETECTED;
    }

    // 幻覚中は何かがいることと、敵か味方かしか分からない (端末版の地図・ボット出力と同じ)
    if (player.is_hallucinated()) {
        observed.flags |= OBSERVED_CREATURE_HALLUCINATED;
        if (monster.is_pet()) {
            observed.flags |= OBSERVED_CREATURE_PET;
        }
        return observed;
    }

    const auto &monrace = monster.get_apparent_monrace();
    observed.race_id = static_cast<short>(enum2i(monrace.idx));
    observed.symbol_char = monrace.symbol_definition.character;
    observed.symbol_color = monrace.symbol_definition.color;
    if (monrace.brightness_flags.has(MonsterBrightnessType::HAS_LITE_2)) {
        observed.light_radius = 2;
    } else if (monrace.brightness_flags.has(MonsterBrightnessType::HAS_LITE_1)) {
        observed.light_radius = 1;
    }
    observed.health = classify_observed_health(monster.hp, monster.maxhp);
    const std::pair<bool, ObservedCreatureFlag> states[] = {
        { monster.is_asleep(), OBSERVED_CREATURE_ASLEEP },
        { monster.is_stunned(), OBSERVED_CREATURE_STUNNED },
        { monster.is_confused(), OBSERVED_CREATURE_CONFUSED },
        { monster.is_fearful(), OBSERVED_CREATURE_FEARFUL },
        { monster.is_pet(), OBSERVED_CREATURE_PET },
        { monster.is_friendly(), OBSERVED_CREATURE_FRIENDLY },
    };
    for (const auto &[is_set, flag] : states) {
        if (is_set) {
            observed.flags |= flag;
        }
    }

    return observed;
}
}

/*!
 * @brief 見えているクリーチャーの観測結果を作る
 */
std::vector<ObservedCreature> observe_creatures(const CreatureEntity &player)
{
    std::vector<ObservedCreature> creatures;
    const auto &floor = *player.get_floor();
    for (short m_idx = 1; m_idx < floor.m_max; ++m_idx) {
        const auto &monster = floor.m_list[m_idx];
        if (!monster.is_valid() || !monster.is_visible_on_map()) {
            continue;
        }

        creatures.push_back(observe_visible_creature(player, m_idx, monster));
    }

    return creatures;
}

/*!
 * @brief m_idx のクリーチャーの観測結果を作る
 * @return 見えていなければ無効値
 */
tl::optional<ObservedCreature> observe_creature(const CreatureEntity &player, short m_idx)
{
    const auto &floor = *player.get_floor();
    if ((m_idx <= 0) || (m_idx >= floor.m_max)) {
        return tl::nullopt;
    }

    const auto &monster = floor.m_list[m_idx];
    if (!monster.is_valid() || !monster.is_visible_on_map()) {
        return tl::nullopt;
    }

    return observe_visible_creature(player, m_idx, monster);
}

/*!
 * @brief フロアの大きさ・階層・プレイヤーの位置だけを取り出す
 * @return フロアが無ければ is_valid が偽
 */
ObservableWorld build_observable_world_header(CreatureEntity &player)
{
    ObservableWorld world;
    const auto *floor_ptr = player.get_floor();
    if (floor_ptr == nullptr || floor_ptr->width <= 0 || floor_ptr->height <= 0) {
        return world;
    }

    const auto &floor = *floor_ptr;
    world.is_valid = true;
    world.width = floor.width;
    world.height = floor.height;
    world.dungeon_id = static_cast<short>(enum2i(floor.dungeon_id));
    world.dun_level = static_cast<short>(floor.dun_level);
    world.is_wild_mode = AngbandWorld::get_instance().is_wild_mode();
    world.is_daytime = AngbandWorld::get_instance().is_daytime();
    world.floor_kind = decide_observed_floor_kind(player, floor, world.is_wild_mode);
    world.player_pos = player.get_position();
    world.player_light_radius = player.get_cur_lite();
    world.player_blind = player.is_blind();
    world.player_hallucinated = player.is_hallucinated();
    return world;
}

/*!
 * @brief プレイヤーが知り得るフロアの状態を取り出す
 * @param player プレイヤー (視点となるクリーチャー)
 * @param with_symbols 各グリッドの表示シンボル (map_info() の結果) も求めるか。
 * 偽なら fg_* / bg_* は 0 のまま (地形の表示定義を持たない単体テスト等のため)
 * @details ゲームの状態は変えない (map_info() は表示用の専用乱数だけを使う)。
 * ゲームスレッドから呼ぶこと。
 */
ObservableWorld build_observable_world(CreatureEntity &player, bool with_symbols)
{
    auto world = build_observable_world_header(player);
    if (!world.is_valid) {
        return world;
    }

    if (with_symbols) {
        MapInfoCache::get_instance().prepare(player);
    }

    world.grids.reserve(static_cast<size_t>(world.width * world.height));
    for (auto y = 0; y < world.height; ++y) {
        for (auto x = 0; x < world.width; ++x) {
            world.grids.push_back(observe_grid(player, { y, x }, with_symbols));
        }
    }

    world.creatures = observe_creatures(player);
    return world;
}

/*!
 * @brief 全地形の一覧を作る
 */
std::vector<TerrainCatalogEntry> build_terrain_catalog()
{
    std::vector<TerrainCatalogEntry> catalog;
    const auto &terrains = TerrainList::get_instance();
    for (size_t i = 0; i < terrains.size(); ++i) {
        const auto id = static_cast<short>(i);
        const auto &terrain = terrains.get_terrain(id);
        TerrainCatalogEntry entry;
        entry.id = id;
        entry.tag = terrain.tag;
        entry.name = terrain.name;
        entry.shape = classify_observed_terrain(id);
        const auto &symbol = terrain.symbol_definitions[F_LIT_STANDARD];
        entry.symbol_char = symbol.character;
        entry.symbol_color = symbol.color;
        entry.traits = describe_terrain_traits(id);
        catalog.push_back(std::move(entry));
    }

    return catalog;
}

/*!
 * @brief 全ダンジョンの一覧を作る
 */
std::vector<DungeonCatalogEntry> build_dungeon_catalog()
{
    std::vector<DungeonCatalogEntry> catalog;
    for (const auto &[dungeon_id, dungeon] : DungeonList::get_instance()) {
        DungeonCatalogEntry entry;
        entry.id = static_cast<short>(enum2i(dungeon_id));
        entry.tag = dungeon->tag;
        entry.name = dungeon->name;
        for (const auto &[flag, name] : atmosphere_dungeon_traits()) {
            if (dungeon->flags.has(flag)) {
                entry.traits.push_back(name);
            }
        }
        catalog.push_back(std::move(entry));
    }

    return catalog;
}

ObservedTargetPath observe_target_path(const CreatureEntity &player, const Pos2D &dst)
{
    ObservedTargetPath path;
    const auto &floor = *player.get_floor();
    const auto pos_player = player.get_position();
    if ((pos_player == dst) || !floor.contains(dst, FloorBoundary::OUTER_WALL_INCLUSIVE)) {
        return path;
    }

    // 地形では止めず (PROJECT_PATH) に直線だけを求め、止まる位置はプレイヤーの知識で決める
    const ProjectionPath projection(floor, AngbandSystem::get_instance().get_max_range(), pos_player, pos_player, dst, PROJECT_PATH);
    auto &terrains = TerrainList::get_instance();
    for (const auto &pos : projection) {
        path.grids.push_back(pos);
        const auto &grid = floor.get_grid(pos);
        if (!path.creature_index && grid.has_monster() && floor.get_monster(grid.m_idx).is_visible_on_map()) {
            path.creature_index = static_cast<int>(path.grids.size()) - 1;
        }

        if (is_map_terrain_visible(player, pos) && !terrains.get_terrain(grid.get_terrain_id(TerrainKind::MIMIC)).flags.has(TerrainCharacteristics::PROJECTION)) {
            path.blocked = true;
            break;
        }
    }

    return path;
}
