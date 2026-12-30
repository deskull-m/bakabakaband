#include "bot/bot-json-output.h"
#include "artifact/fixed-art-types.h"
#include "autopick/autopick-entry.h"
#include "autopick/autopick-util.h"
#include "avatar/avatar.h"
#include "combat/attack-power-table.h"
#include "combat/shoot.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "floor/dungeon-feeling.h"
#include "game-option/map-screen-options.h"
#include "game-option/runtime-arguments.h"
#include "grid/grid.h"
#include "inventory/inventory-slot-types.h"
#include "locale/character-encoding.h"
#include "lore/lore-output-factory.h"
#include "lore/lore-util.h"
#include "lore/monster-lore.h"
#include "mutation/mutation-flag-types.h"
#include "object-enchant/item-feeling.h"
#include "object-enchant/tr-types.h"
#include "object/tval-types.h"
#include "player-ability/player-ability-types.h"
#include "player-base/player-class.h"
#include "player-base/player-race.h"
#include "player-info/equipment-info.h"
#include "player-info/race-info.h"
#include "player-info/race-types.h"
#include "player/digestion-processor.h"
#include "player/player-known-flags.h"
#include "player/player-realm.h"
#include "player/player-skill.h"
#include "player/player-status-flags.h"
#include "player/player-status-table.h"
#include "spell/magic-type.h"
#include "store/pricing.h"
#include "store/store-screen.h"
#include "store/store-util.h"
#include "sv-definition/sv-bow-types.h"
#include "system/angband-exceptions.h"
#include "system/artifact-type-definition.h"
#include "system/artifact/artifact-record.h"
#include "system/baseitem/baseitem-key.h"
#include "system/baseitem/baseitem-list.h"
#include "system/baseitem/baseitem-record.h"
#include "system/baseitem/baseitem-records.h"
#include "system/creature-entity.h"
#include "system/creature-timed-effect-types.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/dungeon-list.h"
#include "system/dungeon/dungeon-record.h"
#include "system/dungeon/quest-definition.h"
#include "system/enums/dungeon/dungeon-id.h"
#include "system/enums/store-sale-type.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/enums/terrain/terrain-kind.h"
#include "system/enums/terrain/terrain-tag.h"
#include "system/floor/floor-info.h"
#include "system/floor/monster-corpse.h"
#include "system/floor/town-list.h"
#include "system/floor/town-records.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/item/identification-flags.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-records.h"
#include "system/monrace/monrace-service.h"
#include "system/player-type-definition.h"
#include "system/terrain/terrain-definition.h"
#include "system/terrain/terrain-list.h"
#include "target/target-preparation.h"
#include "target/target-types.h"
#include "util/enum-converter.h"
#include "util/enum-range.h"
#include "util/int-char-converter.h"
#include "view/display-map.h"
#include "view/display-messages.h"
#include "view/observable-world.h"
#include "view/status-first-page.h"
#include "window/main-window-util.h"
#include "world/world.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
constexpr std::streamoff BOT_JSON_OUTPUT_MAX_BYTES = 256LL * 1024 * 1024;
constexpr int BOT_JSON_MAX_MESSAGES = 32;

// make_grid_map_json() が床の品 ID 列で使う。定義はこの TU の後方 (別の匿名名前空間ブロック)。
nlohmann::json make_bot_found_item_identity_json(const ItemEntity &item, bool is_hallucinated);

const char *pseudo_feeling_name(item_feel_type feeling)
{
    switch (feeling) {
    case FEEL_BROKEN:
        return "broken";
    case FEEL_TERRIBLE:
        return "terrible";
    case FEEL_WORTHLESS:
        return "worthless";
    case FEEL_CURSED:
        return "cursed";
    case FEEL_UNCURSED:
        return "uncursed";
    case FEEL_AVERAGE:
        return "average";
    case FEEL_GOOD:
        return "good";
    case FEEL_EXCELLENT:
        return "excellent";
    case FEEL_SPECIAL:
        return "special";
    default:
        return "none";
    }
}

nlohmann::json make_disclosed_quests_json()
{
    auto result = nlohmann::json::array();
    const auto &quests = QuestList::get_instance();
    auto append_quest = [&result, &quests](QuestId quest_id) {
        const auto &quest = quests.get_quest(quest_id);
        const auto is_completed = quest.status == QuestStatusType::FINISHED;
        const auto is_failed = quest.status == QuestStatusType::FAILED || quest.status == QuestStatusType::FAILED_DONE;
        const auto displayed_name = (is_completed || is_failed) && quest.type == QuestKindType::RANDOM && quest.get_bounty().is_valid()
                                        ? quest.get_bounty().name.string()
                                        : quest.name;
        auto row = nlohmann::json{
            { "id", enum2i(quest_id) },
            { "name", to_json_utf8(displayed_name) },
            { "status", enum2i(quest.status) },
            { "type", enum2i(quest.type) },
            { "level", quest.level },
            { "fixed", QuestType::is_fixed(quest_id) },
        };
        if (is_completed || is_failed) {
            row["complev"] = quest.complev;
            row["comptime"] = quest.comptime;
            if (quest.type == QuestKindType::RANDOM && quest.get_bounty().is_valid()) {
                row["r_idx"] = enum2i(quest.r_idx);
            }
        } else if (quest.type == QuestKindType::RANDOM || quest.type == QuestKindType::KILL_LEVEL) {
            row["r_idx"] = enum2i(quest.r_idx);
            if (quest.type == QuestKindType::KILL_LEVEL && quest.max_num > 1) {
                row["cur_num"] = quest.cur_num;
                row["max_num"] = quest.max_num;
            }
        } else if (quest.type == QuestKindType::KILL_NUMBER) {
            row["cur_num"] = quest.cur_num;
            row["max_num"] = quest.max_num;
        } else if (quest.type == QuestKindType::FIND_ARTIFACT && quest.status == QuestStatusType::TAKEN && quest.has_reward()) {
            row["reward_artifact_id"] = quest.get_reward() ? nlohmann::json(enum2i(*quest.get_reward())) : nlohmann::json(nullptr);
            row["reward_baseitem_id"] = quest.get_reward_bi_id();
        }
        result.push_back(std::move(row));
    };

    const auto disclosed_random_quest_id = quests.find_shallowest_random_quest_id();
    for (const auto quest_id : quests.get_sorted_quest_ids()) {
        const auto &quest = quests.get_quest(quest_id);
        if (quest_id == QuestId::NONE || (quest.flags & QUEST_FLAG_SILENT)) {
            continue;
        }

        const auto is_current = quest.status == QuestStatusType::TAKEN || quest.status == QuestStatusType::COMPLETED || (quest.status == QuestStatusType::STAGE_COMPLETED && quest.type == QuestKindType::TOWER);
        const auto is_completed = quest.status == QuestStatusType::FINISHED;
        const auto is_failed = quest.status == QuestStatusType::FAILED || quest.status == QuestStatusType::FAILED_DONE;
        if (!is_current && !is_completed && !is_failed) {
            continue;
        }

        // 遂行中のランダムクエストは画面と同じく最も浅い1件だけを開示する
        if (is_current && quest.type == QuestKindType::RANDOM) {
            continue;
        }

        append_quest(quest_id);
    }

    if (disclosed_random_quest_id) {
        append_quest(*disclosed_random_quest_id);
    }

    return result;
}

const char *monster_health_band(ObservedHealth health)
{
    switch (health) {
    case ObservedHealth::UNHURT:
        return "unhurt";
    case ObservedHealth::LIGHTLY_WOUNDED:
        return "lightly_wounded";
    case ObservedHealth::WOUNDED:
        return "wounded";
    case ObservedHealth::BADLY_WOUNDED:
        return "badly_wounded";
    case ObservedHealth::ALMOST_DEAD:
    case ObservedHealth::UNKNOWN:
        break;
    }

    // UNKNOWN は幻覚中にしか出ず、そのときは体力を出力しないのでここには来ない
    return "almost_dead";
}

/*!
 * @brief 見えているクリーチャー 1 体の JSON を作る
 * @param observed ワールドモデル (observe_creatures()) の観測結果。幻覚中は正体・体力・状態が伏せてある
 */
nlohmann::json make_visible_monster_json(const ObservedCreature &observed)
{
    const auto has = [&observed](ObservedCreatureFlag flag) { return (observed.flags & flag) != 0; };

    // While hallucinating, the player sees SOMETHING at the tile but cannot
    // tell what it is or how hurt it is (the map shows a random symbol).
    // Emit the position-bearing index and friend/foe only; redact identity,
    // health, and status so the bot defends against an unknown threat rather
    // than reading true stats it could not perceive. The world model has
    // already redacted them (OBSERVED_CREATURE_HALLUCINATED).
    if (has(OBSERVED_CREATURE_HALLUCINATED)) {
        return {
            { "index", observed.m_idx },
            { "hallucinated", true },
            { "pet", has(OBSERVED_CREATURE_PET) },
        };
    }

    const auto &monrace = MonraceList::get_instance().get_monrace(i2enum<MonraceId>(observed.race_id));
    return {
        { "index", observed.m_idx },
        { "race_id", observed.race_id },
        { "name", to_json_utf8(monrace.name.string()) },
        { "health", monster_health_band(observed.health) },
        { "asleep", has(OBSERVED_CREATURE_ASLEEP) },
        { "stunned", has(OBSERVED_CREATURE_STUNNED) },
        { "confused", has(OBSERVED_CREATURE_CONFUSED) },
        { "fearful", has(OBSERVED_CREATURE_FEARFUL) },
        { "friendly", has(OBSERVED_CREATURE_FRIENDLY) },
        { "pet", has(OBSERVED_CREATURE_PET) },
    };
}

/*!
 * @brief 見えているクリーチャーの一覧 (visible_monsters / detected_monsters) を作る
 * @param on_view_grid 真ならいるグリッドが視界内の個体 (visible_monsters)、偽なら視界外で感知した個体 (detected_monsters)
 * @details どちらもワールドモデル (observe_creatures()) の is_visible_on_map() の個体を、
 * いるグリッドが視界内か (OBSERVED_CREATURE_ON_VIEW_GRID) で分けたもの。
 */
nlohmann::json make_observed_monsters_json(const PlayerType &player, bool on_view_grid)
{
    auto monsters = nlohmann::json::array();
    for (const auto &observed : observe_creatures(player)) {
        // The always-on visible list is deliberately direct-sight-only. ESP and
        // detection perceptions belong in detected_monsters, while look follows
        // the command's broader ml-only gate; do not unify these three gates.
        if (((observed.flags & OBSERVED_CREATURE_ON_VIEW_GRID) != 0) != on_view_grid) {
            continue;
        }

        auto monster_json = make_visible_monster_json(observed);
        // A monster can be perceived without knowing its terrain (infravision,
        // detection), and state(map=false) has no map sidecar to supply position.
        monster_json["y"] = observed.pos.y;
        monster_json["x"] = observed.pos.x;
        if (!on_view_grid) {
            monster_json["esp"] = (observed.flags & OBSERVED_CREATURE_SENSED_BY_ESP) != 0;
            monster_json["detected"] = (observed.flags & OBSERVED_CREATURE_DETECTED) != 0;
        }
        monsters.push_back(std::move(monster_json));
    }

    return monsters;
}

nlohmann::json make_visible_monsters_json(const PlayerType &player)
{
    return make_observed_monsters_json(player, true);
}

/*!
 * @brief フロアに遺された死体の一覧を返す (自動検証用)
 * @details 視認・感知の状態に依らず全て列挙する。死体はゲームの進行に影響しない
 *          デバッグ・自動検証向けの情報なので、モンスターの 3 つのゲートとは
 *          別扱いにしてある。
 */
nlohmann::json make_corpses_json(const PlayerType &player)
{
    auto corpses = nlohmann::json::array();
    const auto &floor = *player.get_floor();
    for (auto corpse_idx = 1U; corpse_idx < floor.corpses.size(); ++corpse_idx) {
        const auto &corpse = floor.get_corpse(static_cast<short>(corpse_idx));
        if (!corpse.is_valid()) {
            continue;
        }

        const auto pos = corpse.get_position();
        nlohmann::json corpse_json;
        corpse_json["corpse_idx"] = corpse_idx;
        corpse_json["race_id"] = enum2i(corpse.body.get_r_idx());
        corpse_json["y"] = pos.y;
        corpse_json["x"] = pos.x;
        corpse_json["items"] = corpse.body.get_inven_cnt() + corpse.body.get_equip_cnt();
        corpse_json["remains"] = corpse.is_skeleton() ? "skeleton" : "corpse";
        corpse_json["found"] = corpse.found;
        corpses.push_back(std::move(corpse_json));
    }

    return corpses;
}

nlohmann::json make_detected_monsters_json(const PlayerType &player)
{
    return make_observed_monsters_json(player, false);
}

using GridSignature = std::array<std::int64_t, 4>;

struct GridSignatureHash {
    std::size_t operator()(const GridSignature &signature) const noexcept
    {
        auto hash = std::size_t{ 0 };
        for (const auto value : signature) {
            hash ^= std::hash<std::int64_t>{}(value) + 0x9e3779b9U + (hash << 6) + (hash >> 2);
        }
        return hash;
    }
};

