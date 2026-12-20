#include "io-dump/player-status-dump-json.h"
#include "flavor/flavor-describer.h"
#include "inventory/inventory-describer.h"
#include "inventory/inventory-slot-types.h"
#include "knowledge/knowledge-incident.h"
#include "locale/character-encoding.h"
#include "locale/localized-string.h"
#include "object/object-info.h"
#include "player-base/player-class.h"
#include "player-base/player-race.h"
#include "player-info/class-info.h"
#include "player-info/mimic-info-table.h"
#include "player/player-personality.h"
#include "player/player-realm.h"
#include "player/player-sex.h"
#include "player/player-status-flags.h"
#include "player/race-info-table.h"
#include "system/creature-entity.h"
#include "system/dungeon/dungeon-record.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "util/enum-converter.h"
#include "world/world.h"
#include <nlohmann/json.hpp>
#include <ostream>
#include <sstream>
#include <string_view>

/*!
 * @brief 文字列をUTF-8に変換してJSONに安全に追加する
 * @param str 変換する文字列
 * @return UTF-8変換後の文字列、変換に失敗した場合は元の文字列
 */
static std::string to_utf8_safe(std::string_view str)
{
#ifdef JP
    auto utf8_str = sys_to_utf8(str);
    return utf8_str ? *utf8_str : std::string(str);
#else
    return std::string(str);
#endif
}

/*!
 * @brief LocalizedStringをUTF-8に変換してJSONに安全に追加する
 * @param ls LocalizedString
 * @return UTF-8変換後の文字列
 */
static std::string localized_to_utf8_safe(const LocalizedString &ls)
{
    return to_utf8_safe(ls.string());
}

/*!
 * @brief クリーチャーの基本情報を JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 */
static void add_basic_info_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    j["basic"]["name"] = to_utf8_safe(creature.name);
    j["basic"]["level"] = creature.get_level();
    j["basic"]["experience"] = creature.get_exp();
    j["basic"]["max_experience"] = creature.get_max_exp();
    j["basic"]["age"] = creature.get_age();
    j["basic"]["height"] = creature.get_ht();
    j["basic"]["weight"] = creature.get_wt();
    j["basic"]["prestige"] = creature.get_prestige();

    if (creature.race != nullptr) {
        j["basic"]["race"] = localized_to_utf8_safe(creature.get_race_info()->title);
    }
    if (creature.pclass_ref != nullptr) {
        j["basic"]["class"] = localized_to_utf8_safe(creature.get_class_info()->title);
    }

    // モンスターはプレイヤー固有の性別・性格・魔法領域・変身形態を持たない
    if (!creature.is_player()) {
        const auto &monrace = creature.get_monrace();
        j["basic"]["monrace"] = localized_to_utf8_safe(monrace.name);
        return;
    }

    j["basic"]["sex"] = localized_to_utf8_safe(creature.get_sex_info().title);
    j["basic"]["personality"] = localized_to_utf8_safe(personality_info[creature.ppersonality].title);

    if (creature.get_mimic_form() != MimicKindType::NONE) {
        j["basic"]["mimic_form"] = localized_to_utf8_safe(mimic_info.at(creature.get_mimic_form()).title);
    }

    if (creature.get_realm1() != RealmType::NONE) {
        j["basic"]["realm1"] = localized_to_utf8_safe(PlayerRealm::get_name(creature.get_realm1()));
    }
    if (creature.get_realm2() != RealmType::NONE) {
        j["basic"]["realm2"] = localized_to_utf8_safe(PlayerRealm::get_name(creature.get_realm2()));
    }
}

/*!
 * @brief クリーチャーの能力値を JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 */
static void add_stats_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    nlohmann::json stats = nlohmann::json::array();

    const char *stat_names[6] = { "STR", "INT", "WIS", "DEX", "CON", "CHR" };
    for (int i = 0; i < A_MAX; i++) {
        nlohmann::json stat;
        stat["name"] = stat_names[i];
        stat["current"] = creature.get_stat_cur(i);
        stat["max"] = creature.get_stat_max(i);
        stat["use"] = creature.get_stat_use(i);
        stat["top"] = creature.get_stat_top(i);
        stats.push_back(stat);
    }

    j["stats"] = stats;
}

/*!
 * @brief クリーチャーの状態を JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 */
