/*!
 * @brief クリーチャー（プレイヤー・モンスター）のステータス表示メインルーチン群
 * @date 2020/02/25
 * @author Hourier
 * @details
 * ここにこれ以上関数を引っ越してくるのは禁止
 */

#include "view/display-player.h"
#include "alliance/alliance.h"
#include "dungeon/quest.h"
#include "floor/floor-util.h"
#include "game-option/text-display-options.h"
#include "inventory/inventory-slot-types.h"
#include "knowledge/knowledge-mutations.h"
#include "locale/japanese.h"
#include "mind/mind-elementalist.h"
#include "mutation/mutation-flag-types.h"
#include "object/object-info.h"
#include "player-base/player-class.h"
#include "player-info/alignment.h"
#include "player-info/class-info.h"
#include "player-info/mimic-info-table.h"
#include "player/patron.h"
#include "player/player-history.h"
#include "player/player-personality.h"
#include "player/player-realm.h"
#include "player/player-sex.h"
#include "player/player-status-flags.h"
#include "player/player-status-table.h"
#include "player/player-status.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/creature-entity.h"
#include "system/dungeon/quest-definition.h"
#include "system/floor/floor-info.h"
#include "system/item-entity.h"
#include "system/monrace/body-structure-policy.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "term/gameterm.h"
#include "term/screen-processor.h"
#include "term/term-color-types.h"
#include "view/display-characteristic.h"
#include "view/display-player-inventory-page.h"
#include "view/display-player-middle.h"
#include "view/display-player-misc-info.h"
#include "view/display-player-stat-info.h"
#include "view/display-util.h"
#include "view/status-first-page.h"
#include "world/world.h"
#include <fmt/format.h>
#include <sstream>
#include <string>
#include <tl/optional.hpp>

/*!
 * @brief
 * @param creature クリーチャーへの参照
 * @param mode ステータス表示モード
 * @return どれかの処理をこなしたらTRUE、何もしなかったらFALSE
 * @details モード 2〜5 はプレイヤー由来の項目を多く含むが、モンスター閲覧時も
 * ページ送りで参照できるようにする。モンスター時はプレイヤー前提の値が
 * 0/空で表示されるが、各サブ関数が CreatureEntity API 経由のため安全。
 */
static bool display_player_info(CreatureEntity &creature, int mode)
{
    if (mode == 2) {
        display_player_misc_info(creature);
        display_player_stat_info(creature);
        display_player_flag_info_1(creature, display_player_equippy);
        return true;
    }

    if (mode == 3) {
        display_player_flag_info_2(creature, display_player_equippy);
        return true;
    }

    if (mode == 4) {
        display_player_flag_info_3(creature, display_player_equippy);
        return true;
    }

    if (mode == 5) {
        display_player_inventory_page(creature);
        return true;
    }

    if (mode == 6) {
        TermCenteredOffsetSetter tcos(MAIN_TERM_MIN_COLS, tl::nullopt);
        do_cmd_knowledge_mutations(creature);
        return true;
    }

    return false;
}

/*!
 * @brief 名前、性別、種族、職業を表示する
 * @param creature クリーチャーへの参照
 */
static void display_player_basic_info(CreatureEntity &creature)
{
    display_player_name(creature);
    display_player_one_line(ENTRY_SEX, creature.get_sex_info().title, TERM_L_BLUE);
    if (creature.race != nullptr) {
        display_player_one_line(ENTRY_RACE, (creature.get_mimic_form() != MimicKindType::NONE ? mimic_info.at(creature.get_mimic_form()).title : creature.get_race_info()->title), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_RACE, _("なし", "None"), TERM_SLATE);
    }
    if (creature.pclass_ref != nullptr) {
        display_player_one_line(ENTRY_CLASS, (*creature.get_class_info()).title, TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_CLASS, _("なし", "None"), TERM_SLATE);
    }
}

/*!
 * @brief 魔法領域を表示する
 * @param creature クリーチャーへの参照
 */
static void display_magic_realms(CreatureEntity &creature)
{
    PlayerRealm pr(creature);
    if (!pr.realm1().is_available() && creature.get_element_realm() == ElementRealmType::NONE) {
        display_player_one_line(ENTRY_REALM, _("なし", "None"), TERM_SLATE);
        return;
    }

    if (CreatureClass(creature).equals(PlayerClassType::ELEMENTALIST)) {
        display_player_one_line(ENTRY_REALM, get_element_title(creature.get_element_realm()), TERM_L_BLUE);
        return;
    }

    std::stringstream ss;
    ss << pr.realm1().get_name();
    if (pr.realm2().is_available()) {
        ss << ", " << pr.realm2().get_name();
    }
    display_player_one_line(ENTRY_REALM, ss.str(), TERM_L_BLUE);
}