GridSignature make_grid_signature(const Grid &source_grid)
{
    // Wire bit positions are append-only; keep tools/bot/README.md in sync.
    const auto &terrain = source_grid.get_terrain(TerrainKind::MIMIC);
    const auto has_terrain = [&terrain](TerrainCharacteristics flag) { return terrain.flags.has(flag); };
    constexpr std::array<TerrainCharacteristics, 18> terrain_flags{ {
        TerrainCharacteristics::BLDG,
        TerrainCharacteristics::CAN_DIG,
        TerrainCharacteristics::DOOR,
        TerrainCharacteristics::DOWN_STAIRS,
        TerrainCharacteristics::ENTRANCE,
        TerrainCharacteristics::FLOOR,
        TerrainCharacteristics::HAS_GOLD,
        TerrainCharacteristics::LOS,
        TerrainCharacteristics::MOVE,
        TerrainCharacteristics::PERMANENT,
        TerrainCharacteristics::QUEST_ENTER,
        TerrainCharacteristics::QUEST_EXIT,
        TerrainCharacteristics::STAIRS,
        TerrainCharacteristics::STORE,
        TerrainCharacteristics::TRAP,
        TerrainCharacteristics::TUNNEL,
        TerrainCharacteristics::UP_STAIRS,
        TerrainCharacteristics::WALL,
    } };
    // Retain the tuple slot, but never expose raw internal grid state. Even a
    // remembered tile can have unobserved lighting/room/knowledge changes.
    constexpr auto flag_bits = std::int64_t{ 0 };
    auto terrain_bits = std::int64_t{ 0 };
    for (std::size_t i = 0; i < terrain_flags.size(); ++i) {
        terrain_bits |= static_cast<std::int64_t>(has_terrain(terrain_flags[i])) << i;
    }
    return { { source_grid.get_terrain_id(TerrainKind::MIMIC), flag_bits, terrain_bits, 1 } };
}