static void add_status_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    j["status"]["hitpoints"] = creature.hp;
    j["status"]["max_hitpoints"] = creature.maxhp;
    j["status"]["mana"] = creature.get_current_mp();
    j["status"]["max_mana"] = creature.get_max_mp();
    j["status"]["armor_class"] = creature.ac;
    j["status"]["display_armor_class"] = creature.get_dis_ac();

    // 所持金とアイテム
    j["status"]["gold"] = creature.get_au();

    // ダンジョン情報
    j["status"]["dungeon_level"] = creature.get_floor()->dun_level;
    const auto &dungeon_record = DungeonRecords::get_instance().get_record(creature.get_recall_dungeon());
    j["status"]["max_dungeon_level"] = dungeon_record.get_max_level();

    // ターン数
    const auto &world = AngbandWorld::get_instance();
    j["status"]["game_turn"] = world.game_turn;
}

/*!
 * @brief クリーチャーの戦闘能力を JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 */
static void add_combat_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    j["combat"]["base_to_hit"] = creature.get_to_h_b();
    j["combat"]["melee_to_hit"] = creature.get_to_h_m();
    j["combat"]["melee_to_damage"] = creature.get_to_d_m();
    j["combat"]["ranged_to_hit"] = creature.get_to_h_b();

    // 攻撃回数
    j["combat"]["num_blow"] = creature.get_num_blow(0);
    j["combat"]["num_fire"] = creature.get_num_fire();
}

/*!
 * @brief クリーチャーのスキルを JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 */
static void add_skills_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    j["skills"]["fighting"] = creature.get_skill_to_hit_melee();
    j["skills"]["shooting"] = creature.get_skill_to_hit_bow();
    j["skills"]["saving_throw"] = creature.get_skill_save();
    j["skills"]["stealth"] = creature.get_skill_stealth();
    j["skills"]["perception"] = creature.get_skill_perception();
    j["skills"]["searching"] = creature.get_skill_search();
    j["skills"]["disarming"] = creature.get_skill_disarm();
    j["skills"]["magic_device"] = creature.get_skill_device();
    j["skills"]["infravision"] = creature.get_infravision();
    j["skills"]["speed"] = creature.speed - 110;
}

/*!
 * @brief クリーチャーの死亡/勝利情報を JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 */
static void add_death_info_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    if (creature.is_dead()) {
        j["death"]["is_dead"] = true;
        j["death"]["cause"] = to_utf8_safe(creature.died_from);
        if (creature.killer_monrace_id != MonraceId::PLAYER) {
            j["death"]["killer_id"] = enum2i(creature.killer_monrace_id);
        }
        if (!creature.last_message.empty()) {
            j["death"]["last_message"] = to_utf8_safe(creature.last_message);
        }
    }

    if (creature.is_true_winner()) {
        j["death"]["is_winner"] = true;
    }
}

/*!
 * @brief クリーチャーの履歴を JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 */
static void add_history_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    nlohmann::json history = nlohmann::json::array();
    for (const auto &line : creature.history) {
        if (!line.empty()) {
            history.push_back(to_utf8_safe(line));
        }
    }
    j["history"] = history;
}

/*!
 * @brief 装備・持ち物の表示名の上限 (表示幅)
 * @details スコア送信のスキーマ (schema/ScoreSubmission.schema.json の carriedItem.name) と合わせる。
 * 銘は手入力なら MAX_INSCRIPTION 以内だが、自動拾いの銘は 1 行 (MAX_LINELEN = 1024) まで入り得るので、
 * 名前が際限なく伸びてスキーマ検証に落ちないよう、ここで同じ上限を掛ける (通常の品には届かない)
 */
constexpr size_t CARRIED_ITEM_NAME_MAX_WIDTH = 1024;

/*!
 * @brief 前後の空白を除いた部位名を返す (mention_use() は桁合わせの空白を含む)
 */
static std::string trimmed_slot_label(std::string_view label)
{
    const auto begin = label.find_first_not_of(' ');
    if (begin == std::string_view::npos) {
        return "";
    }

    const auto end = label.find_last_not_of(' ');
    return to_utf8_safe(label.substr(begin, end - begin + 1));
}

/*!
 * @brief 装備品を JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 * @details キャラクタダンプの [キャラクタの装備] と同じ並び。体構造的に無い部位は出力せず、
 * 両手持ちの空いた側は名前を "(武器を両手持ち)" にする (ダンプと同じ)。
 */
static void add_equipment_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    auto equipment = nlohmann::json::array();
    if (creature.get_equip_cnt() > 0) {
        for (const auto i_idx : INVEN_WIELDING_SLOTS) {
            if (!creature.should_display_equipment_slot(i_idx)) {
                continue;
            }

            auto item_name = describe_flavor(creature, *creature.inventory[i_idx], 0, CARRIED_ITEM_NAME_MAX_WIDTH);
            auto is_two_handed = ((i_idx == INVEN_MAIN_HAND) && can_attack_with_sub_hand(creature));
            is_two_handed |= ((i_idx == INVEN_SUB_HAND) && can_attack_with_main_hand(creature));
            if (is_two_handed && creature.has_two_handed_weapons()) {
                item_name = _("(武器を両手持ち)", "(wielding with two-hands)");
            }

            nlohmann::json entry;
            entry["slot"] = std::string(1, index_to_label(i_idx));
            entry["label"] = trimmed_slot_label(mention_use(creature, i_idx));
            entry["name"] = to_utf8_safe(item_name);
            equipment.push_back(std::move(entry));
        }
    }

    j["equipment"] = std::move(equipment);
}