/*!
 * @ brief 年齢、身長、体重、威信を表示する
 * @param creature クリーチャーへの参照
 * @details
 * 日本語版では、身長はcmに、体重はkgに変更してある
 * モンスターは威信・死亡回数を持たないため出力しない。年齢・身長・体重は種族が定まっていて値を持つ場合のみ出力する
 */
static void display_phisique(CreatureEntity &creature)
{
    const auto is_player = creature.is_player();
    constexpr auto unset_numeric = "----";
#ifdef JP
    if (is_player || creature.get_age() > 0) {
        display_player_one_line(ENTRY_AGE, fmt::format("{}才", creature.get_age()), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_AGE, unset_numeric, TERM_SLATE);
    }
    if (is_player || creature.get_ht() > 0) {
        display_player_one_line(ENTRY_HEIGHT, fmt::format("{}cm", inch_to_cm(creature.get_ht())), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_HEIGHT, unset_numeric, TERM_SLATE);
    }
    if (is_player || creature.get_wt() > 0) {
        display_player_one_line(ENTRY_WEIGHT, fmt::format("{}kg", lb_to_kg(creature.get_wt())), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_WEIGHT, unset_numeric, TERM_SLATE);
    }
    if (is_player) {
        display_player_one_line(ENTRY_SOCIAL, fmt::format("{}  ", creature.get_prestige()), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_SOCIAL, unset_numeric, TERM_SLATE);
    }
#else
    if (is_player || creature.get_age() > 0) {
        display_player_one_line(ENTRY_AGE, fmt::format("{}", creature.get_age()), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_AGE, unset_numeric, TERM_SLATE);
    }
    if (is_player || creature.get_ht() > 0) {
        display_player_one_line(ENTRY_HEIGHT, fmt::format("{}", creature.get_ht()), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_HEIGHT, unset_numeric, TERM_SLATE);
    }
    if (is_player || creature.get_wt() > 0) {
        display_player_one_line(ENTRY_WEIGHT, fmt::format("{}", creature.get_wt()), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_WEIGHT, unset_numeric, TERM_SLATE);
    }
    if (is_player) {
        display_player_one_line(ENTRY_SOCIAL, fmt::format("{}", creature.get_prestige()), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_SOCIAL, unset_numeric, TERM_SLATE);
    }
#endif
    std::string alg = PlayerAlignment(creature).get_alignment_description();
    display_player_one_line(ENTRY_ALIGN, alg, TERM_L_BLUE);
    if (is_player) {
        display_player_one_line(ENTRY_DEATH_COUNT, fmt::format("{}  ", creature.death_count), TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_DEATH_COUNT, unset_numeric, TERM_SLATE);
    }
}

/*!
 * @brief 能力値を (減少していたら色を変えて)表示する
 * @param creature クリーチャーへの参照
 */
static void display_player_stats(CreatureEntity &creature)
{
    for (int i = 0; i < A_MAX; i++) {
        if (creature.get_stat_cur(i) < creature.get_stat_max(i)) {
            put_str(stat_names_reduced[i], 3 + i, 53);
            int value = creature.get_stat_use(i);
            c_put_str(TERM_YELLOW, cnv_stat(value), 3 + i, 60);
            value = creature.get_stat_top(i);
            c_put_str(TERM_L_GREEN, cnv_stat(value), 3 + i, 67);
        } else {
            put_str(stat_names[i], 3 + i, 53);
            c_put_str(TERM_L_GREEN, cnv_stat(creature.get_stat_use(i)), 3 + i, 60);
        }

        if (creature.get_stat_max(i) == creature.get_stat_max_max(i)) {
            c_put_str(TERM_WHITE, "!", 3 + i, _(58, 58 - 2));
        }
    }
}

/*!
 * @brief ゲームオーバーの原因を探る (生きていたら何もしない)
 * @param creature クリーチャーへの参照
 * @param statmsg メッセージバッファ
 * @return 生きていたらFALSE、死んでいたらTRUE
 */