nlohmann::json make_unsafe_rows_json(const FloorType &floor)
{
    if (!floor.is_underground() || !view_unsafe_grids) {
        return nullptr;
    }

    constexpr std::string_view hex_digits = "0123456789abcdef";
    auto rows = nlohmann::json::array();
    for (auto y = 0; y < floor.height; ++y) {
        std::string row;
        for (auto x = 0; x < floor.width; x += 4) {
            auto bits = 0U;
            for (auto bit = 0; bit < 4 && x + bit < floor.width; ++bit) {
                if ((floor.get_grid({ y, x + bit }).info & CAVE_UNSAFE) != 0) {
                    bits |= 1U << bit;
                }
            }
            row.push_back(hex_digits[bits]);
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

/*!
 * @brief grid_map の runs の 1 要素 (同じ行で隣り合い、同じパレットのマスの並び)
 */
struct GridMapRun {
    int y;
    int x;
    int length;
    std::size_t palette_index;
};

nlohmann::json make_grid_map_json(const PlayerType &player)
{
    const auto &floor = *player.get_floor();
    auto palette = nlohmann::json::array();
    // 並びは JSON の値を通さずに数え、最後にまとめて JSON にする
    std::vector<GridMapRun> runs;
    auto cells = nlohmann::json::array();
    auto found_items = nlohmann::json::array();
    auto found_item_ids = nlohmann::json::array();
    auto unsafe_rows = make_unsafe_rows_json(floor);
    std::unordered_map<GridSignature, std::size_t, GridSignatureHash> palette_indices;
    // 直前に見えたマスのパレットの要素 (unordered_map の要素への参照は再ハッシュでも無効にならない)
    const std::pair<const GridSignature, std::size_t> *previous_palette = nullptr;

    const auto is_hallucinated = player.is_hallucinated();
    const MapVisibilityContext context(player);
    // Emit the player's entire memorised map (marked tiles) plus the current
    // view — not just a small window. The town is fully known from the start
    // (so the bot can see the dungeon entrance immediately, like the player),
    // and in the dungeon this lets it navigate to any already-explored feature.
    // An omitted tile supplies no new terrain observation. Clients retain
    // their own observation history rather than treating omission as deletion.
    for (const auto &pos : floor.get_area()) {
        const auto &source_grid = floor.get_grid(pos);
        const auto &terrain = source_grid.get_terrain(TerrainKind::MIMIC);
        const auto is_known = is_map_terrain_visible(context, source_grid, terrain, pos);
        // 空の nlohmann::json::array() も確保を伴うので、品の無いマス (大半のマス) で
        // 確保しない std::vector に集め、行や cell を作るときに JSON にする
        auto found_item_count = 0;
        std::vector<int> found_item_tvals;
        std::vector<nlohmann::json> found_item_id_list;
        auto visible_object_count = 0;
        std::vector<int> visible_object_tvals;
        for (const auto o_idx : source_grid.o_idx_list) {
            const auto &item = *floor.o_list[o_idx];
            if (!item.is_valid() || item.marked.has_not(OmType::FOUND)) {
                continue;
            }

            if (is_known) {
                ++visible_object_count;
                if (!is_hallucinated) {
                    visible_object_tvals.push_back(enum2i(item.bi_key.tval()));
                }
            }
            if (item.number > 0 && item.bi_key.tval() != ItemKindType::GOLD) {
                ++found_item_count;
                // Hide the real class during hallucination without changing the
                // count/row-length contract. NONE is an unknown-class placeholder.
                const auto tval = is_hallucinated ? ItemKindType::NONE : item.bi_key.tval();
                found_item_tvals.push_back(enum2i(tval));
                // tval と同順で、名前から分かる ID (sval/ego_id/artifact_id/flavor_id) を並べる。
                // 幻覚中は品の正体が分からないので null。
                found_item_id_list.push_back(make_bot_found_item_identity_json(item, is_hallucinated));
            }
        }
        if (found_item_count != 0) {
            auto found_item_row = nlohmann::json::array({ pos.y, pos.x, found_item_count });
            for (const auto tval : found_item_tvals) {
                found_item_row.push_back(tval);
            }
            found_items.push_back(std::move(found_item_row));
            // found_items と同じ順の ID 行。count は found_items 側にあるので持たない。
            auto found_item_id_row = nlohmann::json::array({ pos.y, pos.x });
            for (auto &ids : found_item_id_list) {
                found_item_id_row.push_back(std::move(ids));
            }
            found_item_ids.push_back(std::move(found_item_id_row));
        }

        if (!is_known) {
            continue;
        }

        const auto has_terrain = [&terrain](TerrainCharacteristics flag) { return terrain.flags.has(flag); };
        const auto signature = make_grid_signature(source_grid);
        // 隣り合うマスは同じ組のことが多いので、直前に見えたマスと同じならハッシュ表を引かない
        if ((previous_palette == nullptr) || (previous_palette->first != signature)) {
            const auto next_palette_index = palette_indices.size();
            const auto [palette_it, inserted] = palette_indices.try_emplace(signature, next_palette_index);
            if (inserted) {
                palette.push_back(signature);
            }
            previous_palette = &*palette_it;
        }
        const auto palette_index = previous_palette->second;

        // 同じ行で直前の並びのすぐ右にあり、同じパレットならその並びを伸ばす
        auto *last_run = runs.empty() ? nullptr : &runs.back();
        if ((last_run != nullptr) && (pos.y == last_run->y) && (pos.x == last_run->x + last_run->length) && (palette_index == last_run->palette_index)) {
            ++last_run->length;
        } else {
            runs.push_back({ pos.y, pos.x, 1, palette_index });
        }

        short visible_monster_index = 0;
        if (source_grid.is_view() && source_grid.has_monster()) {
            const auto &monster = floor.m_list[source_grid.m_idx];
            if (monster.is_valid() && monster.is_visible_on_map()) {
                visible_monster_index = source_grid.m_idx;
            }
        }
        // 追加の情報を足したときだけオブジェクトになり (null のままなら確保しない)、そのときだけ cells に載せる。
        // オブジェクトのキーは名前の順に並ぶので、y と x を後から足しても出力は変わらない
        nlohmann::json cell;
        if (visible_monster_index != 0) {
            cell["m"] = visible_monster_index;
        }
        if (visible_object_count != 0) {
            cell["o"] = visible_object_count;
            cell["t"] = visible_object_tvals;
        }
        // Sparse terrain metadata is kept in the same sidecar. These short keys
        // preserve the old record exactly without polluting the common palette.
        if (has_terrain(TerrainCharacteristics::STORE)) {
            cell["s"] = enum2i(terrain.store_sale_type);
        }
        if (has_terrain(TerrainCharacteristics::ENTRANCE)) {
            cell["e"] = source_grid.special;
        }
        if (has_terrain(TerrainCharacteristics::QUEST_ENTER) || has_terrain(TerrainCharacteristics::QUEST_EXIT)) {
            cell["q"] = source_grid.special;
        }
        if (has_terrain(TerrainCharacteristics::BLDG)) {
            cell["b"] = enum2i(terrain.building_type);
            cell["p"] = source_grid.special;
        }
        if (!cell.is_null()) {
            cell["y"] = pos.y;
            cell["x"] = pos.x;
            cells.push_back(std::move(cell));
        }
    }

    // nlohmann::json::array({ ... }) で作ると、初期化子リスト (json_ref) の要素を 1 つずつ複製するので、
    // 要素を直に積む (callgrind で、地図を 1 回作る命令数の 4〜5% にあたる)
    nlohmann::json::array_t runs_json;
    runs_json.reserve(runs.size());
    for (const auto &run : runs) {
        auto &row = runs_json.emplace_back(nlohmann::json::array()).get_ref<nlohmann::json::array_t &>();
        row.reserve(4);
        row.emplace_back(run.y);
        row.emplace_back(run.x);
        row.emplace_back(run.length);
        row.emplace_back(run.palette_index);
    }

    return {
        { "w", floor.width },
        { "h", floor.height },
        { "palette", std::move(palette) },
        { "runs", std::move(runs_json) },
        { "cells", std::move(cells) },
        { "found_items", std::move(found_items) },
        { "found_item_ids", std::move(found_item_ids) },
        { "unsafe_rows", std::move(unsafe_rows) },
    };
}

nlohmann::json make_recent_messages_json()
{
    static auto previous_message_count = 0;
    static std::string previous_latest_message = "";
    static auto initialized = false;

    auto messages = nlohmann::json::array();
    const auto current_message_count = message_num();
    const auto latest_message = current_message_count > 0 ? *message_str(0) : std::string{};
    if (!initialized) {
        initialized = true;
        previous_message_count = current_message_count;
        previous_latest_message = latest_message;
        return messages;
    }

    auto recent_message_count = std::max(0, current_message_count - previous_message_count);
    if ((recent_message_count == 0) && (latest_message != previous_latest_message)) {
        recent_message_count = std::min(1, current_message_count);
    }

    recent_message_count = std::min(recent_message_count, BOT_JSON_MAX_MESSAGES);
    messages = make_message_history_json(recent_message_count);

    previous_message_count = current_message_count;
    previous_latest_message = latest_message;
    return messages;
}

nlohmann::json make_player_status_json(const CreatureEntity &creature)
{
    return {
        { "blind", creature.is_blind() },
        { "confused", creature.is_confused() },
        { "afraid", creature.is_fearful() },
        { "poisoned", creature.is_poisoned() },
        { "stunned", creature.is_stunned() },
        { "cut", creature.is_cut() },
        { "paralyzed", creature.is_paralyzed() },
        { "hallucinated", creature.is_hallucinated() },
    };
}

nlohmann::json make_player_stats_json(const PlayerType &player)
{
    // Current vs maximal natural value per ability. The character sheet shows both
    // (a drained stat renders reduced / recoloured), so this reveals nothing the
    // player cannot already read on screen. drained = cur < max tells the bot which
    // stat to restore.
    auto stat = [&player](int index) {
        return nlohmann::json{
            { "cur", player.get_stat_cur(index) },
            { "max", player.get_stat_max(index) },
            { "use", player.get_stat_use(index) },
            { "index", player.get_stat_index(index) },
            { "drained", player.get_stat_cur(index) < player.get_stat_max(index) },
        };
    };
    return {
        { "str", stat(A_STR) },
        { "int", stat(A_INT) },
        { "wis", stat(A_WIS) },
        { "dex", stat(A_DEX) },
        { "con", stat(A_CON) },
        { "chr", stat(A_CHR) },
    };
}

/*!
 * @brief 1つの能力について、供給源ごとの有無を出力する
 * @details 装備・恒久（種族/職業/変異/性格）・一時（時限効果と構え）は別々に判定する。
 * まとめて1つの真偽値にすると「装備で得ている耐性」と「もうすぐ切れる一時耐性」が
 * 区別できず、一時耐性が切れた瞬間に無防備になる装備選択を防げないため。
 * キャラクター画面も同じ3系統を別の列として表示しているので、フェアプレイ上の
 * 開示範囲は変わらない。
 *
 * permanent は「このスナップショット時点の種族・職業・変異・性格から出ている」という
 * 意味であって、失効しない保証ではない。変身（tim_mimic）中は player_flags() が変身先の
 * 種族を参照するため、悪魔変身の火耐性のような時限の能力も permanent に載る。
 * キャラクター画面も同じく種族欄が変身先の名前に変わるだけなので表示との乖離はないが、
 * スナップショットは変身状態そのものを出していないので、消費側は permanent を
 * 「切れない」と読んではならない。
 */
nlohmann::json make_ability_sources_json(const PlayerKnownFlags &flags, tr_type flag, tr_type greater_flag = TR_FLAG_MAX)
{
    const auto has = [flag, greater_flag](const TrFlags &source) {
        return source.has(flag) || ((greater_flag != TR_FLAG_MAX) && source.has(greater_flag));
    };
    return {
        { "equipment", has(flags.equipment) },
        { "permanent", has(flags.permanent) },
        { "temporary", has(flags.temporary) },
    };
}

}

/*!
 * @brief 能力の有無を供給源ごとに出力する
 * @details 出力キーは ability_sources であって abilities ではない。#5498 の abilities は
 * 1能力 1真偽値だったので、同じキーのまま値をオブジェクトに変えると、供給源が全て false
 * でも空でないオブジェクトは Python でも JavaScript でも真と評価され、消費側は例外も出さずに
 * 「全能力あり」と誤読する。キーを分けておけば、旧来の消費側は KeyError / undefined で
 * 即座に破綻する。
 * 浮遊だけは乗馬の分を riding に出す (乗っていなければ null、浮遊する馬なら true、浮遊しない馬なら false)。
 * @param flags 装備 (鑑定済み)・常時・一時・乗馬の特性
 * @return 能力ごとの供給源の有無
 */
nlohmann::json make_bot_player_ability_sources_json(const PlayerKnownFlags &flags)
{
    // Aggregate only identified equipment flags plus intrinsic and temporary
    // flags. A known immunity upgrades its resistance on the character screen.
    const auto sources = [&flags](tr_type flag, tr_type greater_flag = TR_FLAG_MAX) {
        return make_ability_sources_json(flags, flag, greater_flag);
    };
    // 浮遊は乗っている馬で決まる (浮遊する馬なら浮遊し、浮遊しない馬なら装備などがあっても浮遊しない)。
    // キャラクター画面も riding_flags() で浮遊の行の色を変えて示している。
    auto levitation = sources(TR_LEVITATION);
    if (flags.riding.has(TR_LEVITATION)) {
        levitation["riding"] = true;
    } else if (flags.riding_negative.has(TR_LEVITATION)) {
        levitation["riding"] = false;
    } else {
        levitation["riding"] = nullptr;
    }
    return {
        { "resist_fire", sources(TR_RES_FIRE, TR_IM_FIRE) },
        { "resist_cold", sources(TR_RES_COLD, TR_IM_COLD) },
        { "resist_elec", sources(TR_RES_ELEC, TR_IM_ELEC) },
        { "resist_acid", sources(TR_RES_ACID, TR_IM_ACID) },
        { "resist_pois", sources(TR_RES_POIS) },
        { "resist_conf", sources(TR_RES_CONF) },
        { "resist_chaos", sources(TR_RES_CHAOS) },
        { "resist_blind", sources(TR_RES_BLIND) },
        { "resist_fear", sources(TR_RES_FEAR) },
        { "resist_neth", sources(TR_RES_NETHER) },
        { "resist_nexus", sources(TR_RES_NEXUS) },
        { "resist_sound", sources(TR_RES_SOUND) },
        { "resist_shard", sources(TR_RES_SHARDS) },
        { "resist_disen", sources(TR_RES_DISEN) },
        { "resist_lite", sources(TR_RES_LITE, TR_IM_LITE) },
        { "resist_dark", sources(TR_RES_DARK, TR_IM_DARK) },
        { "telepathy", sources(TR_TELEPATHY) },
        { "free_action", sources(TR_FREE_ACT) },
        { "see_invisible", sources(TR_SEE_INVIS) },
        { "hold_exp", sources(TR_HOLD_EXP) },
        // 銘 $ を刻んだ装備の警告は働かないが、キャラクター画面の装備の列と同じく装備の特性のとおりに出す。
        { "warning", sources(TR_WARNING) },
        { "slow_digest", sources(TR_SLOW_DIGEST) },
        // 突然変異の肉体の腐敗は急回復をすべて打ち消すが、キャラクター画面と同じく特性のとおりに出す
        // (種族・職業の急回復と一時の分は消え、装備と突然変異の急回復は残る)。
        { "regenerate", sources(TR_REGEN) },
        { "levitation", std::move(levitation) },
        { "reflect", sources(TR_REFLECT) },
        { "sustain_str", sources(TR_SUST_STR) },
        { "sustain_int", sources(TR_SUST_INT) },
        { "sustain_wis", sources(TR_SUST_WIS) },
        { "sustain_dex", sources(TR_SUST_DEX) },
        { "sustain_con", sources(TR_SUST_CON) },
        { "sustain_chr", sources(TR_SUST_CHR) },
    };
}

namespace {
/*!
 * @brief 免疫（ダメージ0）を供給源ごとに出力する
 * @details 耐性とは軽減率が別物（耐性は 1/3、免疫は 0）で、ability_sources では免疫を耐性に
 * 畳み込んでしまうため、どの属性を無傷で受けられるかを別に出す。装備の免疫はキャラクター
 * 画面の免疫欄、一時的な元素免疫はステータスバー（BAR_IMMFIRE 等）でプレイヤーも常時
 * 確認できる。
 */
nlohmann::json make_player_immunities_json(PlayerType *player_ptr, const PlayerKnownFlags &flags)
{
    const auto sources = [&flags](tr_type flag) {
        return nlohmann::json{
            { "equipment", flags.equipment.has(flag) },
            { "permanent", flags.permanent.has(flag) },
            { "temporary", flags.temporary.has(flag) },
        };
    };
    // 地獄だけは TR_IM_* が存在しない。スペクターの地獄無効は effect_player_nether() に
    // 種族判定として直書きされている（被害0のうえ 1/4 を回復する）ので種族から直接出す。
    auto nether = nlohmann::json{
        { "equipment", false },
        { "permanent", CreatureRace(player_ptr).equals(PlayerRaceType::SPECTRE) },
        { "temporary", false },
    };
    return {
        { "fire", sources(TR_IM_FIRE) },
        { "cold", sources(TR_IM_COLD) },
        { "elec", sources(TR_IM_ELEC) },
        { "acid", sources(TR_IM_ACID) },
        { "lite", sources(TR_IM_LITE) },
        { "dark", sources(TR_IM_DARK) },
        { "nether", std::move(nether) },
    };
}

/*!
 * @brief 弱点（被ダメージ増加）を供給源ごとに出力する
 * @details 出力の基準はキャラクター画面の表示であって、ダメージ計算式そのものではない。
 * 酸・電撃・火炎・冷気は calc_*_damage_rate() が has_vuln_*() の要因ビットを1つずつ見て
 * 変異由来なら ×2、それ以外は ×4/3 を積算するので、供給源はほぼそのまま倍率に対応する。
 * 閃光だけは calc_lite_damage_rate() が種族の TR_VUL_LITE しか見ておらず、装備由来の
 * TR_VUL_LITE はキャラクター画面には "v" として出るのにダメージには乗らない。
 * lite.equipment はその表示に合わせてあるので、消費側は倍率と同一視してはならない。
 */
nlohmann::json make_player_vulnerabilities_json(PlayerType *player_ptr, const PlayerKnownFlags &flags)
{
    // 変異「元素に弱い」は player_flags() が拾わない（has_vuln_*() が FLAG_CAUSE_MUTATION
    // として別に立てている）ため、恒久側へ明示的に足す。
    const auto has_element_mutation = player_ptr->has_mutation(PlayerMutationType::VULN_ELEM);
    const auto sources = [&flags, has_element_mutation](tr_type flag, bool elemental) {
        return nlohmann::json{
            { "equipment", flags.equipment.has(flag) },
            { "permanent", flags.permanent.has(flag) || (elemental && has_element_mutation) },
            { "temporary", flags.temporary.has(flag) },
        };
    };
    return {
        { "acid", sources(TR_VUL_ACID, true) },
        { "elec", sources(TR_VUL_ELEC, true) },
        { "fire", sources(TR_VUL_FIRE, true) },
        { "cold", sources(TR_VUL_COLD, true) },
        { "lite", sources(TR_VUL_LITE, false) },
        // has_vuln_curse() は TR_VUL_CURSE に加えて装備の CurseTraitType::VUL_CURSE も
        // 弱点の要因に数えるが、ここでは意図的に拾わない。キャラクター画面の装備欄
        // (process_inventory_characteristic()) は get_flags_known() しか見ておらず、
        // 呪い特性由来の呪力弱点はプレイヤーにはどこにも表示されないので、拾えば
        // プレイヤーが見られない情報を出すことになる。
        { "curse", sources(TR_VUL_CURSE, false) },
    };
}

const char *food_state(const PlayerType &player)
{
    if (player.get_food() < PY_FOOD_FAINT) {
        return "fainting";
    }
    if (player.get_food() < PY_FOOD_WEAK) {
        return "weak";
    }
    if (player.get_food() < PY_FOOD_ALERT) {
        return "hungry";
    }
    if (player.get_food() < PY_FOOD_FULL) {
        return "normal";
    }
    if (player.get_food() < PY_FOOD_MAX) {
        return "full";
    }

    return "gorged";
}

/*!
 * @brief 品の名前から分かる種類・エゴ・固定アーティファクト・見た目を、言語に依らない ID で出力する
 * @details 名前に出る範囲に限る。sval は aware のとき、ego_id と artifact_id は known のときだけ出す
 * (エゴ名・固定アーティファクト名も鑑定するまで名前に出ない)。ランダムアーティファクトには固定の ID が
 * 無いので artifact_id を出さない。flavor_id は aware でない品の名前に出る見た目で、その見た目を
 * flavor_name に持つ BaseitemDefinitions の行の ID を表す (見た目は同じ tval の中でゲームごとに
 * 混ぜてあるので中身は分からない)。
 * @param item 品
 * @param store_identified 店の商品として鑑定済みに扱うか
 * @return {sval, ego_id, artifact_id, flavor_id} のうち出せるものだけを持つオブジェクト
 */
nlohmann::json make_bot_item_identity_json(const ItemEntity &item, bool store_identified)
{
    const auto aware = store_identified || item.is_aware();
    const auto known = store_identified || item.is_known();
    auto result = nlohmann::json::object();
    if (aware) {
        result["sval"] = item.bi_key.sval().value_or(-1);
    } else if (const auto &record = item.get_baseitem_record(); record.is_apparent()) {
        result["flavor_id"] = record.get_appearance_id();
    }
    if (known && item.is_ego()) {
        result["ego_id"] = enum2i(item.ego_idx);
    }
    if (known && item.is_fixed_artifact()) {
        result["artifact_id"] = enum2i(item.fa_id);
    }
    return result;
}

/*!
 * @brief 床の品の一覧 (grid_map.found_item_ids) の 1 品分を出力する
 * @details 幻覚中は注視コマンドでも品の名前が分からないので null にする。
 * @param item 床の品
 * @param is_hallucinated 幻覚中か
 * @return make_bot_item_identity_json() の結果、幻覚中は null
 */
nlohmann::json make_bot_found_item_identity_json(const ItemEntity &item, bool is_hallucinated)
{
    return is_hallucinated ? nlohmann::json(nullptr) : make_bot_item_identity_json(item, false);
}

nlohmann::json make_item_json(PlayerType *player_ptr, const ItemEntity &item, bool store_identified = false)
{
    // Commercial stock is fully identified by Store::carry(), independently of
    // the player's flavor awareness. Home/museum items must use normal knowledge.
    const auto aware = store_identified || item.is_aware();
    const auto known = store_identified || item.is_known();
    auto result = nlohmann::json{
        { "name", to_json_utf8(describe_flavor(*player_ptr, item, OD_OMIT_PREFIX)) },
        { "count", item.number },
        { "tval", enum2i(item.bi_key.tval()) },
        { "aware", aware },
        { "known", known },
        { "fully_known", store_identified || item.is_fully_known() },
        { "is_equipment", item.is_equipment() },
        { "weight", item.weight },
        // This matches the player's bounty knowledge: daily targets only count
        // after they have been learned, while the fixed wanted list is public.
        { "is_bounty", item.is_bounty() },
        // Player-authored text is visible even on unidentified items.
        { "inscription", item.is_inscribed() ? to_json_utf8(*item.inscription) : "" },
    };

    // Match what the normal item description reveals. An unaware flavor does
    // not reveal its base kind, and an unidentified instance does not reveal
    // charges, pval-derived values, or remaining fuel.
    // 名前から分かる ID (sval・ego_id・artifact_id・flavor_id) は make_bot_item_identity_json() で決める。
    result.update(make_bot_item_identity_json(item, store_identified));
    if (item.ident.has(IdentificationFlag::SENSE)) {
        result["pseudo_feeling"] = pseudo_feeling_name(static_cast<item_feel_type>(item.feeling));
    }
    if (known) {
        result["charges"] = item.pval;
        result["pval"] = item.pval;
        result["fuel"] = item.fuel;
        result["timeout"] = item.timeout;
        result["is_ego"] = item.is_ego();
        result["is_artifact"] = item.is_fixed_or_random_artifact();
        result["is_cursed"] = item.is_cursed();
        result["is_broken"] = item.is_broken();
        result["to_h"] = item.to_h;
        result["to_d"] = item.to_d;
        result["to_a"] = item.to_a;
        result["ac"] = item.ac;
        result["damage_dice"] = {
            { "num", item.damage_dice.num },
            { "sides", item.damage_dice.sides },
        };
        auto known_flags = nlohmann::json::array();
        const auto flags = store_identified ? item.get_flags() : item.get_flags_known();
        for (auto i = 0; i < static_cast<int>(TR_FLAG_MAX); ++i) {
            if (flags.has(static_cast<tr_type>(i))) {
                known_flags.push_back(i);
            }
        }
        result["known_flags"] = std::move(known_flags);
        if (item.is_melee_weapon() || item.bi_key.tval() == ItemKindType::BOW) {
            const auto tval = item.bi_key.tval();
            const auto sval = item.bi_key.sval();
            const auto exp_it = player_ptr->weapon_exp.find(tval);
            if (sval && exp_it != player_ptr->weapon_exp.end()) {
                result["weapon_proficiency"] = exp_it->second[*sval];
            }
        }
    }

    return result;
}

nlohmann::json make_look_json(PlayerType *player_ptr)
{
    const auto &player = *player_ptr;
    const auto &floor = *player.get_floor();
    const auto is_hallucinated = player.is_hallucinated();
    const auto positions = target_set_prepare(*player_ptr, TARGET_LOOK);
    auto grids = nlohmann::json::array();
    grids.get_ref<nlohmann::json::array_t &>().reserve(positions.size());
    for (std::size_t index = 0; index < positions.size(); ++index) {
        const auto &pos = positions[index];
        const auto &grid = floor.get_grid(pos);
        const auto terrain_redacted = !grid.is_mark() && !player_can_see_bold(*player_ptr, pos.y, pos.x);
        const auto &terrain = terrain_redacted
                                  ? TerrainList::get_instance().get_terrain(TerrainTag::NONE)
                                  : grid.get_terrain(TerrainKind::MIMIC);
        // 幻覚中の注視コマンドはマスの中身を「何か奇妙な物」としか表示しないので、モンスターの正体と
        // 持ち物 (carried_items)、床の品 (items) を出さない。地形は地図に描かれるので出す。
        auto monster_json = nlohmann::json(nullptr);
        auto carried_items = nlohmann::json::array();
        // This look record mirrors what the look command itself reports:
        // target_set_accept() uses ml alone, so telepathy/ESP-visible monsters
        // are included as fair-play information the player can read on screen.
        // The always-on visible_monsters field intentionally remains narrower,
        // and detected_monsters is its through-wall partition; do not unify
        // these three gates.
        if (grid.has_monster()) {
            if (const auto observed = observe_creature(player, grid.m_idx); observed) {
                const auto &monster = floor.m_list[grid.m_idx];
                monster_json = make_visible_monster_json(*observed);
                if (!is_hallucinated) {
                    for (const auto i_idx : INVEN_PACK_SLOTS) {
                        const auto &item = monster.inventory[i_idx];
                        if (item && item->is_valid()) {
                            carried_items.push_back(make_item_json(player_ptr, *item));
                        }
                    }
                }
            }
        }

        auto items = nlohmann::json::array();
        if (!is_hallucinated) {
            for (const auto o_idx : grid.o_idx_list) {
                const auto &item = *floor.o_list[o_idx];
                if (item.is_valid() && item.marked.has(OmType::FOUND)) {
                    items.push_back(make_item_json(player_ptr, item));
                }
            }
        }

        grids.push_back({
            { "index", index },
            { "y", pos.y },
            { "x", pos.x },
            { "distance", Grid::calc_distance(player.get_position(), pos) },
            { "is_player_position", pos == player.get_position() },
            { "terrain", {
                             { "terrain_id", terrain.idx },
                             { "name", to_json_utf8(terrain.name) },
                             { "redacted", terrain_redacted },
                         } },
            { "monster", std::move(monster_json) },
            { "items", std::move(items) },
            { "carried_items", std::move(carried_items) },
        });
    }

    return {
        { "hallucinated", is_hallucinated },
        { "panel", {
                       { "row_min", panel_row_min },
                       { "row_max", panel_row_max },
                       { "col_min", panel_col_min },
                       { "col_max", panel_col_max },
                   } },
        { "grids", std::move(grids) },
    };
}

nlohmann::json make_inventory_json(PlayerType *player_ptr)
{
    auto items = nlohmann::json::array();
    for (const auto i_idx : INVEN_PACK_SLOTS) {
        const auto &item = player_ptr->inventory[i_idx];
        if (!item || !item->is_valid()) {
            continue;
        }

        auto entry = make_item_json(player_ptr, *item);
        entry["slot"] = std::string(1, static_cast<char>('a' + static_cast<int>(i_idx)));
        items.push_back(std::move(entry));
    }

    return items;
}

const char *equipment_slot_label(inventory_slot_type slot)
{
    switch (slot) {
    case INVEN_MAIN_HAND:
        return "main_hand";
    case INVEN_SUB_HAND:
        return "sub_hand";
    case INVEN_BOW:
        return "bow";
    case INVEN_MAIN_RING:
        return "main_ring";
    case INVEN_SUB_RING:
        return "sub_ring";
    case INVEN_NECK:
        return "neck";
    case INVEN_LITE:
        return "light";
    case INVEN_BODY:
        return "body";
    case INVEN_OUTER:
        return "outer";
    case INVEN_HEAD:
        return "head";
    case INVEN_ARMS:
        return "arms";
    case INVEN_FEET:
        return "feet";
    default:
        return "unknown";
    }
}

nlohmann::json make_equipment_json(PlayerType *player_ptr)
{
    auto items = nlohmann::json::array();
    for (const auto i_idx : INVEN_WIELDING_SLOTS) {
        const auto &item = player_ptr->inventory[i_idx];
        if (!item || !item->is_valid()) {
            continue;
        }

        auto entry = make_item_json(player_ptr, *item);
        entry["slot"] = equipment_slot_label(i_idx);
        if (item->is_full_body_armor()) {
            entry["full_body"] = true;
        }

        items.push_back(std::move(entry));
    }

    return items;
}

/*!
 * @brief 店の在庫とページング状況を出力する
 * @param player_ptr プレイヤーへの参照ポインタ
 * @param screen 出力する店舗の画面
 */
nlohmann::json make_store_json(PlayerType *player_ptr, const StoreScreen &screen)
{
    const auto &store = screen.get_store();
    const auto store_num = store.get_sale_type();
    auto items = nlohmann::json::array();
    const auto is_personal_storage = store_num == StoreSaleType::HOME || store_num == StoreSaleType::MUSEUM;
    const auto page_top = screen.get_page_top();
    const auto page_item_count = screen.get_page_item_count();
    for (auto page_pos = 0; page_pos < page_item_count; ++page_pos) {
        // The store accepts the item letter RELATIVE to the currently visible
        // page: pressing 'a' selects stock[page_top]. Only items on the
        // current page are selectable, so emit page-relative letters for the
        // current page only. Mirrors display_entry()'s labelling.
        const auto &item = *store.stock[page_top + page_pos];
        const auto letter = std::string(1, I2AU(page_pos));
        if (is_personal_storage) {
            auto entry = make_item_json(player_ptr, item);
            entry["letter"] = letter;
            items.push_back(std::move(entry));
            continue;
        }

        const auto price = price_item(*player_ptr, &item, store, StoreTradeType::PLAYER_BUYS);
        auto entry = make_item_json(player_ptr, item, true);
        entry["letter"] = letter;
        entry["name"] = to_json_utf8(describe_flavor(*player_ptr, item, OD_STORE | OD_OMIT_PREFIX));
        entry["price"] = price;
        items.push_back(std::move(entry));
    }

    // Paging facts the player already reads off the screen: the listing shows
    // one page of `page_size` slots starting at `page_top`, and the store's
    // own prompt tells the player whether more pages follow.  Without them the
    // page count can only be guessed, and a full page (letters running a..Z)
    // is NOT evidence that the stock ends there.
    return {
        { "store_type", enum2i(store_num) },
        { "stock_num", store.stock_num },
        { "page_top", page_top },
        { "page_size", screen.get_page_size() },
        { "items", items },
    };
}

/*!
 * @brief スナップショットのmessagesに何を載せるか
 * @details
 * make_recent_messages_json()はJSONL出力の連続したスナップショット間の差分を返すため、
 * 呼ぶたびにstaticな差分状態を進める。制御サーバのstateがこれを呼ぶと、
 * --bot-json-outputと併用した際にstate側が差分を消費し、JSONL側からメッセージが失われる。
 * 差分を進めてよいのは連続した記録を書くJSONL出力だけなので、出力先ごとに選べるようにする。
 */
enum class BotSnapshotMessages {
    RECENT_DIFF, //!< 前回のスナップショットからの新着 (JSONL出力用)
    HISTORY, //!< 直近の履歴 (制御サーバ用。差分状態を進めない)
};

/*!
 * @brief スナップショットの player を作る
 * @param player_ptr プレイヤーへの参照ポインタ
 * @return player のJSONオブジェクト
 */
nlohmann::json make_snapshot_player_json(PlayerType *player_ptr)
{
    const auto &player = *player_ptr;
    const auto known_flags = collect_player_known_flags(*player_ptr);
    return {
        { "y", player.y },
        { "x", player.x },
        { "can_see_own_grid", !no_lite(*player_ptr) },
        { "light_radius", player.get_cur_lite() },
        { "level", player.get_level() },
        { "hp", player.get_current_hp() },
        { "max_hp", player.get_max_hp() },
        { "mp", player.get_current_mp() },
        { "max_mp", player.get_max_mp() },
        { "exp", player.get_exp() },
        { "gold", player.get_au() },
        { "food_state", food_state(player) },
        { "speed", player.get_speed() },
        { "recalling", player.get_timed_effect(CreatureTimedEffect::WORD_RECALL) != 0 },
        { "food_type", enum2i(CreatureRace(player_ptr).food()) },
        { "class_id", enum2i(player.pclass) },
        { "race_id", enum2i(player.prace) },
        { "personality_id", enum2i(player.ppersonality) },
        { "ac", player.get_dis_ac() + player.get_dis_to_a() },
        { "skills", {
                        { "melee", player.get_skill_melee_hit() },
                        { "shooting", player.get_skill_shoot_hit() },
                        { "saving", player.get_skill_save() },
                        { "device", player.get_skill_device() },
                        { "stealth", player.get_skill_stealth() },
                        { "two_weapon", player.skill_exp.at(PlayerSkillKindType::TWO_WEAPON) },
                        { "shield", player.skill_exp.at(PlayerSkillKindType::SHIELD) },
                    } },
        { "melee", {
                       { "main_hand_blows", player.get_num_blow(0) },
                       { "sub_hand_blows", player.get_num_blow(1) },
                       { "main_hand_to_h", player.get_dis_to_h(0) },
                       { "sub_hand_to_h", player.get_dis_to_h(1) },
                       { "main_hand_to_d", player.get_dis_to_d(0) },
                       { "sub_hand_to_d", player.get_dis_to_d(1) },
                   } },
        { "status", make_player_status_json(player) },
        { "stats", make_player_stats_json(player) },
        { "ability_sources", make_bot_player_ability_sources_json(known_flags) },
        { "immunities", make_player_immunities_json(player_ptr, known_flags) },
        { "vulnerabilities", make_player_vulnerabilities_json(player_ptr, known_flags) },
    };
}

/*!
 * @brief スナップショットの floor を作る
 * @param player_ptr プレイヤーへの参照ポインタ
 * @return floor のJSONオブジェクト
 */
nlohmann::json make_snapshot_floor_json(PlayerType *player_ptr)
{
    const auto &player = *player_ptr;
    const auto &floor = *player.get_floor();
    return {
        { "dungeon_id", enum2i(floor.dungeon_id) },
        { "level", floor.dun_level },
        // The grade is player-visible: it selects the depth-display
        // color, and Ctrl-F reports the distinct grade message.
        { "feeling", DungeonFeeling::get_instance().get_feeling() },
        { "width", floor.width },
        { "height", floor.height },
        { "inside_arena", floor.inside_arena },
        { "quest_id", enum2i(floor.quest_number) },
        { "town_id", player.get_town_num() != 0 ? player.get_town_num() - 1 : -1 },
        { "town_index", player.get_town_num() },
        // True only while standing ON an actual town tile. Gate on
        // dun_level == 0: is_in_any_town() (current_town_index > 0)
        // is NOT cleared on entering a dungeon, so on its own it
        // reads true in the dungeon too. On the surface it still
        // separates the town from the open, out-of-depth wilderness
        // tile (both share dungeon_id 0 / level 0).
        { "in_town", floor.dun_level == 0 && player.get_town_num() != 0 },
    };
}

/*!
 * @brief スナップショットの progress を作る
 * @param player_ptr プレイヤーへの参照ポインタ
 * @return progress のJSONオブジェクト
 */
nlohmann::json make_snapshot_progress_json(PlayerType *player_ptr)
{
    const auto &player = *player_ptr;
    const auto &dungeons = DungeonList::get_instance();
    const auto &dungeon_records = DungeonRecords::get_instance();
    auto entered_dungeon_ids = nlohmann::json::array();
    auto dungeon_recall_depths = nlohmann::json::object();
    auto conquered_dungeon_ids = nlohmann::json::array();
    for (const auto dungeon_id : dungeon_records.collect_entered_dungeon_ids()) {
        const auto dungeon_id_value = enum2i(dungeon_id);
        const auto recall_depth = dungeon_records.get_record(dungeon_id).get_max_level();
        entered_dungeon_ids.push_back(dungeon_id_value);
        const auto dungeon_id_key = std::to_string(dungeon_id_value);
        dungeon_recall_depths.emplace(dungeon_id_key, recall_depth);
        // A conquered dungeon's final guardian is dead — its best drop is already
        // taken. The bot uses this (fair-play: the player knows which dungeons they
        // have cleared) to steer toward an UNCONQUERED dungeon it can safely clear
        // for the guardian's equipment.
        if (dungeons.get_dungeon(dungeon_id).is_conquered()) {
            conquered_dungeon_ids.push_back(enum2i(dungeon_id));
        }
    }
    return {
        { "recall_dungeon_id", enum2i(player.get_recall_dungeon()) },
        { "entered_dungeon_ids", std::move(entered_dungeon_ids) },
        { "dungeon_recall_depths", std::move(dungeon_recall_depths) },
        { "conquered_dungeon_ids", std::move(conquered_dungeon_ids) },
        // Deepest level reached in the recall-target dungeon: this
        // is exactly where Word of Recall lands and what the player
        // sees on the character screen, so it reveals nothing hidden.
        // The bot uses it to seed its deepest-level watermark, which
        // otherwise resets to 1 on every restart.
        { "recall_depth", dungeon_records.get_record(player.get_recall_dungeon()).get_max_level() },
        { "yeek_cave_conquered", dungeons.get_dungeon(DungeonId::GALGALS).is_conquered() },
        // Whether the player can Word-of-Recall into Angband. A
        // dungeon becomes recallable once its record has a max
        // level (> 0): set either by physically entering it, or
        // by hearing its rumor at the inn, which calls
        // set_max_level(mindepth) and tells the player "You can
        // recall to Angband." has_entered() alone missed the
        // rumor-unlock case, so the bot never noticed the unlock
        // and looped reading rumors. This is player-visible state,
        // not hidden information.
        { "angband_recall_unlocked", dungeon_records.get_record(DungeonId::ANGBAND).get_max_level() > 0 },
        // Towns the player knows the way to: marked visited by
        // physically entering them or by hearing the town's rumor
        // at the inn ("You know the way to ..."). The inn's
        // "Teleport to other town" menu lists exactly these towns,
        // so this mirrors player-visible state. IDs follow the
        // floor.town_id convention (town_index - 1).
        { "visited_town_ids", [] {
             std::vector<int> ids;
             const auto &records = TownRecords::get_instance();
             for (size_t i = 0; i < records.size(); i++) {
                 if (records.has_visited(i2enum<TownId>(i))) {
                     ids.push_back(static_cast<int>(i));
                 }
             }
             return ids;
         }() },
        { "quests", make_disclosed_quests_json() },
    };
}

/*!
 * @brief スナップショットの最上位の項目の名前 (BotSnapshotField と同じ順)
 */
constexpr std::array<std::string_view, enum2i(BotSnapshotField::MAX)> SNAPSHOT_FIELD_NAMES{ {
    "turn",
    "player",
    "floor",
    "progress",
    "visible_monsters",
    "detected_monsters",
    "corpses",
    "messages",
    "inventory",
    "equipment",
} };
static_assert(
    [] {
        for (auto i = 0U; i < SNAPSHOT_FIELD_NAMES.size(); ++i) {
            if (SNAPSHOT_FIELD_NAMES[i].empty()) {
                return false;
            }

            for (auto j = i + 1; j < SNAPSHOT_FIELD_NAMES.size(); ++j) {
                if (SNAPSHOT_FIELD_NAMES[i] == SNAPSHOT_FIELD_NAMES[j]) {
                    return false;
                }
            }
        }

        return true;
    }(),
    "every snapshot field must have a unique name");

/*!
 * @brief スナップショットの最上位の項目を 1 つ作る
 * @param player_ptr プレイヤーへの参照ポインタ
 * @param field 作る項目
 * @param messages_source messages に載せるメッセージの選び方
 * @return 項目の値
 * @details 項目を足したときに作り忘れないよう、default を置かずにすべての項目を挙げる
 * (挙げ忘れるとコンパイラが -Wswitch で警告する)。
 */
nlohmann::json make_snapshot_field_json(PlayerType *player_ptr, BotSnapshotField field, BotSnapshotMessages messages_source)
{
    const auto &player = *player_ptr;
    switch (field) {
    case BotSnapshotField::TURN:
        // Documented exception to the fair-play rule (user decision 2026-09-22,
        // "例外として残す"): the exact game turn is not printed anywhere, but the
        // bot uses it only for decision boundaries and log alignment.
        return AngbandWorld::get_instance().game_turn;
    case BotSnapshotField::PLAYER:
        return make_snapshot_player_json(player_ptr);
    case BotSnapshotField::FLOOR:
        return make_snapshot_floor_json(player_ptr);
    case BotSnapshotField::PROGRESS:
        return make_snapshot_progress_json(player_ptr);
    case BotSnapshotField::VISIBLE_MONSTERS:
        return make_visible_monsters_json(player);
    case BotSnapshotField::DETECTED_MONSTERS:
        return make_detected_monsters_json(player);
    case BotSnapshotField::CORPSES:
        return make_corpses_json(player);
    case BotSnapshotField::MESSAGES:
        return (messages_source == BotSnapshotMessages::HISTORY) ? make_message_history_json(BOT_JSON_MAX_MESSAGES) : make_recent_messages_json();
    case BotSnapshotField::INVENTORY:
        return make_inventory_json(player_ptr);
    case BotSnapshotField::EQUIPMENT:
        return make_equipment_json(player_ptr);
    case BotSnapshotField::MAX:
        break;
    }

    THROW_EXCEPTION(std::logic_error, "Invalid snapshot field was specified!");
}

/*!
 * @brief スナップショット本体を組み立てる
 * @param include_map grid_map を含めるか
 * @param messages_source messages に載せるメッセージの選び方
 * @param fields 載せる最上位の項目 (type と protocol_version は常に載せる)
 * @details grid_map はフロア全域を走査して作る処理で、
 * 出力量は既知の地形に依存する。地図を出さない呼び出し
 * （店内スナップショット）では作ってから消すのではなく最初から作らない。
 * fields に無い項目も、作ってから消すのではなく最初から作らない。
 */
nlohmann::json make_snapshot(PlayerType *player_ptr, bool include_map = true,
    BotSnapshotMessages messages_source = BotSnapshotMessages::RECENT_DIFF, const BotSnapshotFields &fields = make_all_bot_snapshot_fields())
{
    // JSONL の messages は前回からの差分で、作るたびに差分の位置を進める。作らずに飛ばすと、次に作ったときに古いメッセージを載せてしまう
    assert((messages_source != BotSnapshotMessages::RECENT_DIFF) || fields.has(BotSnapshotField::MESSAGES));
    const auto &player = *player_ptr;
    auto snapshot = nlohmann::json{
        { "type", "player_turn" },
        { "protocol_version", BOT_JSON_PROTOCOL_VERSION },
    };
    for (const auto field : EnumRange(BotSnapshotField::TURN, BotSnapshotField::MAX)) {
        if (fields.has(field)) {
            snapshot.emplace(std::string(SNAPSHOT_FIELD_NAMES[enum2i(field)]), make_snapshot_field_json(player_ptr, field, messages_source));
        }
    }

    if (include_map) {
        snapshot["grid_map"] = make_grid_map_json(player);
    }

    return snapshot;
}

nlohmann::json make_flag_table_json(PlayerType *player_ptr)
{
    static constexpr tr_type flags[] = {
        TR_RES_ACID,
        TR_RES_ELEC,
        TR_RES_FIRE,
        TR_RES_COLD,
        TR_RES_POIS,
        TR_RES_LITE,
        TR_RES_DARK,
        TR_RES_SHARDS,
        TR_RES_BLIND,
        TR_RES_CONF,
        TR_RES_SOUND,
        TR_RES_NETHER,
        TR_RES_NEXUS,
        TR_RES_CHAOS,
        TR_RES_DISEN,
        TR_RES_TIME,
        TR_RES_WATER,
        TR_RES_FEAR,
        TR_RES_CURSE,
        TR_SPEED,
        TR_FREE_ACT,
        TR_SEE_INVIS,
        TR_HOLD_EXP,
        TR_WARNING,
        TR_SLOW_DIGEST,
        TR_REGEN,
        TR_LEVITATION,
        TR_REFLECT,
        TR_SUST_STR,
        TR_SUST_INT,
        TR_SUST_WIS,
        TR_SUST_DEX,
        TR_SUST_CON,
        TR_SUST_CHR,
        TR_IM_ACID,
        TR_IM_ELEC,
        TR_IM_FIRE,
        TR_IM_COLD,
        TR_IM_DARK,
        TR_IM_LITE,
        TR_VUL_ACID,
        TR_VUL_ELEC,
        TR_VUL_FIRE,
        TR_VUL_COLD,
        TR_VUL_LITE,
        TR_VUL_CURSE,
        TR_SLAY_EVIL,
        TR_KILL_EVIL,
        TR_SLAY_GOOD,
        TR_KILL_GOOD,
        TR_SLAY_HUMAN,
        TR_KILL_HUMAN,
        TR_SLAY_ANIMAL,
        TR_KILL_ANIMAL,
        TR_SLAY_DRAGON,
        TR_KILL_DRAGON,
        TR_SLAY_ORC,
        TR_KILL_ORC,
        TR_SLAY_TROLL,
        TR_KILL_TROLL,
        TR_SLAY_GIANT,
        TR_KILL_GIANT,
        TR_SLAY_DEMON,
        TR_KILL_DEMON,
        TR_SLAY_UNDEAD,
        TR_KILL_UNDEAD,
        TR_BRAND_ACID,
        TR_BRAND_ELEC,
        TR_BRAND_FIRE,
        TR_BRAND_COLD,
        TR_BRAND_POIS,
        TR_BRAND_MAGIC,
        TR_VORPAL,
        TR_VAMPIRIC,
        TR_CHAOTIC,
        TR_FORCE_WEAPON,
        TR_IMPACT,
        TR_EARTHQUAKE,
        TR_BLESSED,
        TR_ESP_ANIMAL,
        TR_ESP_UNDEAD,
        TR_ESP_DEMON,
        TR_ESP_ORC,
        TR_ESP_TROLL,
        TR_ESP_GIANT,
        TR_ESP_DRAGON,
        TR_ESP_HUMAN,
        TR_ESP_EVIL,
        TR_ESP_GOOD,
        TR_ESP_NONLIVING,
        TR_ESP_UNIQUE,
        TR_TELEPATHY,
        TR_THROW,
        TR_BLOWS,
        TR_XTRA_SHOTS,
        TR_MAGIC_MASTERY,
        TR_DEC_MANA,
        TR_EASY_SPELL,
        TR_INFRA,
        TR_STEALTH,
        TR_SEARCH,
        TR_TUNNEL,
        TR_ACTIVATE,
        TR_RIDING,
        TR_LITE_1,
        TR_LITE_2,
        TR_LITE_3,
        TR_LITE_M1,
        TR_LITE_M2,
        TR_LITE_M3,
        TR_AGGRAVATE,
        TR_TY_CURSE,
        TR_ADD_L_CURSE,
        TR_ADD_H_CURSE,
        TR_PERSISTENT_CURSE,
        TR_DRAIN_EXP,
        TR_DRAIN_HP,
        TR_DRAIN_MANA,
        TR_FAST_DIGEST,
        TR_SLOW_REGEN,
        TR_COWARDICE,
        TR_LOW_MELEE,
        TR_LOW_AC,
        TR_HARD_SPELL,
        TR_NO_TELE,
        TR_NO_MAGIC,
        TR_BERS_RAGE,
        TR_SH_FIRE,
        TR_SH_ELEC,
        TR_SH_COLD,
        TR_SELF_FIRE,
        TR_SELF_ELEC,
        TR_SELF_COLD,
        TR_INVULN_ARROW,
        TR_SUPPORTIVE,
        TR_DOWN_SAVING,
    };
    const auto known_flags = collect_player_known_flags(*player_ptr);

    auto rows = nlohmann::json::array();
    for (const auto flag : flags) {
        auto equipment = nlohmann::json::array();
        for (const auto slot : INVEN_WIELDING_SLOTS) {
            equipment.push_back({
                { "slot", equipment_slot_label(slot) },
                { "has", player_ptr->inventory[slot]->get_flags_known().has(flag) },
            });
        }
        rows.push_back({
            { "flag_id", enum2i(flag) },
            { "equipment", std::move(equipment) },
            { "player", known_flags.permanent.has(flag) },
            { "temporary", known_flags.temporary.has(flag) },
            { "immunity", known_flags.immunity.has(flag) },
            { "temporary_immunity", known_flags.temporary_immunity.has(flag) },
            { "vulnerability", known_flags.vulnerability.has(flag) },
        });
    }
    return rows;
}

nlohmann::json disclosed_stat_maximum(const PlayerType &player, int stat_id)
{
    return (player.has_knowledge(KNOW_STAT) || player.get_stat_max(stat_id) == player.get_stat_max_max(stat_id))
               ? nlohmann::json(player.get_stat_max_max(stat_id))
               : nlohmann::json(nullptr);
}

nlohmann::json make_character_json(PlayerType *player_ptr)
{
    auto &player = *player_ptr;
    std::array<int, 2> damage{};
    std::array<int, 2> to_h{};
    calc_player_two_hands(player, damage.data(), to_h.data());
    int shots = 0;
    int shot_frac = 0;
    const auto &bow = *player.inventory[INVEN_BOW];
    calc_player_shot_params(player, player.inventory[INVEN_BOW].get(), &shots, &shot_frac);
    auto stat_details = nlohmann::json::array();
    for (auto i = 0; i < A_MAX; ++i) {
        stat_details.push_back({
            { "stat_id", i },
            { "top", player.get_stat_top(i) },
            { "maximum", disclosed_stat_maximum(player, i) },
            { "at_maximum", player.get_stat_max(i) == player.get_stat_max_max(i) },
        });
    }
    auto mutations = nlohmann::json::array();
    for (auto i = 0; i < enum2i(PlayerMutationType::MAX); ++i) {
        if (player.has_mutation(i2enum<PlayerMutationType>(i))) {
            mutations.push_back(i);
        }
    }
    PlayerRealm realms(*player_ptr);
    auto realm_json = nlohmann::json::array();
    for (const auto &realm : { realms.realm1(), realms.realm2() }) {
        if (realm.is_available()) {
            realm_json.push_back({ { "id", enum2i(realm.to_enum()) }, { "name", to_json_utf8(realm.get_name().string()) } });
        }
    }
    auto shooting_multiplier = 0;
    if (bow.is_valid()) {
        shooting_multiplier = (bow.get_arrow_magnification() + (player.has_xtra_might() ? 1 : 0)) * (100 + static_cast<int>(adj_str_td[player.get_stat_index(A_STR)]) - 128);
    }
    return {
        { "skills", {
                        { "thn", player.get_skill_melee_hit() },
                        { "thb", player.get_skill_shoot_hit() },
                        { "sav", player.get_skill_save() },
                        { "dev", player.get_skill_device() },
                        { "stl", player.get_skill_stealth() },
                        { "dis", player.get_skill_disarm() },
                        { "srh", player.get_skill_search() },
                        { "fos", player.get_skill_perception() },
                        { "dig", player.get_skill_dig() },
                    } },
        { "ranged", {
                        { "to_h_b", player.get_to_h_b() },
                        { "shots", shots },
                        { "shot_frac", shot_frac },
                        { "shooting_multiplier", shooting_multiplier },
                        { "see_infra", player.get_infravision() },
                    } },
        { "melee", {
                       { "expected_damage_x100", { damage[0], damage[1] } },
                       { "expected_damage_per_round_x100", { player.get_num_blow(0) * damage[0], player.get_num_blow(1) * damage[1] } },
                       { "bare_hand", !has_melee_weapon(*player_ptr, INVEN_MAIN_HAND) && !has_melee_weapon(*player_ptr, INVEN_SUB_HAND) },
                       { "two_handed", has_two_handed_weapons(*player_ptr) },
                       { "monk_stance", enum2i(CreatureClass(*player_ptr).get_monk_stance()) },
                   } },
        { "stats", std::move(stat_details) },
        { "age", player.get_age() },
        { "height", player.get_ht() },
        { "weight", player.get_wt() },
        { "alignment", player.alignment },
        { "realms", std::move(realm_json) },
        { "chaos_patron", player.get_patron() },
        { "mutations", std::move(mutations) },
        { "characteristics", make_flag_table_json(player_ptr) },
    };
}

nlohmann::json make_artifacts_knowledge_json(PlayerType *player_ptr, bool identified)
{
    auto rows = nlohmann::json::array();
    const auto &artifacts = ArtifactList::get_instance();
    const auto &records = ArtifactRecords::get_instance();
    // bakabakaband の ArtifactRecords は id 集約メソッドを持たないため、ArtifactList を走査して
    // 名称既知 (get_known) / 生成済 (get_generated) で絞り込む。
    for (const auto &[id, artifact] : artifacts) {
        const auto disclosed = identified ? records.get_generated(id) : records.get_known(id);
        if (!disclosed) {
            continue;
        }

        ItemEntity item(artifact.bi_key);
        item.fa_id = id;
        item.ident.set(IdentificationFlag::STORE);
        rows.push_back({ { "id", enum2i(id) }, { "name", make_item_json(player_ptr, item)["name"] } });
    }
    return rows;
}

nlohmann::json make_knowledge_json(PlayerType *player_ptr, BotKnowledgeCategory category)
{
    static constexpr const char *slugs[] = {
        "artifacts_known",
        "artifacts_identified",
        "objects_known",
        "uniques_alive",
        "uniques_dead",
        "bounty",
        "home",
        "equip_resistances",
        "features",
        "self_info",
        "mutations",
        "weapon_exp",
        "spell_exp",
        "skill_exp",
        "virtues",
        "dungeons",
        "quests",
        "pets",
        "autopick",
    };
    // bakabakaband の do_cmd_knowledge メニューキー配置に合わせる (上流と異なる)。
    // ARTIFACTS_IDENTIFIED は bakabakaband に個別メニューが無いため KNOWN と同じ '1' を割当てる。
    static constexpr const char keys[] = { '1', '1', '2', '3', '4', '7', '9', '0', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', '8', 'k' };
    static_assert(sizeof(slugs) / sizeof(slugs[0]) == enum2i(BotKnowledgeCategory::MAX));
    static_assert(sizeof(keys) / sizeof(keys[0]) == enum2i(BotKnowledgeCategory::MAX));
    const auto index = enum2i(category);
    auto result = nlohmann::json{ { "category", slugs[index] }, { "menu_key", std::string(1, keys[index]) } };
    auto rows = nlohmann::json::array();
    switch (category) {
    case BotKnowledgeCategory::ARTIFACTS_KNOWN:
    case BotKnowledgeCategory::ARTIFACTS_IDENTIFIED:
        result["artifacts"] = make_artifacts_knowledge_json(player_ptr, category == BotKnowledgeCategory::ARTIFACTS_IDENTIFIED);
        break;
    case BotKnowledgeCategory::OBJECTS_KNOWN:
        for (const auto id : BaseitemList::get_instance().collect_valid_bi_ids()) {
            const auto &record = BaseitemRecords::get_instance().get_record(id);
            const auto &baseitem = BaseitemList::get_instance().get_baseitem(id);
            const auto has_allocation = std::any_of(baseitem.alloc_tables.begin(), baseitem.alloc_tables.end(), [](const auto &table) { return table.chance > 0; });
            if (!record.is_apparent() || !record.is_aware() || !has_allocation) {
                continue;
            }
            rows.push_back({ { "id", id }, { "tval", enum2i(baseitem.bi_key.tval()) }, { "sval", baseitem.bi_key.sval().value_or(-1) },
                { "name", to_json_utf8(baseitem.stripped_name()) } });
        }
        result["objects"] = std::move(rows);
        break;
    case BotKnowledgeCategory::UNIQUES_ALIVE:
    case BotKnowledgeCategory::UNIQUES_DEAD: {
        const auto alive = category == BotKnowledgeCategory::UNIQUES_ALIVE;
        const auto &records = MonraceRecords::get_instance();
        for (const auto &[id, monrace] : MonraceList::get_instance()) {
            if (!records.has_been_seen(id) || !monrace->is_valid() || !MonraceService::should_display(id, alive)) {
                continue;
            }
            rows.push_back({ { "id", enum2i(id) }, { "name", to_json_utf8(monrace->name.string()) }, { "level", monrace->level } });
        }
        result["uniques"] = std::move(rows);
        break;
    }
    case BotKnowledgeCategory::BOUNTY: {
        const auto &world = AngbandWorld::get_instance();
        result["today"] = world.knows_daily_bounty
                              ? nlohmann::json{ { "id", enum2i(world.today_mon) }, { "name", to_json_utf8(world.get_today_bounty().name.string()) } }
                              : nlohmann::json(nullptr);
        for (const auto &[id, achieved] : world.bounties) {
            if (!achieved) {
                rows.push_back({ { "id", enum2i(id) }, { "name", to_json_utf8(MonraceList::get_instance().get_monrace(id).name.string()) } });
            }
        }
        result["wanted"] = std::move(rows);
        break;
    }
    case BotKnowledgeCategory::HOME: {
        const auto &store = TownList::get_instance().get_town(TownId::OUTPOST).get_store(StoreSaleType::HOME);
        for (auto i = 0; i < store.stock_num; ++i) {
            auto item = make_item_json(player_ptr, *store.stock[i]);
            item["slot"] = i;
            rows.push_back(std::move(item));
        }
        result["items"] = std::move(rows);
        break;
    }
    case BotKnowledgeCategory::EQUIP_RESISTANCES: {
        const auto add_item = [&](const ItemEntity &item, std::string_view source, int slot) {
            if (!item.is_valid() || !item.is_fully_known() || !item.is_equipment()) {
                return;
            }
            auto row = make_item_json(player_ptr, item);
            row["source"] = source;
            row["slot"] = slot;
            rows.push_back(std::move(row));
        };
        for (const auto slot : INVEN_WIELDING_SLOTS) {
            add_item(*player_ptr->inventory[slot], "equipment", slot);
        }
        for (const auto slot : INVEN_PACK_SLOTS) {
            add_item(*player_ptr->inventory[slot], "inventory", slot);
        }
        const auto &home = TownList::get_instance().get_town(TownId::OUTPOST).get_store(StoreSaleType::HOME);
        for (auto slot = 0; slot < home.stock_num; ++slot) {
            add_item(*home.stock[slot], "home", slot);
        }
        result["equipment"] = std::move(rows);
        break;
    }
    case BotKnowledgeCategory::FEATURES:
        for (const auto &terrain : TerrainList::get_instance()) {
            if (!terrain.name.empty() && terrain.mimic == terrain.idx) {
                rows.push_back({ { "id", terrain.idx }, { "name", to_json_utf8(terrain.name) } });
            }
        }
        result["features"] = std::move(rows);
        break;
    case BotKnowledgeCategory::SELF_INFO:
        result["life_rating"] = player_ptr->has_knowledge(KNOW_HPRATE) ? nlohmann::json(player_ptr->calc_life_rating()) : nlohmann::json(nullptr);
        for (auto i = 0; i < A_MAX; ++i) {
            rows.push_back({ { "stat_id", i }, { "maximum", disclosed_stat_maximum(*player_ptr, i) } });
        }
        result["stat_limits"] = std::move(rows);
        break;
    case BotKnowledgeCategory::MUTATIONS:
        for (auto i = 0; i < enum2i(PlayerMutationType::MAX); ++i) {
            if (player_ptr->has_mutation(i2enum<PlayerMutationType>(i))) {
                rows.push_back(i);
            }
        }
        result["mutation_ids"] = std::move(rows);
        break;
    case BotKnowledgeCategory::WEAPON_EXP:
        for (const auto &baseitem : BaseitemList::get_instance()) {
            const auto tval = baseitem.bi_key.tval();
            const auto sval = baseitem.bi_key.sval();
            const auto displayed_tval = tval == ItemKindType::SWORD || tval == ItemKindType::POLEARM || tval == ItemKindType::HAFTED || tval == ItemKindType::DIGGING || tval == ItemKindType::BOW;
            const auto excluded_bow = tval == ItemKindType::BOW && sval && (*sval == SV_CRIMSON || *sval == SV_HARP);
            const auto exp_it = player_ptr->weapon_exp.find(tval);
            const auto max_it = player_ptr->weapon_exp_max.find(tval);
            if (displayed_tval && !excluded_bow && sval && exp_it != player_ptr->weapon_exp.end() && max_it != player_ptr->weapon_exp_max.end()) {
                rows.push_back({ { "tval", enum2i(tval) }, { "sval", *sval }, { "name", to_json_utf8(baseitem.stripped_name()) },
                    { "exp", exp_it->second[*sval] }, { "max", max_it->second[*sval] },
                    { "rank", enum2i(PlayerSkill::weapon_skill_rank(exp_it->second[*sval])) } });
            }
        }
        result["weapons"] = std::move(rows);
        break;
    case BotKnowledgeCategory::SKILL_EXP:
        for (const auto skill : PLAYER_SKILL_KIND_TYPE_RANGE) {
            rows.push_back({ { "id", enum2i(skill) }, { "name", to_json_utf8(PlayerSkill::skill_name(skill)) },
                { "exp", player_ptr->skill_exp[skill] } });
        }
        result["skills"] = std::move(rows);
        break;
    case BotKnowledgeCategory::VIRTUES:
        for (const auto &[virtue_type, value] : player_ptr->virtues) {
            const auto name_it = virtue_names.find(virtue_type);
            const auto name = name_it != virtue_names.end() ? to_json_utf8(name_it->second) : _("不明", "Oops. No info");
            rows.push_back({ { "id", enum2i(virtue_type) }, { "name", name },
                { "value", value } });
        }
        result["virtues"] = std::move(rows);
        break;
    case BotKnowledgeCategory::QUESTS:
        result["quests"] = make_disclosed_quests_json();
        break;
    case BotKnowledgeCategory::PETS: {
        const auto is_hallucinated = player_ptr->is_hallucinated();
        for (auto i = 1; i < player_ptr->get_floor()->m_max; ++i) {
            const auto &monster = player_ptr->get_floor()->m_list[i];
            if (monster.is_valid() && monster.is_pet()) {
                rows.push_back(make_bot_pet_row_json(i, monster, is_hallucinated));
            }
        }
        result["pets"] = std::move(rows);
        break;
    }
    case BotKnowledgeCategory::AUTOPICK:
        for (const auto &entry : autopick_list) {
            rows.push_back({ { "rule", to_json_utf8(autopick_line_from_entry(entry)) } });
        }
        result["rules"] = std::move(rows);
        break;
    case BotKnowledgeCategory::SPELL_EXP: {
        PlayerRealm realms(*player_ptr);
        auto offset = 0;
        for (const auto &realm : { realms.realm1(), realms.realm2() }) {
            if (!realm.is_available()) {
                offset += 32;
                continue;
            }
            for (auto spell_id = 0; spell_id < 32; ++spell_id) {
                const auto &spell = realm.get_spell_info(spell_id);
                if (!spell.is_learnable()) {
                    continue;
                }
                const auto exp = player_ptr->spell_exp[offset + spell_id];
                const auto is_hissatsu = realm.equals(RealmType::HISSATSU);
                rows.push_back({ { "realm_id", enum2i(realm.to_enum()) }, { "spell_id", spell_id },
                    { "name", to_json_utf8(realm.get_spell_name(spell_id)) },
                    { "exp", is_hissatsu ? nlohmann::json(nullptr) : nlohmann::json(exp) },
                    { "rank", is_hissatsu ? nlohmann::json(nullptr) : nlohmann::json(enum2i(PlayerSkill::spell_skill_rank(exp))) },
                    { "masked", is_hissatsu } });
            }
            offset += 32;
        }
        result["spells"] = std::move(rows);
        break;
    }
    case BotKnowledgeCategory::DUNGEONS:
        for (const auto &[dungeon_id, dungeon] : DungeonList::get_instance()) {
            const auto &record = DungeonRecords::get_instance().get_record(dungeon_id);
            if (record.has_entered()) {
                rows.push_back({ { "id", enum2i(dungeon_id) }, { "name", to_json_utf8(dungeon->name) },
                    { "max_level", record.get_max_level() }, { "conquered", dungeon->is_conquered() } });
            }
        }
        result["dungeons"] = std::move(rows);
        break;
    case BotKnowledgeCategory::MAX:
        break;
    }
    return result;
}

using BotJsonClock = std::chrono::steady_clock;

constexpr std::streamoff BOT_TIMING_MAX_BYTES = 10LL * 1024 * 1024;
constexpr std::size_t BOT_TIMING_BACKUPS = 3;

void validate_timing_path(const std::filesystem::path &path, const std::filesystem::path &json_path)
{
    // Inspect the entry itself: exists() would miss dangling symlinks and an
    // ofstream would follow them when creating/truncating the target.
    std::error_code error;
    const auto status = std::filesystem::symlink_status(path, error);
    if (status.type() == std::filesystem::file_type::not_found) {
        return;
    }
    if (error) {
        throw std::filesystem::filesystem_error("inspect timing path", path, error);
    }
    if (!std::filesystem::is_regular_file(status)) {
        throw std::runtime_error("timing path is not a regular non-symlink file");
    }
    if (std::filesystem::equivalent(path, json_path)) {
        throw std::runtime_error("timing path aliases JSON output");
    }
    if (std::filesystem::hard_link_count(path) > 1) {
        throw std::runtime_error("timing path has multiple hard links");
    }
}

void rotate_timing_log(const std::filesystem::path &path, const std::filesystem::path &json_path)
{
    std::array<std::filesystem::path, BOT_TIMING_BACKUPS + 1> paths;
    paths[0] = path;
    for (std::size_t i = 1; i < paths.size(); ++i) {
        paths[i] = path;
        paths[i] += "." + std::to_string(i);
    }

    // Check every destination before removing/renaming anything. The user may
    // have chosen a backup name (or an alias of it) for the live JSON stream.
    for (const auto &candidate : paths) {
        validate_timing_path(candidate, json_path);
    }

    std::filesystem::remove(paths.back());
    for (std::size_t i = BOT_TIMING_BACKUPS; i > 0; --i) {
        if (std::filesystem::exists(paths[i - 1])) {
            std::filesystem::rename(paths[i - 1], paths[i]);
        }
    }
}

std::int64_t elapsed_microseconds(BotJsonClock::time_point start)
{
    return std::chrono::duration_cast<std::chrono::microseconds>(BotJsonClock::now() - start).count();
}

void write_snapshot(const nlohmann::json &snapshot, std::int64_t build_us)
{
    const auto dump_started = BotJsonClock::now();
    const auto serialized = snapshot.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    const auto dump_us = elapsed_microseconds(dump_started);
    if (arg_bot_json_output_path == "-") {
        std::cout << serialized << '\n';
        std::cout.flush();
        return;
    }

    static std::ofstream ofs;
    static std::string opened_path;
    static unsigned int output_open_attempts = 0;
    static bool output_disabled = false;
    static std::ofstream timing_ofs;
    static std::filesystem::path timing_path;
    static unsigned int timing_open_attempts = 0;
    static bool timing_disabled = false;
    if (!output_disabled && (!ofs.is_open() || opened_path != arg_bot_json_output_path)) {
        ofs.close();
        ofs.clear();
        timing_ofs.close();
        timing_ofs.clear();
        opened_path = arg_bot_json_output_path;
        if (arg_bot_json_timing && !timing_disabled) {
            try {
                timing_path = std::filesystem::absolute(std::filesystem::path(opened_path));
                timing_path += ".timing.log";
            } catch (const std::filesystem::filesystem_error &error) {
                std::cerr << "BOT JSON timing disabled: " << error.what() << '\n';
                timing_disabled = true;
            }
        }
        // Truncate at session start so the log does not grow without bound
        // across runs (full-map snapshots are large); the client tails it live.
        ofs.open(opened_path, std::ios::out | std::ios::trunc);
        if (ofs) {
            output_open_attempts = 0;
        } else if (++output_open_attempts >= 2) {
            std::cerr << "BOT JSON output disabled after two consecutive failed opens: " << opened_path << '\n';
            output_disabled = true;
        }
    }

    if (!ofs) {
        return;
    }

    // The bot only consumes the newest complete snapshot. Bound the live JSONL
    // instead of retaining an ever-growing history; the client detects the
    // shrink and resumes reading from the new first line.
    if (ofs.tellp() >= BOT_JSON_OUTPUT_MAX_BYTES) {
        ofs.close();
        ofs.clear();
        ofs.open(opened_path, std::ios::out | std::ios::trunc);
        if (!ofs) {
            if (++output_open_attempts >= 2) {
                std::cerr << "BOT JSON output disabled after two consecutive failed opens: " << opened_path << '\n';
                output_disabled = true;
            }
            return;
        }
        output_open_attempts = 0;
    }

    const auto write_started = BotJsonClock::now();
    ofs << serialized << '\n';
    ofs.flush();
    const auto write_us = elapsed_microseconds(write_started);

    if (!arg_bot_json_timing || timing_disabled) {
        return;
    }

    if (!timing_disabled && !timing_ofs.is_open()) {
        // The JSON stream is already open, so equivalent() also detects case
        // aliases on Windows and existing hard/symbolic links to the same file.
        try {
            validate_timing_path(timing_path, opened_path);
        } catch (const std::exception &error) {
            std::cerr << "BOT JSON timing disabled: " << error.what() << '\n';
            timing_disabled = true;
        }
        if (!timing_disabled) {
            timing_ofs.open(timing_path, std::ios::out | std::ios::trunc);
            if (timing_ofs) {
                timing_open_attempts = 0;
            } else if (++timing_open_attempts >= 2) {
                std::cerr << "BOT JSON timing disabled after two failed opens: " << timing_path << '\n';
                timing_disabled = true;
            }
        }
    }
    if (!timing_disabled && timing_ofs.is_open() && timing_ofs) {
        if (timing_ofs.tellp() >= BOT_TIMING_MAX_BYTES) {
            timing_ofs.close();
            try {
                if (!timing_ofs) {
                    throw std::runtime_error("failed to close timing log");
                }
                rotate_timing_log(timing_path, opened_path);
                validate_timing_path(timing_path, opened_path);
                timing_ofs.open(timing_path, std::ios::out | std::ios::trunc);
                if (!timing_ofs) {
                    throw std::runtime_error("failed to reopen timing log");
                }
            } catch (const std::exception &error) {
                std::cerr << "BOT JSON timing disabled: " << error.what() << '\n';
                timing_disabled = true;
                return;
            }
        }
        const auto snapshot_type = snapshot.contains("type") ? snapshot.at("type").get<std::string>() : "player_turn";
        const auto snapshot_turn = snapshot.contains("turn") ? snapshot.at("turn") : nlohmann::json(0);
        timing_ofs << "type=" << snapshot_type << " turn=" << snapshot_turn
                   << " build_us=" << build_us << " dump_us=" << dump_us << " write_us=" << write_us
                   << " bytes=" << serialized.size() << '\n';
        timing_ofs.flush();
        if (!timing_ofs) {
            std::cerr << "BOT JSON timing disabled: failed to write timing log\n";
            timing_disabled = true;
            timing_ofs.close();
        }
    }
}
}

/*!
 * @brief ゲーム内部の文字コードの文字列をJSONに載せられるUTF-8文字列へ変換する
 * @param str 変換する文字列
 * @return UTF-8に変換した文字列。変換に失敗した場合は代替文字列
 * @details 変換の失敗でスナップショットやリクエスト全体を落とさないよう、代替文字列で穴埋めする。
 */
std::string to_json_utf8(std::string_view str)
{
    return sys_to_utf8(str).value_or("<encoding-error>");
}

/*!
 * @brief メッセージ履歴を新しい順ではなく古い順に並べて生成する
 * @param count 取得する件数 (履歴の件数を超える分と負値は切り詰める)
 * @return メッセージ文字列のJSON配列
 */
nlohmann::json make_message_history_json(int count)
{
    auto messages = nlohmann::json::array();
    for (auto age = std::clamp<int>(count, 0, message_num()); age-- > 0;) {
        messages.push_back(to_json_utf8(*message_str(age)));
    }

    return messages;
}

/*!
 * @brief 知識メニューのペットの一覧 (knowledge.pets) の 1 行を出力する
 * @details 幻覚中の画面の一覧はペットの名前をでたらめな種族名にするので、ほかのモンスターの記録と同じく種族を伏せる。
 * @param index モンスターの番号
 * @param monster ペット
 * @param is_hallucinated 幻覚中か
 * @return {index, race_id, name}、幻覚中は {index, hallucinated: true}
 */
nlohmann::json make_bot_pet_row_json(int index, const CreatureEntity &monster, bool is_hallucinated)
{
    if (is_hallucinated) {
        return { { "index", index }, { "hallucinated", true } };
    }

    return { { "index", index }, { "race_id", enum2i(monster.get_r_idx()) }, { "name", to_json_utf8(monster.get_monrace().name.string()) } };
}

/*!
 * @brief 見えているクリーチャー 1 体の行を作る (visible_monsters / detected_monsters / 注視の monster)
 * @param observed ワールドモデル (observe_creature()) の観測結果
 * @return {index, race_id, name, health, 状態}、幻覚中は {index, hallucinated: true, pet}
 */
nlohmann::json make_bot_visible_monster_json(const ObservedCreature &observed)
{
    return make_visible_monster_json(observed);
}

namespace {
const BotScreen *current_bot_screen = nullptr; //!< 開いている画面 (BotScreenScope が登録する)
}

/*!
 * @brief スナップショットの最上位の項目をすべて選んだものを返す
 * @return すべての項目
 */
BotSnapshotFields make_all_bot_snapshot_fields()
{
    return BotSnapshotFields(EnumRange(BotSnapshotField::TURN, BotSnapshotField::MAX));
}

/*!
 * @brief スナップショットの最上位の項目を名前から探す
 * @param name 項目の名前 (スナップショットのキー)
 * @return 項目 (選べる項目の名前でなければ tl::nullopt)
 */
tl::optional<BotSnapshotField> find_bot_snapshot_field(std::string_view name)
{
    for (auto i = 0U; i < SNAPSHOT_FIELD_NAMES.size(); ++i) {
        if (SNAPSHOT_FIELD_NAMES[i] == name) {
            return i2enum<BotSnapshotField>(i);
        }
    }

    return tl::nullopt;
}

/*!
 * @brief 制御サーバの state の fields から、載せる最上位の項目を読む
 * @param names fields の値 (null ならすべての項目)
 * @return 載せる項目。読めなければエラーの内容
 * @details 打ち間違いに気づけるよう、選べない項目の名前はエラーにする。
 */
tl::expected<BotSnapshotFields, std::string> parse_bot_snapshot_fields(const nlohmann::json &names)
{
    if (names.is_null()) {
        return make_all_bot_snapshot_fields();
    }

    if (!names.is_array()) {
        return tl::make_unexpected("\"fields\" must be an array of strings");
    }

    BotSnapshotFields fields;
    for (auto i = 0U; i < names.size(); ++i) {
        const auto &name = names[i];
        if (!name.is_string()) {
            return tl::make_unexpected("\"fields\"[" + std::to_string(i) + "] must be a string");
        }

        const auto &name_str = name.get_ref<const std::string &>();
        const auto field = find_bot_snapshot_field(name_str);
        if (!field) {
            return tl::make_unexpected("unknown field \"" + name_str + "\" in \"fields\"");
        }

        fields.set(*field);
    }

    return fields;
}

/*!
 * @brief 選べるスナップショットの最上位の項目の名前の一覧を返す
 * @return 名前の配列
 */
nlohmann::json make_bot_snapshot_field_names_json()
{
    return SNAPSHOT_FIELD_NAMES;
}

/*!
 * @brief ゲームの内部状態のスナップショットをJSONで生成する
 * @param creature プレイヤーへの参照
 * @param include_map grid_mapを含めるか (登録された画面が地図を省くときは含めない)
 * @param fields 載せる最上位の項目 (登録された画面の情報は fields によらず載せる)
 * @return スナップショットのJSONオブジェクト
 * @details
 * --bot-json-outputの有無に関わらず生成する。制御サーバから利用する。
 * messagesは差分ではなく履歴を載せる。リクエストの度に差分を進めると、
 * --bot-json-outputと併用した際にJSONL側からメッセージが失われるためである。
 */
nlohmann::json make_bot_json_snapshot(CreatureEntity &creature, bool include_map, const BotSnapshotFields &fields)
{
    auto *player_ptr = &static_cast<PlayerType &>(creature);
    const auto should_include_map = include_map && ((current_bot_screen == nullptr) || current_bot_screen->include_map);
    auto snapshot = make_snapshot(player_ptr, should_include_map, BotSnapshotMessages::HISTORY, fields);
    if (current_bot_screen != nullptr) {
        current_bot_screen->add_to_snapshot(snapshot, player_ptr);
    }

    return snapshot;
}

/*!
 * @brief 画面を登録する
 * @param screen 画面の情報を足す処理と、地図を載せてよいか
 */
BotScreenScope::BotScreenScope(BotScreen screen)
    : registered(std::move(screen))
    , previous(current_bot_screen)
{
    assert(this->registered.add_to_snapshot);
    current_bot_screen = &this->registered;
}

/*!
 * @brief 画面の登録を解除し、前の登録に戻す
 * @details 登録とは逆の順に解除すること (後に登録したスコープより先に解除すると、解除した登録を指したままになる)
 */
BotScreenScope::~BotScreenScope()
{
    assert(current_bot_screen == &this->registered);
    current_bot_screen = this->previous;
}

namespace {
BotDrawnScreenScope *current_bot_drawn_screen = nullptr; //!< いちばん内側の BotDrawnScreenScope
}

/*!
 * @brief 描いた画面を登録するスコープを始める (まだ何も登録しない)
 */
BotDrawnScreenScope::BotDrawnScreenScope()
    : previous(current_bot_drawn_screen)
{
    current_bot_drawn_screen = this;
}

/*!
 * @brief 描いた画面の登録を外し、外側のスコープに戻す
 * @details 始めたときとは逆の順に終えること
 */
BotDrawnScreenScope::~BotDrawnScreenScope()
{
    assert(current_bot_drawn_screen == this);
    current_bot_drawn_screen = this->previous;
}

/*!
 * @brief いちばん内側の BotDrawnScreenScope の登録を、描いた中身で登録し直す
 * @param screen 描いた中身を足す処理と、地図を載せてよいか
 * @pre BotDrawnScreenScope があること
 */
void show_bot_drawn_screen(BotScreen screen)
{
    assert(current_bot_drawn_screen != nullptr);
    current_bot_drawn_screen->registered.emplace(std::move(screen));
}

/*!
 * @brief 一覧を隠したときに、いちばん内側の BotDrawnScreenScope の登録を外す
 * @details 描くときと同じく、いちばん内側のスコープに作用する。スコープが無ければ何もしない
 */
void hide_bot_drawn_screen()
{
    if (current_bot_drawn_screen != nullptr) {
        current_bot_drawn_screen->registered.reset();
    }
}

namespace {
/*!
 * @brief 描いた画面を制御サーバの state に載せるか
 * @return 制御サーバが動いていて、登録するスコープがあれば true
 */
bool should_register_drawn_screen()
{
    return arg_control_port.has_value() && (current_bot_drawn_screen != nullptr);
}

/*!
 * @brief 描いた画面の中身を作る必要があるか
 * @return JSONL に書き出すか、制御サーバの state に載せるなら true
 */
bool should_make_drawn_screen(PlayerType *player_ptr)
{
    if ((player_ptr == nullptr) || (player_ptr->get_floor() == nullptr)) {
        return false;
    }

    return arg_bot_json_output || should_register_drawn_screen();
}

/*!
 * @brief 描いた画面を JSONL に書き出し、いちばん内側の BotDrawnScreenScope にも登録する
 * @param type スナップショットの type と、中身を載せるキー
 * @param content 描いたときの中身 (地図は載せない)
 * @param build_started 中身を作り始めた時刻 (書き出しの計時に使う)
 */
void show_drawn_screen(PlayerType *player_ptr, std::string_view type, nlohmann::json content, BotJsonClock::time_point build_started)
{
    BotScreen screen{
        [type = std::string(type), content = std::move(content)](nlohmann::json &snapshot, PlayerType *) {
            snapshot["type"] = type;
            // std::string のキーは値で受ける operator[] に渡り、MSVC が評価順を保証できない (C4866) ので、文字列リテラルのキーと同じく const char * で渡す
            snapshot[type.data()] = content;
        },
        false
    };
    if (arg_bot_json_output) {
        auto snapshot = make_snapshot(player_ptr, screen.include_map);
        screen.add_to_snapshot(snapshot, player_ptr);
        write_snapshot(snapshot, elapsed_microseconds(build_started));
    }
    if (should_register_drawn_screen()) {
        show_bot_drawn_screen(std::move(screen));
    }
}
}

/*!
 * @brief 呪文一覧 (魔法書の閲覧・詠唱メニュー) を表示したときのスナップショットを出力する
 * @param realm_id 表示している領域
 * @param rows print_spells() が画面に書いた各行
 */
void output_bot_json_spell_list_snapshot(PlayerType *player_ptr, int realm_id, const std::vector<BotSpellListRow> &rows)
{
    if (!should_make_drawn_screen(player_ptr)) {
        return;
    }

    const auto build_started = BotJsonClock::now();
    auto spells = nlohmann::json::array();
    for (const auto &row : rows) {
        auto spell = nlohmann::json{ { "spell_id", row.spell_id }, { "status", row.status } };
        if (row.status != "illegible") {
            spell["name"] = to_json_utf8(row.name);
            spell["level"] = row.level;
            spell["mana"] = row.mana;
        }
        if (row.fail) {
            spell["fail"] = *row.fail;
            spell["proficiency"] = to_json_utf8(row.proficiency);
            spell["proficiency_mark"] = row.proficiency_mark;
            spell["info"] = to_json_utf8(row.info);
        }
        spells.push_back(std::move(spell));
    }

    show_drawn_screen(player_ptr, "spell_list", { { "realm_id", realm_id }, { "spells", std::move(spells) } }, build_started);
}

/*!
 * @brief 特殊能力の一覧を表示したときのスナップショットを出力する
 * @param kind 一覧の種類 ("racial": 種族・職業・突然変異のパワー、"mind": 超能力・練気術・剣術等)
 * @param rows 一覧の全行 (ページ送りで見られる行を含む)
 * @param page 表示中のページ
 * @param browse_mode 閲覧モードか
 */
void output_bot_json_power_list_snapshot(PlayerType *player_ptr, std::string_view kind, const std::vector<BotPowerListRow> &rows, int page, bool browse_mode)
{
    if (!should_make_drawn_screen(player_ptr)) {
        return;
    }

    const auto build_started = BotJsonClock::now();
    auto powers = nlohmann::json::array();
    for (const auto &row : rows) {
        powers.push_back({
            { "letter", std::string(1, row.letter) },
            { "page", row.page },
            { "name", to_json_utf8(row.name) },
            { "level", row.level },
            { "cost", row.cost },
            { "fail", row.fail },
            { "info", to_json_utf8(row.info) },
        });
    }

    show_drawn_screen(player_ptr, "power_list", { { "kind", kind }, { "page", page }, { "browse_mode", browse_mode }, { "powers", std::move(powers) } }, build_started);
}

/*!
 * @brief モンスターの思い出を表示したときのスナップショットを出力する
 * @param monrace_id 表示するモンスターの種族ID
 * @param lore_mode 表示モード (monster_lore_mode)
 * @details 画面と同じ process_monster_lore() の出力を、描画先だけ差し替えて文字列として取り出す。
 * 思い出の文章は乱数や状態変更を伴わないので、画面の描画の前に一度余分に組み立てても結果は変わらない。
 */
void output_bot_json_lore_snapshot(PlayerType *player_ptr, MonraceId monrace_id, int lore_mode)
{
    if (!should_make_drawn_screen(player_ptr)) {
        return;
    }

    const auto build_started = BotJsonClock::now();
    std::string text;
    const auto output = LoreOutputFactory::create_text(text);
    process_monster_lore(*player_ptr, monrace_id, static_cast<monster_lore_mode>(lore_mode), *output);

    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
    auto lore = nlohmann::json{
        { "race_id", enum2i(monrace_id) },
        { "name", to_json_utf8(monrace.name.string()) },
        { "text", to_json_utf8(text) },
    };
    show_drawn_screen(player_ptr, "lore", std::move(lore), build_started);
}

/*!
 * @brief 店の画面を登録するための BotScreen を作る
 * @param screen 店の画面 (登録するスコープより長く生きること)
 * @return 店の画面の BotScreen
 * @details 地図は載せない。店の中ではプレイヤーは動けずフロアも変わらないので、地図は店に入る前のスナップショットと
 * 同じになる (店のスナップショットはキーを押すたびに出るので、そのたびに同じ地図を出すことになる)。
 * また、店の画面ではフロアの視界と光源の情報を消しているので、地図の視界や照明の情報は実際と合わない。
 */
BotScreen make_bot_store_screen(const StoreScreen &screen)
{
    const auto add_store = [&screen](nlohmann::json &snapshot, PlayerType *player_ptr) {
        snapshot["type"] = "store";
        snapshot["store"] = make_store_json(player_ptr, screen);
    };
    return { add_store, false };
}

void output_bot_json_snapshot(CreatureEntity &creature)
{
    auto *player_ptr = &static_cast<PlayerType &>(creature);
    if (!arg_bot_json_output || player_ptr->get_floor() == nullptr) {
        return;
    }

    const auto build_started = BotJsonClock::now();
    auto snapshot = make_snapshot(player_ptr);
    write_snapshot(snapshot, elapsed_microseconds(build_started));
}

void output_bot_json_store_snapshot(CreatureEntity &creature, const StoreScreen &screen)
{
    auto *player_ptr = &static_cast<PlayerType &>(creature);
    if (!arg_bot_json_output || player_ptr->get_floor() == nullptr) {
        return;
    }

    // Same base snapshot (player gold, inventory, equipment) plus the store's
    // stock, so the bot can decide what to buy while at the store prompt.
    // 地図は載せない。理由は make_bot_store_screen() の説明を参照
    const auto build_started = BotJsonClock::now();
    const auto store_screen = make_bot_store_screen(screen);
    auto snapshot = make_snapshot(player_ptr, store_screen.include_map);
    store_screen.add_to_snapshot(snapshot, player_ptr);
    write_snapshot(snapshot, elapsed_microseconds(build_started));
}

void output_bot_json_character_snapshot(CreatureEntity &creature)
{
    auto *player_ptr = &static_cast<PlayerType &>(creature);
    if (!arg_bot_json_output || player_ptr->get_floor() == nullptr) {
        return;
    }
    const auto build_started = BotJsonClock::now();
    auto snapshot = make_snapshot(player_ptr);
    snapshot["type"] = "character";
    snapshot["character"] = make_character_json(player_ptr);
    write_snapshot(snapshot, elapsed_microseconds(build_started));
}

void output_bot_json_knowledge_snapshot(CreatureEntity &creature, BotKnowledgeCategory category)
{
    auto *player_ptr = &static_cast<PlayerType &>(creature);
    if (!arg_bot_json_output || player_ptr->get_floor() == nullptr) {
        return;
    }
    const auto build_started = BotJsonClock::now();
    auto snapshot = make_snapshot(player_ptr);
    snapshot["type"] = "knowledge";
    snapshot["knowledge"] = make_knowledge_json(player_ptr, category);
    write_snapshot(snapshot, elapsed_microseconds(build_started));
}

void output_bot_json_look_snapshot(CreatureEntity &creature)
{
    auto *player_ptr = &static_cast<PlayerType &>(creature);
    if (!arg_bot_json_output || player_ptr->get_floor() == nullptr) {
        return;
    }
    const auto build_started = BotJsonClock::now();
    auto snapshot = make_snapshot(player_ptr);
    snapshot["type"] = "look";
    snapshot["look"] = make_look_json(player_ptr);
    write_snapshot(snapshot, elapsed_microseconds(build_started));
}