/*!
 * @brief 持ち物を JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 * @details キャラクタダンプの [キャラクタの持ち物] と同じ並び
 */
static void add_inventory_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    auto inventory = nlohmann::json::array();
    for (const auto i_idx : INVEN_PACK_SLOTS) {
        if (!creature.inventory[i_idx]->is_valid()) {
            break;
        }

        nlohmann::json entry;
        entry["slot"] = std::string(1, index_to_label(i_idx));
        entry["name"] = to_utf8_safe(describe_flavor(creature, *creature.inventory[i_idx], 0, CARRIED_ITEM_NAME_MAX_WIDTH));
        inventory.push_back(std::move(entry));
    }

    j["inventory"] = std::move(inventory);
}

/*!
 * @brief これまでの出来事 (インシデント) を JSON に追加
 * @param j JSON オブジェクト
 * @param creature クリーチャーへの参照
 * @details tree は incident_tree の生の計数 (キー → 回数)。report はキャラクタダンプの
 * [これまでの出来事] と同じ整形済みの行で、モンスター名やダンジョン名などゲーム側の
 * データが無いと作れない文言を閲覧側がそのまま表示できるようにする。記録が無ければ省略する。
 */
static void add_incidents_to_json(nlohmann::json &j, CreatureEntity &creature)
{
    if (creature.incident_tree.empty()) {
        return;
    }

    auto tree = nlohmann::json::object();
    for (const auto &[key, count] : creature.incident_tree) {
        // MSVC の C4866 (operator[] の評価順) を避けるため、キーの変換は先に済ませる
        const auto utf8_key = to_utf8_safe(key);
        tree[utf8_key] = count;
    }

    std::ostringstream oss;
    write_incident_report(creature, oss);
    auto report = nlohmann::json::array();
    std::string line;
    std::istringstream iss(oss.str());
    while (std::getline(iss, line)) {
        report.push_back(to_utf8_safe(line));
    }

    while (!report.empty() && report.back().get<std::string>().empty()) {
        report.erase(report.size() - 1);
    }

    j["incidents"]["tree"] = std::move(tree);
    j["incidents"]["report"] = std::move(report);
}

/*!
 * @brief クリーチャー（プレイヤー・モンスター）のステータス情報を JSON オブジェクトとして構築する
 * @param creature クリーチャーへの参照
 * @return JSON オブジェクト
 * @details モンスターは性別・種族等一部のフィールドのみ出力し、プレイヤー専用のセクション
 * (sex/personality/realm/mimic_form/equipment/inventory/incidents) はスキップする。
 * version 2 で equipment / inventory / incidents を追加した。
 */
nlohmann::json make_creature_status_json(CreatureEntity &creature)
{
    nlohmann::json j;

    // バージョン情報
    j["version"] = {
        { "format", "bakabakaband-creature-status" },
        { "version", 2 }
    };

    // 基本情報
    add_basic_info_to_json(j, creature);

    // 能力値
    add_stats_to_json(j, creature);

    // 状態
    add_status_to_json(j, creature);

    // 戦闘能力
    add_combat_to_json(j, creature);

    // スキル
    add_skills_to_json(j, creature);

    // 死亡/勝利情報
    add_death_info_to_json(j, creature);

    // 履歴
    add_history_to_json(j, creature);

    // 装備・持ち物・これまでの出来事はプレイヤーだけが持つ (キャラクタダンプと同じ扱い)
    if (creature.is_player()) {
        add_equipment_to_json(j, creature);
        add_inventory_to_json(j, creature);
        add_incidents_to_json(j, creature);
    }

    return j;
}

/*!
 * @brief クリーチャー（プレイヤー・モンスター）のステータス情報を JSON 形式で出力する
 * @param creature クリーチャーへの参照
 * @return JSON 文字列
 */
std::string dump_player_status_json(CreatureEntity &creature)
{
    return make_creature_status_json(creature).dump(2);
}

/*!
 * @brief クリーチャー（プレイヤー・モンスター）のステータス情報を JSON 形式でファイルに出力する
 * @param creature クリーチャーへの参照
 * @param os 出力先のストリーム
 */
void dump_player_status_json_to_file(CreatureEntity &creature, std::ostream &os)
{
    auto json_str = dump_player_status_json(creature);
    os << json_str << '\n';
}
