#include "definitions-reader/race-reader.h"
#include "alliance/alliance.h"
#include "artifact/fixed-art-types.h"
#include "definitions-reader/definitions-reader-util.h"
#include "definitions-reader/json-reader-util.h"
#include "definitions-reader/monrace-tokens-table.h"
#include "definitions-reader/monster-flag-reader.h"
#include "definitions-reader/parse-error-types.h"
#include "definitions-reader/symbol-reader-util.h"
#include "floor/floor-base-definitions.h"
#include "locale/character-encoding.h"
#include "object/tval-types.h"
#include "player-ability/player-ability-types.h"
#include "system/artifact-type-definition.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-key.h"
#include "system/baseitem/baseitem-list.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-message.h"
#include "util/enum-converter.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>
#include <set>
#include <string>

namespace {
constexpr std::array<std::pair<std::string_view, int>, A_MAX> STAT_KEYS = { {
    { "STR", A_STR },
    { "INT", A_INT },
    { "WIS", A_WIS },
    { "DEX", A_DEX },
    { "CON", A_CON },
    { "CHR", A_CHR },
} };
}

/*!
 * @brief テキストトークンを走査してフラグを一つ得る(モンスター用1) /
 * Grab one (basic) flag in a MonraceDefinition from a textual string
 * @param monrace 保管先のモンスター種族構造体
 * @param what 参照元の文字列ポインタ
 * @return 見つけたらtrue
 */
bool RaceReader::grab_one_basic_flag(MonraceDefinition &monrace, std::string_view what)
{
    const MonsterBasicFlagGroups groups(
        monrace.meat_feed_flags,
        monrace.resistance_flags,
        monrace.aura_flags,
        monrace.behavior_flags,
        monrace.visual_flags,
        monrace.kind_flags,
        monrace.drop_flags,
        monrace.wilderness_flags,
        monrace.feature_flags,
        monrace.population_flags,
        monrace.speak_flags,
        monrace.brightness_flags,
        monrace.special_flags,
        monrace.misc_flags,
        &monrace.era_flags);
    return grab_one_monster_basic_flag(groups, what);
}

/*!
 * @brief テキストトークンを走査してフラグを一つ得る(モンスター用2) /
 * Grab one (spell) flag in a MonraceDefinition from a textual string
 * @param monrace 保管先のモンスター種族構造体
 * @param what 参照元の文字列ポインタ
 * @return 見つけたらtrue
 */
bool RaceReader::grab_one_spell_flag(MonraceDefinition &monrace, std::string_view what)
{
    return grab_one_monster_spell_flag(monrace.ability_flags, what);
}