static tl::optional<std::string> search_death_cause(CreatureEntity &creature)
{
    const auto &floor = *creature.get_floor();
    if (!creature.is_dead()) {
        return tl::nullopt;
    }

    if (AngbandWorld::get_instance().total_winner) {
        return fmt::format(_("…あなたは勝利の後{}した。", "...You {} after winning."), streq(creature.died_from, "Seppuku") ? _("切腹", "committed seppuku") : _("引退", "retired from the adventure"));
    }

    if (!floor.is_underground()) {
        constexpr auto killed_monster = _("…あなたは{1}で{0}に殺されて飽きた。", "...You were killed by {0} in {1} and got tired..");
        return fmt::format(killed_monster, creature.died_from, map_name(creature));
    }

    if (floor.is_in_quest() && QuestType::is_fixed(floor.quest_number)) {
        const auto &quests = QuestList::get_instance();

        const auto &quest = quests.get_quest(floor.quest_number);
        constexpr auto killed_quest = _("…あなたは、クエスト「{1}」で{0}に殺されて飽きた。", "...You were killed by {0} in the quest '{1}' and god tired..");
        return fmt::format(killed_quest, creature.died_from, quest.name);
    }

    constexpr auto killed_floor = _("…あなたは、{2}の{1}階で{0}に殺されて飽きた。", "...You were killed by {0} on level {1} of {2} and got tired..");
    return fmt::format(killed_floor, creature.died_from, floor.dun_level, map_name(creature));
}

/*!
 * @brief クエストフロアで生きている場合、クエスト名をバッファに詰める
 * @param creature クリーチャーへの参照
 * @param statmsg メッセージバッファ
 * @return クエスト内であればTRUE、いなければFALSE
 */
static tl::optional<std::string> decide_death_in_quest(CreatureEntity &creature)
{
    const auto &floor = *creature.get_floor();
    if (!floor.is_in_quest() || !QuestType::is_fixed(floor.quest_number)) {
        return tl::nullopt;
    }

    const auto &quests = QuestList::get_instance();
    return fmt::format(_("…あなたは現在、 クエスト「{}」を遂行中だ。", "...Now, you are in the quest '{}'."), quests.get_quest(floor.quest_number).name);
}

/*!
 * @brief 現在いるフロアを、または死んでいたらどこでどう死んだかをバッファに詰める
 * @param creature クリーチャーへの参照
 * @param statmsg メッセージバッファ
 */
static std::string decide_current_floor(CreatureEntity &creature)
{
    if (const auto death_cause = search_death_cause(creature);
        death_cause || !AngbandWorld::get_instance().character_dungeon) {
        return death_cause.value_or("");
    }

    const auto &floor = *creature.get_floor();
    if (!floor.is_underground()) {
        return fmt::format(_("…あなたは現在、 {} にいる。", "...Now, you are in {}."), map_name(creature));
    }

    if (auto decision = decide_death_in_quest(creature); decision.has_value()) {
        return decision.value();
    }

    constexpr auto fmt = _("…あなたは現在、 {0} の {1} 階で探索している。", "...Now, you are exploring level {1} of {0}.");
    return fmt::format(fmt, map_name(creature), floor.dun_level);
}

/*!
 * @brief クリーチャー（プレイヤー・モンスター）のステータス表示メイン処理
 * Display the character on the screen (various modes)
 * @param creature クリーチャーへの参照
 * @param tmp_mode 暫定表示モード (突然変異の有無で実際のモードに切り替える)
 * @return 死亡原因となったモンスター名が複数行に亘る場合、表示に必要な行数. それ以外を表示する場合はnullopt
 * @details
 * 最初の1行と最後の2行は空行. / The top one and bottom two lines are left blank.
 * Mode 0 = standard display with skills.
 * Mode 1 = standard display with history.
 * Mode 2 = summary of various things.
 * Mode 3 = summary of various things (part 2).
 * Mode 4 = mutations.
 * Mode 5 = ??? (コード上の定義より6で割った余りは5になりうるが元のコメントに記載なし).
 */
