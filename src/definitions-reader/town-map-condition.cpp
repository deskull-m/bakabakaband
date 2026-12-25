/*!
 * @brief 町のマップの条件式の判定
 */

#include "definitions-reader/town-map-condition.h"
#include "dungeon/quest.h"
#include "game-option/birth-options.h"
#include "io/condition-expression.h"
#include "io/pref-file-expressor.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/dungeon/quest-definition.h"
#include "system/floor/floor-info.h"
#include "util/enum-converter.h"
#include "world/world-collapsion.h"
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>

static concptr variant = "ZANGBAND";

/*!
 * @brief 町のマップの条件式の変数の値を返す
 * @param creature クリーチャーへの参照
 * @param name 先頭の「$」を除いた変数名
 * @return 変数の値。知らない変数なら tl::nullopt
 */
static tl::optional<std::string> resolve_town_map_variable(CreatureEntity &creature, std::string_view name)
{
    if (name == "TOWN") {
        return std::to_string(creature.get_town_num());
    }
    if (name == "LEVEL") {
        return std::to_string(creature.get_level());
    }
    if (name == "QUEST_NUMBER") {
        return std::to_string(enum2i(creature.get_floor()->quest_number));
    }
    if (name == "LEAVING_QUEST") {
        // チュートリアルの後は、通常のゲーム開始と同じ位置から始める
        if (leaving_quest == QuestId::TUTORIAL) {
            return std::to_string(enum2i(QuestId::NONE));
        }

        return std::to_string(enum2i(leaving_quest));
    }
    // 接頭辞の後ろの番号のクエストを返す。不正な番号・未定義のクエストは nullptr
    const auto get_quest_after = [name](std::string_view prefix) -> const QuestType * {
        const auto number = parse_condition_expression_integer(name.substr(prefix.length()));
        if (!number || !std::in_range<std::underlying_type_t<QuestId>>(*number)) {
            return nullptr;
        }
        const auto id = i2enum<QuestId>(*number);
        const auto &quests = QuestList::get_instance();
        return quests.contains(id) ? &quests.get_quest(id) : nullptr;
    };
    constexpr std::string_view quest_type_prefix = "QUEST_TYPE";
    if (name.starts_with(quest_type_prefix)) {
        const auto *quest = get_quest_after(quest_type_prefix);
        if (quest == nullptr) {
            return tl::nullopt;
        }
        return std::to_string(enum2i(quest->type));
    }
    constexpr std::string_view quest_prefix = "QUEST";
    if (name.starts_with(quest_prefix)) {
        const auto *quest = get_quest_after(quest_prefix);
        if (quest == nullptr) {
            return tl::nullopt;
        }
        return std::to_string(enum2i(quest->status));
    }
    constexpr std::string_view random_prefix = "RANDOM";
    if (name.starts_with(random_prefix)) {
        const auto divisor = parse_condition_expression_integer(name.substr(random_prefix.length()));
        if (!divisor || (*divisor <= 0)) {
            return tl::nullopt;
        }
        const auto &system = AngbandSystem::get_instance();
        // 符号付きへ変換すると seed の最上位ビットが立つ場合に剰余が負になるため、符号なしのまま剰余を取る
        return std::to_string(system.get_seed_town() % static_cast<uint32_t>(*divisor));
    }
    if (name == "VARIANT") {
        return variant;
    }
    if (name == "WILDERNESS") {
        if (vanilla_town) {
            return "NONE";
        }
        if (lite_town) {
            return "LITE";
        }
        return "NORMAL";
    }
    if (name == "WORLD_COLLAPSE") {
        return std::to_string(wc_ptr->collapse_degree);
    }
    if (name == "IRONMAN_DOWNWARD") {
        return ironman_downward ? "1" : "0";
    }

    return resolve_common_expression_variable(creature, name);
}

/*!
 * @brief 町のマップの条件式 (?: 行) が成立しているかを判定する
 * @param creature クリーチャーへの参照
 * @param condition 「?:」を除いた条件式
 * @return 条件式が成立していれば true
 */
bool is_town_map_condition_met(CreatureEntity &creature, std::string_view condition)
{
    const auto resolve = [&creature](std::string_view name) { return resolve_town_map_variable(creature, name); };
    return evaluate_condition_expression(condition, resolve) != "0";
}