/*!
 * @brief JSON Objectからモンスター名をセットする
 * @param name_data 名前情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_name(const nlohmann::json &name_data, MonraceDefinition &monrace)
{
    if (name_data.is_null()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }
    if (!name_data["ja"].is_string() || !name_data["en"].is_string()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    const auto ja_name = name_data["ja"].get<std::string>();
    const auto en_name = name_data["en"].get<std::string>();

#ifdef JP
    auto ja_name_sys = utf8_to_sys(ja_name);
    if (!ja_name_sys) {
        return ParseErrorType::INVALID_VALUE;
    }
    monrace.name = { *ja_name_sys, en_name };
#else
    monrace.name = { "", en_name };
#endif
    /*
        } else if (tokens[0] == "T") {
            if (tokens.size() < 2 || tokens[1].size() == 0) {
                return ParseErrorType::TOO_FEW_ARGUMENTS;
            }
            r_ptr->tag = tokens[1];
        } else if (tokens[0] == "D") {
            // D:text_ja
            // D:$text_en
            if (tokens.size() < 2 || buf.length() < 3) {
    */
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターシンボルをセットする
 * @param symbol_data シンボル情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_symbol(const nlohmann::json &symbol_data, MonraceDefinition &monrace)
{
    const auto symbol = info_read_symbol(symbol_data, SymbolReadPolicy::MONSTER_COLOR_FIRST);
    if (!symbol) {
        return symbol.error();
    }

    monrace.symbol_definition = *symbol;
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスター速度をセットする
 * @param speed_data 速度情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_speed(const nlohmann::json &speed_data, MonraceDefinition &monrace)
{
    int speed{};
    if (const auto err = info_set_integer(speed_data, speed, true, Range(-50, 99)); !err) {
        return err.error();
    }
    monrace.speed = speed + STANDARD_SPEED;
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの能力値補正をセットする
 * @param stat_data 能力値補正情報の格納された JSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details
 * "stat_modifiers": { "STR": 5, "INT": -2, "WIS": 0, "DEX": 3, "CON": 4, "CHR": -1 }
 * 各値は表示単位 (1 = 内部 10 単位 = +1.0) で記述する。
 * 指定されていないキーは tl::nullopt のままとなり、生成時に補正されない。
 */
ParseErrorType RaceReader::set_mon_stat_modifiers(const nlohmann::json &stat_data, MonraceDefinition &monrace)
{
    if (stat_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!stat_data.is_object()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    for (const auto &[key, idx] : STAT_KEYS) {
        const auto key_str = std::string(key);
        if (!stat_data.contains(key_str)) {
            continue;
        }
        int modifier = 0;
        if (const auto err = info_set_integer(stat_data[key_str], modifier, true, Range(-40, 40)); !err) {
            return err.error();
        }
        // 表示単位 (1.0) → 内部 10 単位
        monrace.stat_modifiers[idx] = modifier * 10;
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの能力値固定指定をセットする
 * @param stat_data 能力値情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details
 * "fixed_stats": { "STR": 12.0, "CON": 14.5 }
 *
 * 各値は表示単位 (3.0〜200.0、0.1 刻み) の能力値そのもの。
 */
ParseErrorType RaceReader::set_mon_fixed_stats(const nlohmann::json &stat_data, MonraceDefinition &monrace)
{
    if (stat_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!stat_data.is_object()) {
        return ParseErrorType::INVALID_TYPE;
    }

    for (const auto &[key, value] : stat_data.items()) {
        const auto it = std::find_if(STAT_KEYS.begin(), STAT_KEYS.end(), [&key](const auto &stat_key) { return stat_key.first == key; });
        if (it == STAT_KEYS.end()) {
            return ParseErrorType::INVALID_FLAG;
        }
        if (!value.is_number()) {
            return ParseErrorType::INVALID_TYPE;
        }

        // 表示単位 (1.0) → 内部 10 単位。丸める前に範囲を確かめる
        const auto internal_value = value.get<double>() * 10;
        if ((internal_value < STAT_MIN_VALUE) || (internal_value > STAT_MAX_VALUE)) {
            return ParseErrorType::INVALID_VALUE;
        }
        monrace.fixed_stats[it->second] = static_cast<int>(std::lround(internal_value));
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの進化をセットする
 * @param evolve_data 進化情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_evolve(nlohmann::json &evolve_data, MonraceDefinition &monrace)
{
    if (evolve_data.is_null()) {
        return ParseErrorType::NONE;
    }

    if (const auto err = info_set_integer(evolve_data["need_exp"], monrace.next_exp, true, Range(0, 9999999)); !err) {
        return err.error();
    }
    if (const auto err = info_set_integer(evolve_data["to"], monrace.next_r_idx, true, Range(0, 9999)); !err) {
        return err.error();
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの変身をセットする
 * @param transform_data 変身情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_transform(nlohmann::json &transform_data, MonraceDefinition &monrace)
{
    if (transform_data.is_null()) {
        return ParseErrorType::NONE;
    }

    if (const auto err = info_set_integer(transform_data["hp_threshold"], monrace.transform_hp_threshold, true, Range(0, 100)); !err) {
        return err.error();
    }
    if (const auto err = info_set_integer(transform_data["to"], monrace.transform_r_idx, true, Range(0, 9999)); !err) {
        return err.error();
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの性別をセットする
 * @param sex_data 性別情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_sex(const nlohmann::json &sex_data, MonraceDefinition &monrace)
{
    if (sex_data.is_null()) {
        return ParseErrorType::NONE;
    }
    const auto sex = info_read_token(sex_data, monrace_sex);
    if (!sex) {
        return sex.error();
    }
    monrace.sex = static_cast<MonsterSex>(*sex);
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの性格をセットする
 * @param personality_data 性格情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details 未指定 (null) の場合は PERSONALITY_NONE のまま (生成時ランダム)。
 *          指定された場合はその性格が常に適用される。
 */
ParseErrorType RaceReader::set_mon_personality(const nlohmann::json &personality_data, MonraceDefinition &monrace)
{
    if (personality_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!personality_data.is_string()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    uint32_t personality;
    if (!info_grab_one_const(personality, monrace_personality, personality_data.get<std::string>())) {
        return ParseErrorType::INVALID_FLAG;
    }
    monrace.personality = static_cast<player_personality_type>(personality);
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターのプレイヤー種族固定指定をセットする (提案C1)
 * @param race_data 種族情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details 未指定 (null) なら PlayerRaceType::NONE のまま (prace 未付与)。
 *          指定時は生成モンスターの prace に付与する (現状 効果は未反映)。
 */
ParseErrorType RaceReader::set_mon_player_race(const nlohmann::json &race_data, MonraceDefinition &monrace)
{
    if (race_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!race_data.is_string()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    uint32_t player_race;
    if (!info_grab_one_const(player_race, monrace_player_race, race_data.get<std::string>())) {
        return ParseErrorType::INVALID_FLAG;
    }
    monrace.player_race = static_cast<PlayerRaceType>(player_race);
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターのプレイヤー職業固定指定をセットする (提案C1)
 * @param class_data 職業情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details 未指定 (null) なら PlayerClassType::NONE のまま (pclass 未付与)。
 *          指定時は生成モンスターの pclass に付与する (現状 効果は未反映)。
 */
ParseErrorType RaceReader::set_mon_player_class(const nlohmann::json &class_data, MonraceDefinition &monrace)
{
    if (class_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!class_data.is_string()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    uint32_t player_class;
    if (!info_grab_one_const(player_class, monrace_player_class, class_data.get<std::string>())) {
        return ParseErrorType::INVALID_FLAG;
    }
    monrace.player_class = static_cast<PlayerClassType>(player_class);
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの武装度を読み込む
 * @param armament_data 武装度情報の格納されたJSON Object (整数)
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details 武装度は「生成時にどれだけ上質な装備を与えるか」を表す種族固有の値。
 *          未指定 (null) なら tl::nullopt のままとし、`get_armament_level()` が
 *          `level * ARMAMENT_LEVEL_PER_LEVEL` を既定値として返す。
 */
ParseErrorType RaceReader::set_mon_armament_level(const nlohmann::json &armament_data, MonraceDefinition &monrace)
{
    if (armament_data.is_null()) {
        return ParseErrorType::NONE;
    }

    auto armament_level = 0;
    if (const auto err = info_set_integer(armament_data, armament_level, true, Range(0, MonraceDefinition::ARMAMENT_LEVEL_MAX)); !err) {
        return err.error();
    }

    monrace.armament_level = armament_level;
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの詠唱魔法領域トークンを解析する共通ヘルパ (提案C6)
 * @param realm_data 魔法領域情報の格納されたJSON Object (文字列)
 * @param target 保管先の RealmType (realm_abilities / realm_abilities2)
 * @return エラーコード
 * @details 未指定 (null) なら RealmType::NONE のまま。指定時は詠唱 (mspell) 実行時に
 *          その realm 由来の MonsterAbilityType 群が能力に追加される (効果反映)。
 *          トークンは monrace_realm を参照。set_mon_realm_abilities / *2 の両者が使う。
 */
static ParseErrorType parse_realm_ability_token(const nlohmann::json &realm_data, RealmType &target)
{
    if (realm_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!realm_data.is_string()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    uint32_t realm;
    if (!info_grab_one_const(realm, monrace_realm, realm_data.get<std::string>())) {
        return ParseErrorType::INVALID_FLAG;
    }
    target = static_cast<RealmType>(realm);
    return ParseErrorType::NONE;
}

ParseErrorType RaceReader::set_mon_realm_abilities(const nlohmann::json &realm_data, MonraceDefinition &monrace)
{
    return parse_realm_ability_token(realm_data, monrace.realm_abilities);
}

ParseErrorType RaceReader::set_mon_realm_abilities2(const nlohmann::json &realm_data, MonraceDefinition &monrace)
{
    return parse_realm_ability_token(realm_data, monrace.realm_abilities2);
}

/*!
 * @brief JSON Objectからモンスターとしてのゲーム開始時の魔法領域を設定する
 * @details player_realm1 / player_realm2 (いずれも任意)。トークンは monrace_realm を参照。
 *          敵として生成したときの詠唱能力 (realm_abilities) とは独立で、こちらは
 *          player_birth_as_monster() で職業の領域として使う。
 */
ParseErrorType RaceReader::set_mon_player_realms(const nlohmann::json &realm1_data, const nlohmann::json &realm2_data, MonraceDefinition &monrace)
{
    if (const auto err = parse_realm_ability_token(realm1_data, monrace.player_realm1); err != ParseErrorType::NONE) {
        return err;
    }
    return parse_realm_ability_token(realm2_data, monrace.player_realm2);
}

/*!
 * @brief JSON Objectからモンスターの魔導書学習の魔法領域を設定する (提案C6-R)
 * @details 未指定 (null) なら RealmType::NONE のまま。指定時は spellbook_indices の書から
 *          その realm の呪文を生成時に学習する。トークンは monrace_realm を参照。
 */
ParseErrorType RaceReader::set_mon_spellbook_realm(const nlohmann::json &realm_data, MonraceDefinition &monrace)
{
    return parse_realm_ability_token(realm_data, monrace.spellbook_realm);
}

/*!
 * @brief JSON Arrayからモンスターの学習済み魔導書 (書番号 0..3) をビットマスクへ設定する (提案C6-R)
 * @details 未指定 (null) なら 0 のまま。各要素は 0..3 の書番号。範囲外はエラー。
 */
ParseErrorType RaceReader::set_mon_spellbook_indices(const nlohmann::json &indices_data, MonraceDefinition &monrace)
{
    if (indices_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!indices_data.is_array()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    uint8_t mask = 0;
    for (const auto &element : indices_data) {
        if (!element.is_number_integer()) {
            return ParseErrorType::INVALID_FLAG;
        }
        const auto book = element.get<int>();
        if ((book < 0) || (book > 3)) {
            return ParseErrorType::INVALID_FLAG;
        }
        mask |= static_cast<uint8_t>(1U << book);
    }
    monrace.spellbook_mask = mask;
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターに付与する突然変異をセットする (提案C5)
 * @param mutations_data 突然変異情報の格納されたJSON Array (文字列の配列)
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details "mutations": [ "BERSERK", "REGEN" ] のように突然変異トークンの配列で指定。
 *          未指定 (null) なら空 (突然変異なし)。トークンは monrace_mutation を参照。
 */
ParseErrorType RaceReader::set_mon_mutations(const nlohmann::json &mutations_data, MonraceDefinition &monrace)
{
    if (mutations_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!mutations_data.is_array()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    for (const auto &element : mutations_data) {
        if (!element.is_string()) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
        uint32_t mutation;
        if (!info_grab_one_const(mutation, monrace_mutation, element.get<std::string>())) {
            return ParseErrorType::INVALID_FLAG;
        }
        monrace.mutations.set(static_cast<PlayerMutationType>(mutation));
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの材質 (副種族) をセットする
 * @param materials_data 材質情報の格納されたJSON Array (文字列の配列)
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details "materials": [ "IRON", "GOLD" ] のように材質トークンの配列で指定する。
 *          未指定 (null) の場合は材質なし。複数指定でき、能力値修正と AC 修正が累積する。
 */
ParseErrorType RaceReader::set_mon_materials(const nlohmann::json &materials_data, MonraceDefinition &monrace)
{
    if (materials_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!materials_data.is_array()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    for (const auto &element : materials_data) {
        if (!element.is_string()) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
        uint32_t material;
        if (!info_grab_one_const(material, monrace_materials, element.get<std::string>())) {
            return ParseErrorType::INVALID_FLAG;
        }
        const auto material_type = static_cast<CreatureMaterialType>(material);
        if (std::find(monrace.materials.begin(), monrace.materials.end(), material_type) == monrace.materials.end()) {
            monrace.materials.push_back(material_type);
        }
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Object からモンスターの体構造をセットする
 * @param body_data 体構造情報の格納された JSON Object (string)
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details
 * "body_structure": "HUMANOID" 等の文字列で指定する。
 * 未指定の場合はデフォルトの HUMANOID が維持される。
 * 詳細は docs/monster-body-structure-equipment-slots.md 参照。
 */
ParseErrorType RaceReader::set_mon_body_structure(const nlohmann::json &body_data, MonraceDefinition &monrace)
{
    if (body_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!body_data.is_string()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    const auto key = body_data.get<std::string>();
    const auto it = monrace_body_structure.find(key);
    if (it == monrace_body_structure.end()) {
        return ParseErrorType::INVALID_FLAG;
    }
    monrace.body_structure = it->second;
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Object からモンスターの文明水準をセットする
 * @param civilization_data 文明水準情報の格納された JSON Object (string)
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details
 * "civilization": "IRON" 等の文字列で指定する。
 * 未指定の場合は既定の NONE (文明に属さない存在) が維持される。
 * ベースアイテム側の "civilization" と同じ 8 段階の尺度。
 */
ParseErrorType RaceReader::set_mon_civilization(const nlohmann::json &civilization_data, MonraceDefinition &monrace)
{
    if (civilization_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!civilization_data.is_string()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    const auto key = civilization_data.get<std::string>();
    const auto it = monrace_civilization.find(key);
    if (it == monrace_civilization.end()) {
        return ParseErrorType::INVALID_FLAG;
    }
    monrace.civilization = it->second;
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Object からモンスターの拡張装備スロット個別指定を読み込む (Phase 2.7)
 * @param slots_data 拡張スロット名の配列 (例: ["TAIL_RING", "SECOND_NECK"])
 * @param monrace 保管先
 * @return エラーコード
 * @details
 * 指定があれば body_structure のデフォルト拡張スロットを上書き。
 * 空配列または未指定の場合は body_structure 既定値を使用。
 */
ParseErrorType RaceReader::set_mon_extended_slots(const nlohmann::json &slots_data, MonraceDefinition &monrace)
{
    if (slots_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!slots_data.is_array()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    monrace.extended_slots_override.clear();
    for (const auto &item : slots_data) {
        if (!item.is_string()) {
            return ParseErrorType::INVALID_FLAG;
        }
        const auto key = item.get<std::string>();
        const auto it = monrace_extended_slot.find(key);
        if (it == monrace_extended_slot.end()) {
            return ParseErrorType::INVALID_FLAG;
        }
        monrace.extended_slots_override.push_back(it->second);
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの固定アーティファクトドロップ情報をセットする
 * @param artifact_data 固定アーティファクトドロップ情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_artifacts(nlohmann::json &artifact_data, MonraceDefinition &monrace)
{
    if (artifact_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!artifact_data.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    for (const auto &artifact : artifact_data) {
        if (!artifact.is_object()) {
            return artifact.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        FixedArtifactId fa_id{};
        if (const auto err = info_set_integer(artifact["drop_artifact_id"], fa_id, true, Range(0, 1024)); !err) {
            return err.error();
        }
        int prob{};
        if (const auto err = info_set_integer(artifact["drop_probability"], prob, true, Range(1, 100)); !err) {
            return err.error();
        }

        // 「この属性で止めを刺したときだけ落ちる」任意指定。
        tl::optional<AttributeType> required_attribute;
        if (artifact.contains("required_attribute")) {
            const auto &attribute_str = artifact["required_attribute"];
            if (!attribute_str.is_string()) {
                return ParseErrorType::INVALID_FLAG;
            }

            const auto attribute = monrace_attribute.find(attribute_str.get<std::string>());
            if (attribute == monrace_attribute.end()) {
                return ParseErrorType::INVALID_FLAG;
            }

            required_attribute = attribute->second;
        }

        monrace.drop_artifacts.emplace_back(fa_id, prob, required_attribute);
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの死亡時爆発情報をセットする
 * @param explosion_data 死亡時爆発情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 * @details 未指定なら爆発しない。固定ダメージは `"Nd1"` と書く
 *          (`rand_range(1, 1)` は乱数を消費しないので乱数列は変わらない)。
 */
ParseErrorType RaceReader::set_mon_death_explosion(const nlohmann::json &explosion_data, MonraceDefinition &monrace)
{
    if (explosion_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!explosion_data.is_object()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    const auto &attribute_str = explosion_data["attribute"];
    if (attribute_str.is_null() || !attribute_str.is_string()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    const auto attribute = monrace_attribute.find(attribute_str.get<std::string>());
    if (attribute == monrace_attribute.end()) {
        return ParseErrorType::INVALID_FLAG;
    }

    int radius{};
    if (const auto err = info_set_integer(explosion_data["radius"], radius, true, Range(0, 20)); !err) {
        return err.error();
    }

    Dice damage_dice;
    if (const auto err = info_set_dice(explosion_data["damage_dice"], damage_dice, true); !err) {
        return err.error();
    }

    monrace.death_explosion = MonraceDeathExplosion{ attribute->second, radius, damage_dice };
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの死亡時ランダムアーティファクト情報をセットする
 * @param artifact_data 情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_death_random_artifact(const nlohmann::json &artifact_data, MonraceDefinition &monrace)
{
    if (artifact_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!artifact_data.is_object()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    short tval{};
    if (const auto err = info_set_integer(artifact_data["tval"], tval, true, Range(0, 128)); !err) {
        return err.error();
    }

    auto sval_min = 0;
    if (artifact_data.contains("sval_min")) {
        if (const auto err = info_set_integer(artifact_data["sval_min"], sval_min, true, Range(0, 255)); !err) {
            return err.error();
        }
    }

    monrace.death_random_artifact = MonraceDeathRandomArtifact{ tval, sval_min };
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの護衛情報をセットする
 * @param escort_data 護衛情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_escorts(nlohmann::json &escort_data, MonraceDefinition &monrace)
{
    if (escort_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!escort_data.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    for (const auto &escort : escort_data) {
        if (!escort.is_object()) {
            return escort.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        MonraceId monrace_id{};
        if (const auto err = info_set_integer(escort["escorts_id"], monrace_id, true, Range(0, 8192)); !err) {
            return err.error();
        }

        Dice dice;
        if (const auto err = info_set_dice(escort["escort_num"], dice, true); !err) {
            return err.error();
        }

        monrace.emplace_reinforce(monrace_id, dice);
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの打撃攻撃をセットする
 * @param blow_data 打撃攻撃情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_blows(nlohmann::json &blow_data, MonraceDefinition &monrace)
{
    if (blow_data.is_null()) {
        monrace.behavior_flags.set(MonsterBehaviorType::NEVER_BLOW);
        return ParseErrorType::NONE;
    }
    if (!blow_data.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    for (const auto &blow : blow_data) {
        if (!blow.is_object()) {
            return blow.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        const auto &blow_method = get_json_value(blow, "method");
        const auto &blow_effect = get_json_value(blow, "effect");
        if (blow_method.is_null() || blow_effect.is_null()) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
        if (!blow_method.is_string() || !blow_effect.is_string()) {
            return ParseErrorType::INVALID_TYPE;
        }

        const auto rbm = info_read_token(blow_method, monrace_blow_method);
        if (!rbm) {
            return rbm.error();
        }
        const auto rbe = info_read_token(blow_effect, monrace_blow_effect);
        if (!rbe) {
            return rbe.error();
        }

        MonsterBlow mon_blow;
        mon_blow.method = *rbm;
        mon_blow.effect = *rbe;

        if (const auto err = info_set_dice(get_json_value(blow, "damage_dice"), mon_blow.damage_dice, false); !err) {
            return err.error();
        }

        monrace.blows.push_back(mon_blow);
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターフラグをセットする
 * @param flag_data モンスターフラグ情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_flags(const nlohmann::json &flag_data, MonraceDefinition &monrace)
{
    if (flag_data.is_null()) {
        return ParseErrorType::NONE;
    }
    // フラグ配列の型の誤りは、リーダー間で揃えて INVALID_TYPE を返す
    if (!flag_data.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    /*
                if (f.size() == 0) {
                    continue;
                }

                const auto &s_tokens = str_split(f, '_', false);

                if (s_tokens.size() == 2 && s_tokens[0] == "PERHP") {
                    info_set_value(r_ptr->cur_hp_per, s_tokens[1]);
                    continue;
                }

                if (s_tokens.size() == 2 && s_tokens[0] == "ALLIANCE") {
                    for (auto a : alliance_list) {
                        if (a.second->tag == s_tokens[1]) {
                            r_ptr->get_monster_profile().alliance_idx = static_cast<AllianceType>(a.second->id);
                        }
                    }
                    continue;
                }

                if (s_tokens.size() == 2 && s_tokens[0] == "FATHER") {
                    info_set_value(r_ptr->father, s_tokens[1]);
                    continue;
                }

                if (s_tokens.size() == 2 && s_tokens[0] == "MOTHER") {
                    info_set_value(r_ptr->mother, s_tokens[1]);
                    continue;
                }

                if (s_tokens.size() == 2 && s_tokens[0] == "COLLAPSE-OVER") {
                    const auto &p_tokens = str_split(s_tokens[1], '.', false);
                    if (p_tokens.size() != 2) {
                        return ParseErrorType::INVALID_FLAG;
                    }
                    if (p_tokens[1].size() > 6) {
                        return ParseErrorType::INVALID_FLAG;
                    }
                    int mul = 6 - static_cast<int>(p_tokens[1].size());
                    int deci, fraq;
                    info_set_value(deci, p_tokens[0]);
                    info_set_value(fraq, p_tokens[1]);
                    for (int i = 0; i < mul; i++) {
                        fraq *= 10;
                    }
                    r_ptr->collapse_over = deci * 1000000 + fraq;
                    continue;
                }

                if (s_tokens.size() == 2 && s_tokens[0] == "COLLAPSE") {
                    const auto &p_tokens = str_split(s_tokens[1], '.', false);
                    if (p_tokens.size() != 2) {
                        return ParseErrorType::INVALID_FLAG;
                    }
                    if (p_tokens[1].size() > 6) {
                        return ParseErrorType::INVALID_FLAG;
                    }
                    int mul = 6 - static_cast<int>(p_tokens[1].size());
                    int deci, fraq;
                    bool is_plus = p_tokens[0][0] != '-';
                    info_set_value(deci, p_tokens[0]);
                    info_set_value(fraq, p_tokens[1]);
                    for (int i = 0; i < mul; i++) {
                        fraq *= 10;
                    }
                    r_ptr->plus_collapse = is_plus ? deci * 1000000 + fraq : deci * 1000000 - fraq;
                    continue;
                }

                if (s_tokens.size() == 2 && s_tokens[0] == "SUICIDE") {
                    // ターン後自滅
                    int num, side;
                    const auto &dices = str_split(s_tokens[1], 'd', true, 10);
                    if (dices.size() != 2) {
                        return ParseErrorType::INVALID_FLAG;
                    }
                    info_set_value(num, dices[0]);
                    info_set_value(side, dices[1]);
                    r_ptr->suicide_dice_num = num;
                    r_ptr->suicide_dice_side = side;
                    continue;
                }

                if (s_tokens.size() == 6 && s_tokens[0] == "SPAWN") {
                    // 落とし子自動生成率
                    if (s_tokens[1] == "CREATURE" && s_tokens[3] == "IN") {
                        int num;
                        int deno;
                        MonraceId mon_idx;
                        info_set_value(num, s_tokens[2]);
                        info_set_value(deno, s_tokens[4]);
                        info_set_value(mon_idx, s_tokens[5]);
                        r_ptr->spawn_monsters.push_back({ num, deno, mon_idx });
                        continue;
                    }

                    // 地形変化率
                    if (s_tokens[1] == "FEATURE" && s_tokens[3] == "IN") {
                        int num;
                        int deno;
                        FEAT_IDX feat_idx;
                        info_set_value(num, s_tokens[2]);
                        info_set_value(deno, s_tokens[4]);
                        info_set_value(feat_idx, s_tokens[5]);
                        r_ptr->change_feats.push_back({ num, deno, feat_idx });
                        continue;
                    }

                    // アイテム自然ドロップ率
                    if (s_tokens[1] == "ITEM" && s_tokens[3] == "IN") {
                        int num;
                        int deno;
                        short kind_idx;
                        info_set_value(num, s_tokens[2]);
                        info_set_value(deno, s_tokens[4]);
                        info_set_value(kind_idx, s_tokens[5]);
                        r_ptr->spawn_items.push_back({ num, deno, kind_idx });
                        continue;
                    }
                }

                if (s_tokens.size() == 8 && s_tokens[0] == "DROP" && s_tokens[1] == "KIND" && s_tokens[3] == "IN") {
                    int num;
                    int deno;
                    int dn;
                    int ds;
                    int grade;
                    short kind_idx;
                    info_set_value(num, s_tokens[2]);
                    info_set_value(deno, s_tokens[4]);
                    info_set_value(kind_idx, s_tokens[5]);
                    info_set_value(grade, s_tokens[6]);
                    const auto &dices = str_split(s_tokens[7], 'd', true, 10);
                    if (dices.size() != 2) {
                        return ParseErrorType::INVALID_FLAG;
                    }
                    info_set_value(dn, dices[0]);
                    info_set_value(ds, dices[1]);
                    r_ptr->drop_kinds.push_back({ num, deno, kind_idx, grade, Dice(dn, ds) });
                    continue;
                }

                if (s_tokens.size() == 8 && s_tokens[0] == "DROP" && s_tokens[1] == "TVAL" && s_tokens[3] == "IN") {
                    int num;
                    int deno;
                    int dn;
                    int ds;
                    int grade;
                    short kind_idx;
                    info_set_value(num, s_tokens[2]);
                    info_set_value(deno, s_tokens[4]);
                    info_set_value(kind_idx, s_tokens[5]);
                    info_set_value(grade, s_tokens[6]);
                    const auto &dices = str_split(s_tokens[7], 'd', true, 10);
                    if (dices.size() != 2) {
                        return ParseErrorType::INVALID_FLAG;
                    }
                    info_set_value(dn, dices[0]);
                    info_set_value(ds, dices[1]);
                    r_ptr->drop_tvals.push_back({ num, deno, kind_idx, grade, Dice(dn, ds) });
                    continue;
                }
                if (s_tokens.size() == 7 && s_tokens[0] == "DEAD" && s_tokens[1] == "SPAWN" && s_tokens[3] == "IN") {
                    int num;
                    int deno;
                    int dn;
                    int ds;
                    MonraceId r_idx;
                    info_set_value(num, s_tokens[2]);
                    info_set_value(deno, s_tokens[4]);
                    info_set_value(r_idx, s_tokens[5]);
                    const auto &dices = str_split(s_tokens[6], 'd', true, 10);
                    if (dices.size() != 2) {
                        return ParseErrorType::INVALID_FLAG;
                    }
                    info_set_value(dn, dices[0]);
                    info_set_value(ds, dices[1]);
                    r_ptr->dead_spawns.push_back({ num, deno, r_idx, ds, dn });
                    continue;
                }

                if (grab_one_basic_flag(r_ptr, f)) {
                    continue;
                }

                uint32_t sex;
                if (!info_grab_one_const(sex, monrace_sex, f)) {
                    return ParseErrorType::INVALID_FLAG;
                }

                r_ptr->sex = static_cast<MonsterSex>(sex);
            }

        } else if (tokens[0] == "S") {
            // S:flags
            if (tokens.size() < 2 || tokens[1].size() == 0) {
                return ParseErrorType::TOO_FEW_ARGUMENTS;
            }

            const auto &flags = str_split(tokens[1], '|', true, 10);
            for (const auto &f : flags) {
                if (f.size() == 0) {
                    continue;
                }

                const auto &s_tokens = str_split(f, '_', false, 3);

                // 特殊行動確率
                if (s_tokens.size() == 3 && s_tokens[1] == "IN") {
                    if (s_tokens[0] != "1") {
                        return ParseErrorType::GENERIC;
                    }
                    RARITY i;
                    info_set_value(i, s_tokens[2]);
                    r_ptr->freq_spell = 100 / i;
                    continue;
                }

                if (!grab_one_spell_flag(r_ptr, f)) {
                    return ParseErrorType::INVALID_FLAG;
                }
            }

        } else if (tokens[0] == "A") {
            // A:artifact_idx:chance
            if (tokens.size() < 3) {
                return ParseErrorType::TOO_FEW_ARGUMENTS;
            }

            FixedArtifactId a_idx;
            PERCENTAGE chance;
            info_set_value(a_idx, tokens[1]);
            info_set_value(chance, tokens[2]);
            r_ptr->drop_artifacts.emplace_back(a_idx, chance);
        } else if (tokens[0] == "X") {
            if (tokens.size() < 2) {
                return ParseErrorType::TOO_FEW_ARGUMENTS;
            }
            uint32_t sex;
            if (!info_grab_one_const(sex, monrace_sex, tokens[1])) {
                return ParseErrorType::INVALID_FLAG;
            }
            r_ptr->sex = static_cast<MonsterSex>(sex);
        } else if (tokens[0] == "V") {
            // V:arena_odds
            if (tokens.size() < 2) {
                return ParseErrorType::TOO_FEW_ARGUMENTS;
    */
    for (const auto &flag : flag_data) {
        if (!flag.is_string()) {
            return ParseErrorType::INVALID_TYPE;
        }
        if (!grab_one_basic_flag(monrace, flag.get<std::string>())) {
            return ParseErrorType::INVALID_FLAG;
        }
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの発動能力をセットする
 * @param skill_data 発動能力情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_skills(const nlohmann::json &skill_data, MonraceDefinition &monrace)
{
    if (skill_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!skill_data.is_object()) {
        return ParseErrorType::INVALID_TYPE;
    }

    const auto &prob = skill_data["probability"];
    if (!prob.is_string()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    const auto &prob_token = str_split(prob.get<std::string>(), '_', false, 2);
    if (prob_token.size() == 3 && prob_token[1] == "IN") {
        if (prob_token[0] != "1") {
            return ParseErrorType::GENERIC;
        }
        byte denominator;
        info_set_value(denominator, prob_token[2]);
        monrace.freq_spell = 100 / denominator;
    }

    const auto shoot = skill_data.contains("shoot");
    if (shoot) {
        if (const auto ret = info_set_dice(get_json_value(skill_data, "shoot").get<std::string>(), monrace.shoot_damage_dice, true); !ret) {
            return ret.error();
        }
        monrace.ability_flags.set(MonsterAbilityType::SHOOT);
    }

    const auto &skill_list = get_json_value(skill_data, "list");
    if (skill_list.is_null()) {
        if (!shoot) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }
        return ParseErrorType::NONE;
    }

    if (!skill_list.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    for (auto &skill : skill_list.items()) {
        if (!skill.value().is_string()) {
            return ParseErrorType::INVALID_TYPE;
        }
        if (!grab_one_spell_flag(monrace, skill.value().get<std::string>())) {
            return ParseErrorType::INVALID_FLAG;
        }
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターのアライアンス情報をセットする
 * @param skill_data 発動能力情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_alliance(const nlohmann::json &alliance_data, MonraceDefinition &monrace)
{
    if (alliance_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!alliance_data.is_string()) {
        return ParseErrorType::INVALID_FLAG;
    }

    const auto alliance_tag = alliance_data.get<std::string>();
    for (auto a : alliance_list) {
        if (a.second->tag == alliance_tag) {
            monrace.alliance_idx = static_cast<AllianceType>(a.second->id);
            return ParseErrorType::NONE;
        }
    }
    return ParseErrorType::INVALID_FLAG;
}

/*
 * @brief JSON Objectからモンスターの死亡時召喚情報をセットする
 * @param summon_data 死亡時召喚情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_final_summons(const nlohmann::json &summon_data, MonraceDefinition &monrace)
{
    if (summon_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!summon_data.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    for (auto &summon_item : summon_data) {
        if (!summon_item.is_object()) {
            return summon_item.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        int id, probability, min_num, max_num, radius;
        if (const auto err = info_set_integer(summon_item["id"], id, true, Range(1, 9999)); !err) {
            return err.error();
        }
        if (const auto err = info_set_integer(summon_item["probability"], probability, true, Range(1, 100)); !err) {
            return err.error();
        }
        if (const auto err = info_set_integer(summon_item["min_num"], min_num, true, Range(0, 99)); !err) {
            return err.error();
        }
        if (const auto err = info_set_integer(summon_item["max_num"], max_num, true, Range(1, 99)); !err) {
            return err.error();
        }
        if (min_num > max_num) {
            return ParseErrorType::INVALID_VALUE;
        }
        if (const auto err = info_set_integer(summon_item["radius"], radius, true, Range(1, 20)); !err) {
            return err.error();
        }
        monrace.emplace_final_summon(i2enum<MonraceId>(id), probability, min_num, max_num, radius);
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターのメッセージをセットする
 * @param message_data メッセージ情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_message(const nlohmann::json &message_data, MonraceDefinition &monrace)
{
    if (message_data.is_null()) {
        return ParseErrorType::NONE;
    }
    if (!message_data.is_array()) {
        return ParseErrorType::INVALID_TYPE;
    }

    for (const auto &message : message_data) {
        if (!message.is_object()) {
            return message.is_null() ? ParseErrorType::TOO_FEW_ARGUMENTS : ParseErrorType::INVALID_TYPE;
        }

        const auto action = info_read_token(message["action"], monrace_message_flags);
        if (!action) {
            return action.error();
        }

        int chance{};
        if (const auto err = info_set_integer(message["chance"], chance, true, Range(1, 100)); !err) {
            return err.error();
        }

        bool use_name = true;
        if (const auto err = info_set_bool(get_json_value(message, "use_name"), use_name, false); !err) {
            return err.error();
        }

        std::string str;
        if (const auto err = info_set_string(message["message"], str, false); !err) {
            return err.error();
        }

        MonraceMessageList::get_instance().emplace((int)monrace.idx, *action, chance, use_name, str);
    }
    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの地形変化率をセットする
 * @param terrain_data 地形変化情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_terrain_feature(const nlohmann::json &terrain_data, MonraceDefinition &monrace)
{
    if (terrain_data.is_null()) {
        return ParseErrorType::NONE;
    }

    if (!terrain_data.is_array()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    for (const auto &terrain : terrain_data) {
        if (!terrain.contains("id") || !terrain.contains("probability")) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }

        FEAT_IDX feature_id{};
        if (const auto err = info_set_integer(terrain["id"], feature_id, true, Range(0, 9999)); !err) {
            return err.error();
        }

        const auto &probability_str = terrain["probability"].get<std::string>();

        // "X_IN_Y" 形式をパース
        size_t in_pos = probability_str.find("_IN_");
        if (in_pos == std::string::npos) {
            return ParseErrorType::INVALID_FLAG;
        }

        const auto numer_str = probability_str.substr(0, in_pos);
        const auto denom_str = probability_str.substr(in_pos + 4); // "_IN_" を除去

        int numerator, denominator;
        try {
            numerator = std::stoi(numer_str);
            denominator = std::stoi(denom_str);
        } catch (...) {
            return ParseErrorType::INVALID_FLAG;
        }

        if (numerator <= 0 || denominator <= 0) {
            return ParseErrorType::INVALID_FLAG;
        }

        // 分子、分母、地形IDを設定
        monrace.change_feats.push_back({ numerator, denominator, feature_id });
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターのモンスター自然生成率をセットする
 * @param spawn_data 自然生成情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_spawn_creature(const nlohmann::json &spawn_data, MonraceDefinition &monrace)
{
    if (spawn_data.is_null()) {
        return ParseErrorType::NONE;
    }

    if (!spawn_data.is_array()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    for (const auto &spawn : spawn_data) {
        if (!spawn.contains("id") || !spawn.contains("probability")) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }

        MonraceId monrace_id{};
        if (const auto err = info_set_integer(spawn["id"], monrace_id, true, Range(0, 9999)); !err) {
            return err.error();
        }

        const auto &probability_str = spawn["probability"].get<std::string>();

        // "X_IN_Y" 形式をパース
        size_t in_pos = probability_str.find("_IN_");
        if (in_pos == std::string::npos) {
            return ParseErrorType::INVALID_FLAG;
        }

        const auto numer_str = probability_str.substr(0, in_pos);
        const auto denom_str = probability_str.substr(in_pos + 4); // "_IN_" を除去

        int numerator, denominator;
        try {
            numerator = std::stoi(numer_str);
            denominator = std::stoi(denom_str);
        } catch (...) {
            return ParseErrorType::INVALID_FLAG;
        }

        if (numerator <= 0 || denominator <= 0) {
            return ParseErrorType::INVALID_FLAG;
        }

        // 分子、分母、モンスターIDを設定
        monrace.spawn_monsters.push_back({ numerator, denominator, monrace_id });
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターのモンスター自然生成アイテム率をセットする
 * @param spawn_data 自然生成情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_spawn_item(const nlohmann::json &spawn_data, MonraceDefinition &monrace)
{
    if (spawn_data.is_null()) {
        return ParseErrorType::NONE;
    }

    if (!spawn_data.is_array()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    for (const auto &spawn : spawn_data) {
        if (!spawn.contains("id") || !spawn.contains("probability")) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }

        short item_id{};
        if (const auto err = info_set_integer(spawn["id"], item_id, true, Range(0, 9999)); !err) {
            return err.error();
        }

        const auto &probability_str = spawn["probability"].get<std::string>();

        // "X_IN_Y" 形式をパース
        size_t in_pos = probability_str.find("_IN_");
        if (in_pos == std::string::npos) {
            return ParseErrorType::INVALID_FLAG;
        }

        const auto numer_str = probability_str.substr(0, in_pos);
        const auto denom_str = probability_str.substr(in_pos + 4); // "_IN_" を除去

        int numerator, denominator;
        try {
            numerator = std::stoi(numer_str);
            denominator = std::stoi(denom_str);
        } catch (...) {
            return ParseErrorType::INVALID_FLAG;
        }

        if (numerator <= 0 || denominator <= 0) {
            return ParseErrorType::INVALID_FLAG;
        }

        // 分子、分母、アイテムIDを設定
        monrace.spawn_items.push_back({ numerator, denominator, item_id });
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief 排他グループ (exclusive_group) が連続したエントリで構成されているか検証する
 * @param drops 検証対象の指定リスト
 * @param first_added 今回の読込で追加した先頭要素の添字
 * @return エラーコード
 * @details 実行時 (`roll_fixed_item_entry`) は `fired_groups` をリスト全体で持つため、
 *          同じ番号が離れて現れても択一として扱う。一方で思い出表示
 *          (`display_drop_entries`) は直前のエントリと同じ番号のときだけ「さもなくば」で
 *          繋ぐため、**飛び飛びの再利用は表示と実挙動が食い違う**。
 *          択一を意図するなら並べて書けばよいので、非連続の再利用は読込時に弾く。
 */
static ParseErrorType validate_exclusive_groups(const std::vector<MonraceDropKind> &drops, size_t first_added)
{
    std::set<int> closed_groups;
    auto previous_group = 0;
    for (auto i = first_added; i < drops.size(); i++) {
        const auto group = drops[i].exclusive_group;
        if (group == previous_group) {
            continue;
        }

        // 直前のグループはここで途切れるので、以降での再利用を禁じる。
        if (previous_group > 0) {
            closed_groups.insert(previous_group);
        }

        if ((group > 0) && closed_groups.contains(group)) {
            return ParseErrorType::INVALID_FLAG;
        }

        previous_group = group;
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの固定ドロップ指定をセットする (drop_kind / drop_tval 共通)
 * @param drop_data 固定ドロップ情報の格納されたJSON Object
 * @param id_key 対象を指定するキー名 ("id" = ベースアイテムID / "tval" = アイテム種別)
 * @param id_range id_key で取り得る値の範囲
 * @param drops 保管先のドロップ指定リスト
 * @param allows_kill_interval "kill_interval" (確定 N 体に 1 体) の指定を許すか
 * @param is_itemkind アイテム種別指定 (`*_tval`) なら true
 * @return エラーコード
 * @details 対象の指定方法以外の書式 (probability / grade / dice) は両者で完全に同一。
 *          任意の "kill_interval" は累計撃破数を参照するため drop_* 専用、
 *          任意の "use_allocation_table" は品目抽選の設定なので *_tval 専用。
 *          任意の "sval_min" も品目抽選の設定なので *_tval 専用。
 *          任意の "exclusive_group" / "apply_magic" / "allows_fixed_artifact" /
 *          "min_dun_level" は 4 キー共通で指定できる。
 */
static ParseErrorType set_mon_drop_entries(const nlohmann::json &drop_data, std::string_view id_key, const Range &id_range, std::vector<MonraceDropKind> &drops, bool allows_kill_interval, bool is_itemkind)
{
    if (drop_data.is_null()) {
        return ParseErrorType::NONE;
    }

    if (!drop_data.is_array()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    const auto first_added = drops.size();
    for (const auto &drop_item : drop_data) {
        // category 指定時は tval を省略できる (分類が候補を決めるため)。
        const auto has_category = is_itemkind && drop_item.contains("category");
        if ((!drop_item.contains(id_key) && !has_category) || !drop_item.contains("probability") || !drop_item.contains("grade") || !drop_item.contains("dice")) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }

        short target_id = 0;
        if (drop_item.contains(id_key)) {
            if (const auto err = info_set_integer(drop_item[std::string(id_key)], target_id, true, id_range); !err) {
                return err.error();
            }
        }

        const auto &probability_str = drop_item["probability"].get<std::string>();

        // "X_IN_Y" 形式をパース
        size_t in_pos = probability_str.find("_IN_");
        if (in_pos == std::string::npos) {
            return ParseErrorType::INVALID_FLAG;
        }

        const auto numer_str = probability_str.substr(0, in_pos);
        const auto denom_str = probability_str.substr(in_pos + 4); // "_IN_" を除去

        int numerator, denominator;
        try {
            numerator = std::stoi(numer_str);
            denominator = std::stoi(denom_str);
        } catch (...) {
            return ParseErrorType::INVALID_FLAG;
        }

        if (numerator <= 0 || denominator <= 0) {
            return ParseErrorType::INVALID_FLAG;
        }

        int grade{};
        if (const auto err = info_set_integer(drop_item["grade"], grade, true, Range(-2, 2)); !err) {
            return err.error();
        }

        // ダイス情報の解析 ("XdY" 形式)
        const auto &dice_str = drop_item["dice"].get<std::string>();
        size_t d_pos = dice_str.find('d');
        if (d_pos == std::string::npos) {
            return ParseErrorType::INVALID_FLAG;
        }

        const auto dice_num_str = dice_str.substr(0, d_pos);
        const auto dice_side_str = dice_str.substr(d_pos + 1);

        int dice_num, dice_side;
        try {
            dice_num = std::stoi(dice_num_str);
            dice_side = std::stoi(dice_side_str);
        } catch (...) {
            return ParseErrorType::INVALID_FLAG;
        }

        if (dice_num <= 0 || dice_side <= 0) {
            return ParseErrorType::INVALID_FLAG;
        }

        // "確実に N 体に 1 体" を表す任意指定。累計撃破数を参照するため
        // drop_* 専用で、equip_* への指定はデータ不備として読込時に弾く。
        auto kill_interval = 1;
        if (drop_item.contains("kill_interval")) {
            if (!allows_kill_interval) {
                return ParseErrorType::INVALID_FLAG;
            }

            if (const auto err = info_set_integer(drop_item["kill_interval"], kill_interval, true, Range(1, 1000)); !err) {
                return err.error();
            }
        }

        // 品目を深度加重で選ぶ任意指定。品目を名指しする `*_kind` では意味を
        // 持たないため、`*_tval` 専用として読込時に弾く。
        auto use_allocation_table = false;
        if (drop_item.contains("use_allocation_table")) {
            if (!is_itemkind) {
                return ParseErrorType::INVALID_FLAG;
            }

            const auto &value = drop_item["use_allocation_table"];
            if (!value.is_boolean()) {
                return ParseErrorType::INVALID_FLAG;
            }

            use_allocation_table = value.get<bool>();
        }

        // 「どれか 1 つだけ」を表す任意指定。同じ番号を持つエントリ同士は
        // 先勝ちカスケードで択一になる。4 キーいずれでも指定できる。
        auto exclusive_group = 0;
        if (drop_item.contains("exclusive_group")) {
            if (const auto err = info_set_integer(drop_item["exclusive_group"], exclusive_group, true, Range(1, 100)); !err) {
                return err.error();
            }
        }

        // 魔法的強化を与えるかの任意指定。false ならベースアイテムのまま生成する
        // (grade は無視される)。4 キーいずれでも指定できる。
        auto apply_magic = true;
        if (drop_item.contains("apply_magic")) {
            const auto &value = drop_item["apply_magic"];
            if (!value.is_boolean()) {
                return ParseErrorType::INVALID_FLAG;
            }

            apply_magic = value.get<bool>();
        }

        // 種別の中の一部だけを候補にする任意指定。品目を名指しする `*_kind` では
        // 意味を持たないため、`*_tval` 専用として読込時に弾く。
        auto sval_min = 0;
        if (drop_item.contains("sval_min")) {
            if (!is_itemkind) {
                return ParseErrorType::INVALID_FLAG;
            }

            if (const auto err = info_set_integer(drop_item["sval_min"], sval_min, true, Range(0, 255)); !err) {
                return err.error();
            }
        }

        // 固定アーティファクト化を許すかの任意指定。4 キーいずれでも指定できる。
        auto allows_fixed_artifact = false;
        if (drop_item.contains("allows_fixed_artifact")) {
            const auto &value = drop_item["allows_fixed_artifact"];
            if (!value.is_boolean()) {
                return ParseErrorType::INVALID_FLAG;
            }

            allows_fixed_artifact = value.get<bool>();
        }

        // 浅い階では発火させない任意指定。4 キーいずれでも指定できる。
        auto min_dun_level = 0;
        if (drop_item.contains("min_dun_level")) {
            if (const auto err = info_set_integer(drop_item["min_dun_level"], min_dun_level, true, Range(0, 128)); !err) {
                return err.error();
            }
        }

        // tval を跨ぐ分類指定。`*_tval` 専用。
        auto category = MonraceDropCategory::NONE;
        if (drop_item.contains("category")) {
            if (!is_itemkind) {
                return ParseErrorType::INVALID_FLAG;
            }

            const auto &category_str = drop_item["category"];
            if (!category_str.is_string()) {
                return ParseErrorType::INVALID_FLAG;
            }

            const auto found = monrace_drop_category.find(category_str.get<std::string>());
            if (found == monrace_drop_category.end()) {
                return ParseErrorType::INVALID_FLAG;
            }

            category = found->second;
        }

        // 必ず固定アーティファクトとして生成する任意指定。品目を名指しする `*_kind` 専用。
        auto fixed_artifact = FixedArtifactId::NONE;
        if (drop_item.contains("fixed_artifact")) {
            if (is_itemkind) {
                return ParseErrorType::INVALID_FLAG;
            }

            if (const auto err = info_set_integer(drop_item["fixed_artifact"], fixed_artifact, true, Range(1, 1024)); !err) {
                return err.error();
            }

            // ArtifactDefinitions.jsonc は MonraceDefinitions.jsonc より先に読まれる。
            const auto &artifacts = ArtifactList::get_instance();
            const auto exists = std::any_of(artifacts.begin(), artifacts.end(), [fixed_artifact](const auto &pair) { return pair.first == fixed_artifact; });
            if (!exists) {
                return ParseErrorType::INVALID_FLAG;
            }
        }

        // 分子、分母、対象 (アイテムID or アイテム種別)、グレード、ドロップ個数ダイス ("XdY")、
        // 撃破数間隔、深度加重抽選の有無、排他グループ、魔法的強化の有無、
        // 最小 sval、固定アーティファクト許可、最小階層、分類を設定
        drops.push_back({ numerator, denominator, target_id, grade, Dice(dice_num, dice_side), kill_interval, use_allocation_table, exclusive_group, apply_magic, sval_min, allows_fixed_artifact, min_dun_level, category, fixed_artifact });
    }

    return validate_exclusive_groups(drops, first_added);
}

/*!
 * @brief 指定されたアイテム種別に生成可能なベースアイテムが存在するか調べる
 * @param tval アイテム種別
 * @param sval_min 候補として許す最小 sval (0 で下限なし)
 * @return 1 つでも存在すれば true
 * @details 死亡時ドロップは `lookup_baseitem_id({ tval, 0 })` で当該種別から無作為に
 *          ベースアイテムを選ぶが、種別に候補が 1 つも無いと例外を投げる。
 *          データ読込時に弾いて実行時の異常終了を防ぐ。
 */
static bool has_any_baseitem_of_kind(ItemKindType tval, int sval_min)
{
    const auto &baseitems = BaseitemList::get_instance();
    const auto &bi_ids = baseitems.collect_valid_bi_ids();
    return std::any_of(bi_ids.begin(), bi_ids.end(),
        [&baseitems, tval, sval_min](short bi_id) {
            const auto &bi_key = baseitems.get_baseitem(bi_id).bi_key;
            return (bi_key.tval() == tval) && (bi_key.sval() >= sval_min);
        });
}

/*!
 * @brief JSON ObjectからベースアイテムID指定の固定アイテム情報をセットする
 * @param json_data 固定アイテム情報の格納されたJSON Object
 * @param entries 保管先のリスト
 * @param allows_kill_interval "kill_interval" の指定を許すか (drop_* のみ true)
 * @return エラーコード
 */
static ParseErrorType set_mon_baseitem_entries(const nlohmann::json &json_data, std::vector<MonraceDropKind> &entries, bool allows_kill_interval)
{
    return set_mon_drop_entries(json_data, "id", Range(0, 9999), entries, allows_kill_interval, false);
}

/*!
 * @brief JSON Objectからアイテム種別指定の固定アイテム情報をセットする
 * @param json_data 固定アイテム情報の格納されたJSON Object
 * @param entries 保管先のリスト
 * @param allows_kill_interval "kill_interval" の指定を許すか (drop_* のみ true)
 * @return エラーコード
 * @details `*_kind` がベースアイテムを 1 つ指定するのに対し、`*_tval` は種別のみを
 *          指定し、実際のベースアイテムは当該種別から無作為に選ばれる。
 */
static ParseErrorType set_mon_itemkind_entries(const nlohmann::json &json_data, std::vector<MonraceDropKind> &entries, bool allows_kill_interval)
{
    const auto first_added = entries.size();
    if (const auto err = set_mon_drop_entries(json_data, "tval", Range(0, 128), entries, allows_kill_interval, true); err != ParseErrorType::NONE) {
        return err;
    }

    // 候補の無い種別を指定されるとアイテム生成時に例外を投げるため、読込時に弾く。
    // category 指定は tval を見ないので検査対象外。
    for (auto i = first_added; i < entries.size(); i++) {
        if (entries[i].category != MonraceDropCategory::NONE) {
            continue;
        }

        if (!has_any_baseitem_of_kind(i2enum<ItemKindType>(entries[i].id), entries[i].sval_min)) {
            return ParseErrorType::INVALID_FLAG;
        }
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief JSON Objectからモンスターの生成時装備情報 (ベースアイテムID指定) をセットする
 * @param equip_data 生成時装備情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_equip_kinds(const nlohmann::json &equip_data, MonraceDefinition &monrace)
{
    return set_mon_baseitem_entries(equip_data, monrace.equip_kinds, false);
}

/*!
 * @brief JSON Objectからモンスターの生成時装備情報 (アイテム種別指定) をセットする
 * @param equip_data 生成時装備情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_equip_tvals(const nlohmann::json &equip_data, MonraceDefinition &monrace)
{
    return set_mon_itemkind_entries(equip_data, monrace.equip_tvals, false);
}

/*!
 * @brief JSON Objectからモンスターの死亡時ドロップ情報 (ベースアイテムID指定) をセットする
 * @param drop_data ドロップアイテム情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_drop_kinds(const nlohmann::json &drop_data, MonraceDefinition &monrace)
{
    return set_mon_baseitem_entries(drop_data, monrace.drop_kinds, true);
}

/*!
 * @brief JSON Objectからモンスターの死亡時ドロップ情報 (アイテム種別指定) をセットする
 * @param drop_data アイテム種別ドロップ情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_drop_tvals(const nlohmann::json &drop_data, MonraceDefinition &monrace)
{
    return set_mon_itemkind_entries(drop_data, monrace.drop_tvals, true);
}

/*!
 * @brief JSON Objectからモンスターの死亡時召喚情報をセットする
 * @param dead_spawn_data 死亡時召喚情報の格納されたJSON Object
 * @param monrace 保管先のモンスター種族構造体
 * @return エラーコード
 */
ParseErrorType RaceReader::set_mon_dead_spawns(const nlohmann::json &dead_spawn_data, MonraceDefinition &monrace)
{
    if (dead_spawn_data.is_null()) {
        return ParseErrorType::NONE;
    }

    if (!dead_spawn_data.is_array()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    for (const auto &dead_spawn : dead_spawn_data) {
        if (!dead_spawn.contains("id") || !dead_spawn.contains("probability") || !dead_spawn.contains("dice")) {
            return ParseErrorType::TOO_FEW_ARGUMENTS;
        }

        MonraceId monrace_id{};
        if (const auto err = info_set_integer(dead_spawn["id"], monrace_id, true, Range(0, 9999)); !err) {
            return err.error();
        }

        const auto &probability_str = dead_spawn["probability"].get<std::string>();

        // "X_IN_Y" 形式をパース
        size_t in_pos = probability_str.find("_IN_");
        if (in_pos == std::string::npos) {
            return ParseErrorType::INVALID_FLAG;
        }

        const auto numer_str = probability_str.substr(0, in_pos);
        const auto denom_str = probability_str.substr(in_pos + 4); // "_IN_" を除去

        int numerator, denominator;
        try {
            numerator = std::stoi(numer_str);
            denominator = std::stoi(denom_str);
        } catch (...) {
            return ParseErrorType::INVALID_FLAG;
        }

        if (numerator <= 0 || denominator <= 0) {
            return ParseErrorType::INVALID_FLAG;
        }

        // ダイス情報の解析 ("XdY" 形式)
        const auto &dice_str = dead_spawn["dice"].get<std::string>();
        size_t d_pos = dice_str.find('d');
        if (d_pos == std::string::npos) {
            return ParseErrorType::INVALID_FLAG;
        }

        const auto dice_num_str = dice_str.substr(0, d_pos);
        const auto dice_side_str = dice_str.substr(d_pos + 1);

        int dice_num, dice_side;
        try {
            dice_num = std::stoi(dice_num_str);
            dice_side = std::stoi(dice_side_str);
        } catch (...) {
            return ParseErrorType::INVALID_FLAG;
        }

        if (dice_num <= 0 || dice_side <= 0) {
            return ParseErrorType::INVALID_FLAG;
        }

        // 分子、分母、モンスターID、ダイス面数、ダイス個数を設定
        monrace.dead_spawns.push_back({ numerator, denominator, monrace_id, dice_side, dice_num });
    }

    return ParseErrorType::NONE;
}

/*!
 * @brief モンスター種族情報(JSON Object)のパース関数
 * @param mon_data モンスターデータの格納されたJSON Object
 * @return エラーコード
 */
RaceReader::RaceReader(nlohmann::json &monrace_data, int &previous_id)
    : monrace_data(monrace_data)
    , previous_id(previous_id)
{
}

ParseErrorType RaceReader::read()
{
    auto &mon_data = this->monrace_data;

    if (!mon_data["id"].is_number_integer()) {
        return ParseErrorType::TOO_FEW_ARGUMENTS;
    }

    int monrace_id_int{};
    if (const auto err = info_set_integer(mon_data["id"], monrace_id_int, true, Range(0, 9999)); !err) {
        return err.error();
    }
    if (monrace_id_int < this->previous_id) {
        return ParseErrorType::NON_SEQUENTIAL_RECORDS;
    }

    this->previous_id = monrace_id_int;
    const auto monrace_id = i2enum<MonraceId>(monrace_id_int);
    auto &monraces = MonraceList::get_instance();
    auto &monrace = monraces.emplace(monrace_id);
    monrace.idx = monrace_id;

    ParseErrorType err;
    err = set_mon_name(mon_data["name"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター名読込失敗。ID: '{}'。", "Failed to load monster name. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_symbol(mon_data["symbol"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスターシンボル読込失敗。ID: '{}'。", "Failed to load monster symbol. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_speed(mon_data["speed"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター速度読込失敗。ID: '{}'。", "Failed to load monster speed. ID: '{}'."), monrace_id_int);
        return err;
    }
    if (const auto result = info_set_dice(mon_data["hit_point"], monrace.hit_dice, true); !result) {
        msg_print(_("モンスターHP読込失敗。ID: '{}'。", "Failed to load monster HP. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    // レベル別HPテーブル用の1レベルあたりHPダイス (任意指定)。未指定なら hit_dice から既定値を算出する。
    if (const auto result = info_set_dice(mon_data["hit_point_per_level"], monrace.hit_dice_per_level, false); !result) {
        msg_print(_("モンスターレベル別HP読込失敗。ID: '{}'。", "Failed to load monster HP per level. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_integer(mon_data["vision"], monrace.aaf, true, Range(0, 999)); !result) {
        msg_print(_("モンスター感知範囲読込失敗。ID: '{}'。", "Failed to load monster vision. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_integer(mon_data["armor_class"], monrace.ac, true, Range(0, 10000)); !result) {
        msg_print(_("モンスターAC読込失敗。ID: '{}'。", "Failed to load monster AC. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_integer(mon_data["alertness"], monrace.sleep, true, Range(0, 255)); !result) {
        msg_print(_("モンスター警戒度読込失敗。ID: '{}'。", "Failed to load monster alertness. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_integer(mon_data["level"], monrace.level, true, Range(0, 255)); !result) {
        msg_print(_("モンスターレベル読込失敗。ID: '{}'。", "Failed to load monster level. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    DEPTH max_level = 0;
    if (const auto result = info_set_integer(mon_data["max_level"], max_level, false, Range(0, MAX_DEPTH - 1)); !result) {
        msg_print(_("モンスター生成上限階層読込失敗。ID: '{}'。", "Failed to load monster max level. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (!mon_data["max_level"].is_null()) {
        if (max_level < monrace.level) {
            msg_print(_("モンスター生成上限階層が出現階層未満。ID: '{}'。", "Monster max level is lower than its level. ID: '{}'."), monrace_id_int);
            return ParseErrorType::INVALID_FLAG;
        }
        monrace.max_level = max_level;
    }
    if (const auto result = info_set_integer(mon_data["rarity"], monrace.rarity, true, Range(0, 255)); !result) {
        msg_print(_("モンスター希少度読込失敗。ID: '{}'。", "Failed to load monster rarity. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター希少度範囲外。ID: '{}'。", "Monster rarity is out of range. ID: '{}'."), monrace_id_int);
        return err;
    }
    if (const auto result = info_set_integer(mon_data["exp"], monrace.mexp, true, Range(0, 9999999)); !result) {
        msg_print(_("モンスター経験値読込失敗。ID: '{}'。", "Failed to load monster exp. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    err = set_mon_evolve(mon_data["evolve"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター進化情報読込失敗。ID: '{}'。", "Failed to load monster evolve data. ID: '{}'."), monrace_id_int);
        return err;
    }

    err = set_mon_transform(mon_data["transform"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター変身情報読込失敗。ID: '{}'。", "Failed to load monster transform data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_sex(mon_data["sex"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター性別読込失敗。ID: '{}'。", "Failed to load monster sex. ID: '{}'."), monrace_id_int);
        return err;
    }

    err = set_mon_personality(mon_data["personality"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター性格読込失敗。ID: '{}'。", "Failed to load monster personality. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_player_race(mon_data["player_race"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター種族読込失敗。ID: '{}'。", "Failed to load monster player_race. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_player_class(mon_data["player_class"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター職業読込失敗。ID: '{}'。", "Failed to load monster player_class. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_armament_level(mon_data["armament_level"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター武装度読込失敗。ID: '{}'。", "Failed to load monster armament_level. ID: '{}'."), monrace_id_int);
        return err;
    }
    if (const auto result = info_set_bool(mon_data["grows_stats"], monrace.grows_stats, false); !result) {
        msg_print(_("モンスター能力成長フラグ読込失敗。ID: '{}'。", "Failed to load monster grows_stats. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["consumes_mp"], monrace.consumes_mp, false); !result) {
        msg_print(_("モンスターMP消費フラグ読込失敗。ID: '{}'。", "Failed to load monster consumes_mp. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["drops_sacred_treasures"], monrace.drops_sacred_treasures, false); !result) {
        msg_print(_("モンスター三種の神器ドロップフラグ読込失敗。ID: '{}'。", "Failed to load monster drops_sacred_treasures. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["equips_only_fixed_items"], monrace.equips_only_fixed_items, false); !result) {
        msg_print(_("モンスター固定装備限定フラグ読込失敗。ID: '{}'。", "Failed to load monster equips_only_fixed_items. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    err = set_mon_mutations(mon_data["mutations"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター突然変異読込失敗。ID: '{}'。", "Failed to load monster mutations. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_realm_abilities(mon_data["realm_abilities"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター魔法領域読込失敗。ID: '{}'。", "Failed to load monster realm_abilities. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_realm_abilities2(mon_data["realm_abilities2"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター第2魔法領域読込失敗。ID: '{}'。", "Failed to load monster realm_abilities2. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_player_realms(mon_data["player_realm1"], mon_data["player_realm2"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター開始時魔法領域読込失敗。ID: '{}'。", "Failed to load monster player_realm1/2. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_spellbook_realm(mon_data["spellbook_realm"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター魔導書領域読込失敗。ID: '{}'。", "Failed to load monster spellbook_realm. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_spellbook_indices(mon_data["spellbook_indices"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター魔導書番号読込失敗。ID: '{}'。", "Failed to load monster spellbook_indices. ID: '{}'."), monrace_id_int);
        return err;
    }
    if (const auto result = info_set_bool(mon_data["suffers_poison_dot"], monrace.suffers_poison_dot, false); !result) {
        msg_print(_("モンスター継続毒フラグ読込失敗。ID: '{}'。", "Failed to load monster suffers_poison_dot. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["applies_player_race_resistances"], monrace.applies_player_race_resistances, false); !result) {
        msg_print(_("モンスター種族耐性反映フラグ読込失敗。ID: '{}'。", "Failed to load monster applies_player_race_resistances. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["applies_player_race_reflection"], monrace.applies_player_race_reflection, false); !result) {
        msg_print(_("モンスター種族反射反映フラグ読込失敗。ID: '{}'。", "Failed to load monster applies_player_race_reflection. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["applies_player_race_regeneration"], monrace.applies_player_race_regeneration, false); !result) {
        msg_print(_("モンスター種族再生反映フラグ読込失敗。ID: '{}'。", "Failed to load monster applies_player_race_regeneration. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["applies_player_race_speed"], monrace.applies_player_race_speed, false); !result) {
        msg_print(_("モンスター種族加速反映フラグ読込失敗。ID: '{}'。", "Failed to load monster applies_player_race_speed. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["applies_player_race_telepathy"], monrace.applies_player_race_telepathy, false); !result) {
        msg_print(_("モンスター種族テレパシー反映フラグ読込失敗。ID: '{}'。", "Failed to load monster applies_player_race_telepathy. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["grows_melee_proficiency"], monrace.grows_melee_proficiency, false); !result) {
        msg_print(_("モンスター戦闘習熟フラグ読込失敗。ID: '{}'。", "Failed to load monster grows_melee_proficiency. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_bool(mon_data["applies_stat_combat_bonus"], monrace.applies_stat_combat_bonus, false); !result) {
        msg_print(_("モンスター能力値戦闘反映フラグ読込失敗。ID: '{}'。", "Failed to load monster applies_stat_combat_bonus. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_integer(mon_data["odds_correction_ratio"], monrace.arena_ratio, false, Range(1, 9999)); !result) {
        msg_print(_("モンスター賭け倍率読込失敗。ID: '{}'。", "Failed to load monster odds for arena. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    if (const auto result = info_set_integer(mon_data["start_hp_percentage"], monrace.cur_hp_per, false, Range(0, 99)); !result) {
        msg_print(_("モンスター初期体力読込失敗。ID: '{}'。", "Failed to load monster starting HP. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    err = set_mon_stat_modifiers(mon_data["stat_modifiers"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター能力値補正読込失敗。ID: '{}'。", "Failed to load monster stat modifiers. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_fixed_stats(mon_data["fixed_stats"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター能力値固定指定読込失敗。ID: '{}'。", "Failed to load monster fixed stats. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_materials(mon_data["materials"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター材質読込失敗。ID: '{}'。", "Failed to load monster materials. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_body_structure(mon_data["body_structure"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター体構造読込失敗。ID: '{}'。", "Failed to load monster body structure. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_civilization(mon_data["civilization"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター文明水準読込失敗。ID: '{}'。", "Failed to load monster civilization level. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_extended_slots(mon_data["extended_equipment_slots"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター拡張装備スロット読込失敗。ID: '{}'。", "Failed to load monster extended equipment slots. ID: '{}'."), monrace_id_int);
        return err;
    }
    if (const auto result = info_set_integer(mon_data["mob"], monrace.mob_num, false, Range(0, 9999999)); !result) {
        msg_print(_("モンスター基本モブ数読込失敗。ID: '{}'。", "Failed to load monster base mob number. ID: '{}'."), monrace_id_int);
        return result.error();
    } else {
        monrace.max_num = monrace.mob_num;
    }
    err = set_mon_artifacts(mon_data["artifacts"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター固定アーティファクトドロップ情報読込失敗。ID: '{}'。", "Failed to load monster artifact drop data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_escorts(mon_data["escorts"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター護衛情報読込失敗。ID: '{}'。", "Failed to load monster escorts. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_blows(mon_data["blows"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター打撃情報読込失敗。ID: '{}'。", "Failed to load monster blow data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_flags(mon_data["flags"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスターフラグ読込失敗。ID: '{}'。", "Failed to load monster flag data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_skills(mon_data["skill"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター発動能力情報読込失敗。ID: '{}'。", "Failed to load monster skill data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_final_summons(mon_data["final_summon"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター死亡時召喚情報読込失敗。ID: '{}'。", "Failed to load final summon data. ID: '{}'."), monrace_id_int);
        return err;
    }
    if (const auto result = info_set_string(mon_data["flavor"], monrace.text, false); !result) {
        msg_print(_("モンスター説明文読込失敗。ID: '{}'。", "Failed to load monster flavor text. ID: '{}'."), monrace_id_int);
        return result.error();
    }
    err = set_mon_alliance(mon_data["alliance"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスターアライアンス情報読込失敗。ID: '{}'。", "Failed to load monster alliance: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_death_random_artifact(mon_data["death_random_artifact"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター死亡時ランダムアーティファクト情報読み込みに失敗しました。 : {}", "Failed to load monster death random artifact info. : {}"), monrace.name);
        return err;
    }

    err = set_mon_death_explosion(mon_data["death_explosion"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター死亡時爆発情報読み込みに失敗しました。 : {}", "Failed to load monster death explosion info. : {}"), monrace.name);
        return err;
    }

    err = set_mon_message(mon_data["message"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスターメッセージ読込失敗。ID: '{}'。", "Failed to load monster message. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_terrain_feature(mon_data["terrain_feature"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター地形変化情報読込失敗。ID: '{}'。", "Failed to load monster terrain feature data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_spawn_creature(mon_data["spawn_creature"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター自然生成情報読み込み失敗。ID: '{}'。", "Failed to load monster spawn creature data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_spawn_item(mon_data["spawn_item"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター自然生成アイテム情報読み込み失敗。ID: '{}'。", "Failed to load monster spawn item data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_equip_kinds(mon_data["equip_kind"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター生成時装備情報読み込み失敗。ID: '{}'。", "Failed to load monster equip kind data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_equip_tvals(mon_data["equip_tval"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター生成時装備種別情報読み込み失敗。ID: '{}'。", "Failed to load monster equip tval data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_drop_kinds(mon_data["drop_kind"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスタードロップアイテム情報読み込み失敗。ID: '{}'。", "Failed to load monster drop kind data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_drop_tvals(mon_data["drop_tval"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスタードロップアイテム種別情報読み込み失敗。ID: '{}'。", "Failed to load monster drop tval data. ID: '{}'."), monrace_id_int);
        return err;
    }
    err = set_mon_dead_spawns(mon_data["dead_spawn"], monrace);
    if (err != ParseErrorType::NONE) {
        msg_print(_("モンスター死亡時召喚情報読み込み失敗。ID: '{}'。", "Failed to load monster dead spawn data. ID: '{}'."), monrace_id_int);
        return err;
    }

    return ParseErrorType::NONE;
}