tl::optional<int> display_player(CreatureEntity &creature, const int tmp_mode)
{
    auto has_any_mutation = (creature.get_mutations().any() || has_good_luck(creature) || has_pervert_attraction(creature)) && display_mutations;
    // モンスター閲覧時もページ送りを許可。プレイヤー前提の値はサブ関数側で
    // 0/空フォールバックされる（ENTRY_RACE/CLASS が「なし」になるなど）。
    // ページ構成: 0=基本ステータス, 1=キャラクタ生い立ち, 2=能力詳細1,
    //            3=能力詳細2, 4=能力詳細3, 5=装備＆所持品, 6=突然変異(任意)
    auto mode = has_any_mutation ? tmp_mode % 7 : tmp_mode % 6;
    {
        TermOffsetSetter tos(0, 0);
        clear_from(0);
    }
    if (display_player_info(creature, mode)) {
        return tl::nullopt;
    }

    display_player_basic_info(creature);
    display_magic_realms(creature);
    if (CreatureClass(creature).equals(PlayerClassType::CHAOS_WARRIOR) || (creature.get_mutations().has(PlayerMutationType::CHAOS_GIFT))) {
        display_player_one_line(ENTRY_PATRON, patron_list[creature.get_patron()].name, TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_PATRON, _("なし", "None"), TERM_SLATE);
    }

    // 所属アライアンスを表示する (プレイヤー・モンスター共通)
    const auto alliance_idx = creature.get_alliance_idx();
    if (alliance_idx != AllianceType::NONE) {
        display_player_one_line(ENTRY_ALLIANCE, alliance_list.at(alliance_idx)->name, TERM_L_BLUE);
    } else {
        display_player_one_line(ENTRY_ALLIANCE, _("無所属", "None"), TERM_SLATE);
    }

    // 実際の種族と見かけの種族を表示
    const auto &actual_monrace = MonraceList::get_instance().get_monrace(creature.get_r_idx());
    display_player_one_line(ENTRY_ACTUAL_RACE, actual_monrace.name, TERM_L_GREEN);
    if (creature.get_r_idx() != creature.get_ap_r_idx()) {
        const auto &apparent_monrace = MonraceList::get_instance().get_monrace(creature.get_ap_r_idx());
        auto color = (creature.get_r_idx() == creature.get_ap_r_idx()) ? TERM_L_GREEN : TERM_YELLOW;
        display_player_one_line(ENTRY_APPARENT_RACE, apparent_monrace.name, color);
    }

    // 体構造 (人型 / 四足型 / 蛇型 等) を表示する。
    // player_birth_as_monster でモンスターを選んだ場合、人型以外になり装備可能部位が
    // 変わるため、その形状を明示する (通常のプレイヤーは常に「人型」)。
    const auto body_structure = creature.get_body_structure();
    display_player_one_line(ENTRY_BODY_STRUCTURE, body_structure_name(body_structure), body_structure_color(body_structure));

    display_phisique(creature);
    display_player_stats(creature);
    if (mode == 0) {
        display_player_middle(creature);
        display_player_various(creature);
        return tl::nullopt;
    }

    put_str(_("(キャラクターの生い立ち)", "(Character Background)"), 11, 25);
    for (auto i = 0; i < PLAYER_HISTORY_LINES; i++) {
        put_str(creature.history[i], i + 12, 10);
    }

    auto statmsg = decide_current_floor(creature);
    if (statmsg.empty()) {
        return tl::nullopt;
    }

    constexpr auto chars_per_line = 60;
    return display_wrap_around(statmsg, chars_per_line, 17, 10);
}

/*!
 * @brief プレイヤーの装備一覧をシンボルで並べる
 * Equippy chars
 * @param creature クリーチャーへの参照
 * @param y 表示するコンソールの行
 * @param x 表示するコンソールの列
 * @param mode オプション
 * @todo y = 6、x = 0、mode = 0で固定。何とかする
 */
void display_player_equippy(CreatureEntity &creature, TERM_LEN y, TERM_LEN x, BIT_FLAGS16 mode)
{
    const auto range = (mode & DP_WP) ? INVEN_WEAPON_SLOTS : INVEN_WIELDING_SLOTS;
    TERM_LEN offset = 0;
    TERM_LEN slot_count = 0;
    for (const auto i_idx : range) {
        slot_count++;

        // 体構造的に存在しない部位は列ごと詰める。特性フラグ一覧のラベル行
        // (build_equipment_column_labels) と同じ規則で並べる必要がある。
        if (!creature.should_display_equipment_slot(i_idx)) {
            continue;
        }

        const auto &item = *creature.inventory[i_idx];
        auto symbol = item.get_symbol();
        if (!equippy_chars || !item.is_valid()) {
            symbol.color = TERM_DARK;
            symbol.character = ' ';
        }

        term_putch(x + offset, y, symbol);
        offset++;
    }

    // 消した部位の分だけ右側に列が余る。メインウィンドウのサイドバーは描画前に
    // 画面クリアされないため、古いシンボルが残らないよう空白で埋めておく。
    for (auto i = offset; i < slot_count; i++) {
        term_putch(x + i, y, { TERM_DARK, ' ' });
    }
}
