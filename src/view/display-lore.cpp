/*!
 * @brief モンスターの思い出を表示する処理
 */

#include "view/display-lore.h"
#include "alliance/alliance.h"
#include "bot/bot-json-output.h"
#include "game-option/cheat-options.h"
#include "game-option/text-display-options.h"
#include "locale/english.h"
#include "locale/japanese.h"
#include "lore/lore-calculator.h"
#include "lore/lore-output-factory.h"
#include "lore/lore-util.h"
#include "lore/monster-lore.h"
#include "monster-attack/monster-attack-table.h"
#include "monster-race/race-ability-flags.h"
#include "monster-race/race-era-flags.h"
#include "monster-race/race-sex-const.h"
#include "object/tval-types.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-key.h"
#include "system/baseitem/baseitem-list.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/body-structure-policy.h"
#include "system/monrace/monrace-configs.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-populations.h"
#include "system/monrace/monrace-record.h"
#include "system/player-type-definition.h"
#include "system/terrain/terrain-definition.h"
#include "system/terrain/terrain-list.h"
#include "term/term-color-types.h"
#include "term/z-term.h"
#include "tracking/lore-tracker.h"
#include "util/bit-flags-calculator.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "view/display-symbol.h"
#include "wizard/tval-descriptions-table.h"
#include "world/world.h"
#include <cstdint>
#include <fmt/format.h>

/*!
 * @brief モンスター情報のヘッダを記述する
 * @param monrace_id モンスターの種族ID
 */
void roff_top(MonraceId monrace_id)
{
    term_erase(0, 0);
    term_gotoxy(0, 0);

    const auto &monrace = MonraceList::get_instance().get_monrace(monrace_id);
#ifdef JP
#else
    if (monrace.kind_flags.has_not(MonsterKindType::UNIQUE)) {
        term_addstr(-1, TERM_WHITE, "The ");
    }
#endif

    if (AngbandWorld::get_instance().wizard || cheat_know) {
        term_addstr(-1, TERM_WHITE, "[");
        term_addstr(-1, TERM_L_BLUE, fmt::format("{}", enum2i(monrace_id)));
        term_addstr(-1, TERM_WHITE, "] ");
    }

    term_addstr(-1, TERM_WHITE, monrace.name);

    term_addstr(-1, TERM_WHITE, " ('");
    term_add_bigch(monrace.symbol_definition);
    term_addstr(-1, TERM_WHITE, "')");

    term_addstr(-1, TERM_WHITE, "/('");
    term_add_bigch(MonraceConfigs::get_instance().get_symbol(monrace.idx));
    term_addstr(-1, TERM_WHITE, "'):");
}

/*!
 * @brief  モンスター情報の表示と共に画面を一時消去するサブルーチン /
 * Hack -- describe the given monster race at the top of the screen
 * @param creature クリーチャーへの参照
 * @param r_idx モンスターの種族ID
 * @param mode 表示オプション
 */
void screen_roff(CreatureEntity &creature, MonraceId r_idx, monster_lore_mode mode)
{
    output_bot_json_lore_snapshot(&static_cast<PlayerType &>(creature), r_idx, mode);
    msg_erase();
    term_erase(0, 1);
    const auto output = LoreOutputFactory::create_screen();
    process_monster_lore(creature, r_idx, mode, *output);
    roff_top(r_idx);
}

/*!
 * @brief モンスター情報の現在のウィンドウに表示する /
 * Hack -- describe the given monster race in the current "term" window
 * @param creature クリーチャーへの参照
 */
void display_roff(CreatureEntity &creature)
{
    for (int y = 0; y < game_term->hgt; y++) {
        term_erase(0, y);
    }

    term_gotoxy(0, 1);
    const auto &tracker = LoreTracker::get_instance();
    if (!tracker.is_tracking()) {
        return;
    }

    const auto monrace_id = tracker.get_trackee();
    const auto output = LoreOutputFactory::create_screen();
    process_monster_lore(creature, monrace_id, MONSTER_LORE_NORMAL, *output);
    roff_top(monrace_id);
}

/*!
 * @brief モンスター詳細情報を自動スポイラー向けに出力する /
 * Hack -- output description of the given monster race
 * @param r_idx モンスターの種族ID
 * @param output 思い出の文章の出力先
 */
void output_monster_spoiler(MonraceId r_idx, LoreOutputBase &output)
{
    PlayerType dummy;

    dummy.set_level(1);
    dummy.set_max_plv(1);
    process_monster_lore(dummy, r_idx, MONSTER_LORE_DEBUG, output);
}

static void display_killed(lore_type *lore_ptr)
{
#ifdef JP
    lore_ptr->output.write(fmt::format("このモンスターはあなたの先祖を {} 人葬っている", lore_ptr->monrace->get_killed_player_count()));
#else
    const auto present_perfect_tense = lore_ptr->monrace->get_killed_player_count() == 1 ? "has" : "have";
    lore_ptr->output.write(fmt::format("{} of your ancestors {} been killed by this creature, ", lore_ptr->monrace->get_killed_player_count(), present_perfect_tense));
#endif
    if (lore_ptr->monrace->get_witnessed_kills_this_game()) {
        lore_ptr->output.write(fmt::format(_("が、あなたはこのモンスターを少なくとも {} 体は倒している。", "and you have exterminated at least {} of the creatures.  "), lore_ptr->monrace->get_witnessed_kills_this_game()));
    } else if (lore_ptr->monrace->get_kills_all_games()) {
        lore_ptr->output.write(fmt::format(_("が、あなたの先祖はこのモンスターを少なくとも {} 体は倒している。", "and your ancestors have exterminated at least {} of the creatures.  "), lore_ptr->monrace->get_kills_all_games()));
    } else {
        lore_ptr->output.write(fmt::format(_("が、まだ{}を倒したことはない。", "and {} is not ever known to have been defeated.  "), Who::who(lore_ptr->msex)));
    }
}

static void display_no_killed(lore_type *lore_ptr)
{
    if (lore_ptr->monrace->get_witnessed_kills_this_game()) {
        lore_ptr->output.write(fmt::format(_("あなたはこのモンスターを少なくとも {} 体は殺している。", "You have killed at least {} of these creatures.  "), lore_ptr->monrace->get_witnessed_kills_this_game()));
    } else if (lore_ptr->monrace->get_kills_all_games()) {
        lore_ptr->output.write(fmt::format(_("あなたの先祖はこのモンスターを少なくとも {} 体は殺している。", "Your ancestors have killed at least {} of these creatures.  "), lore_ptr->monrace->get_kills_all_games()));
    } else {
        lore_ptr->output.write(_("このモンスターを倒したことはない。", "No battles to the death are recalled.  "));
    }
}

/*!
 * @brief 生存数制限のあるモンスターの最大生存数を表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 * @details
 * 一度も倒したことのないモンスターの情報は不明。
 */
static void display_number_of_nazguls(lore_type *lore_ptr)
{
    if (lore_ptr->mode != MONSTER_LORE_DEBUG && lore_ptr->monrace->get_kills_all_games() == 0) {
        return;
    }
    if (!lore_ptr->monrace->population_flags.has(MonsterPopulationType::NAZGUL)) {
        return;
    }

    const auto remain = MonracePopulations::get_instance().get_population(lore_ptr->monrace_id).get_max_number();
    const auto killed = lore_ptr->monrace->get_kills_this_game();
    if (remain == 0) {
        const auto whom = Who::whom(lore_ptr->msex, (killed > 1));
        lore_ptr->output.write(fmt::format(_("{1}はかつて {0} 体存在した。", "You already killed all {0} of {1}.  "), killed, whom));
    } else {
        const auto whom = Who::whom(lore_ptr->msex, (remain + killed > 1));
#ifdef JP
        lore_ptr->output.write(fmt::format("{}はまだ {} 体生きている。", whom, remain));
#else
        std::string be((remain > 1) ? "are" : "is");
        lore_ptr->output.write(fmt::format("{} of {} {} still alive.  ", remain, whom, be));
#endif
    }
}

void display_kill_numbers(lore_type *lore_ptr)
{
    if ((lore_ptr->mode & 0x02) != 0) {
        return;
    }

    const auto kill_unique_description = lore_ptr->build_kill_unique_description();
    if (kill_unique_description) {
        for (const auto &[text, color] : *kill_unique_description) {
            lore_ptr->output.write(color, text);
        }
        return;
    }

    if (lore_ptr->monrace->get_killed_player_count() == 0) {
        display_no_killed(lore_ptr);
    } else {
        display_killed(lore_ptr);
    }

    display_number_of_nazguls(lore_ptr);

    lore_ptr->output.write("\n");
}

void display_where_to_appear_summary(lore_type *lore_ptr)
{
    if (lore_ptr->monrace->level == 0) {
        lore_ptr->output.write(_("出現:町 ", "live:town "));
        lore_ptr->old = true;
    } else if (lore_ptr->monrace->get_kills_all_games() || lore_ptr->know_everything) {
        const auto &max_level = lore_ptr->monrace->max_level;
        if (depth_in_feet) {
            if (max_level) {
                lore_ptr->output.write(fmt::format(_("出現:{}-{} フィート ", "depth:{}-{} ft "), lore_ptr->monrace->level * 50, *max_level * 50));
            } else {
                lore_ptr->output.write(fmt::format(_("出現:{} フィート ", "depth:{} ft "), lore_ptr->monrace->level * 50));
            }
        } else {
            if (max_level) {
                lore_ptr->output.write(fmt::format(_("出現:{}-{}階 ", "depth:{}-{} F "), lore_ptr->monrace->level, *max_level));
            } else {
                lore_ptr->output.write(fmt::format(_("出現:{}階 ", "depth:{} F "), lore_ptr->monrace->level));
            }
        }
    }
}

/*!
 * @brief どこに出没するかを表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 * @return たぬきならFALSE、それ以外はTRUE
 */
bool display_where_to_appear(lore_type *lore_ptr)
{
    lore_ptr->old = false;
    if (lore_ptr->monrace->level == 0) {
        lore_ptr->output.write(fmt::format(_("{}は町に住み", "{} lives in the town"), str_upcase_first(Who::who(lore_ptr->msex))));
        lore_ptr->old = true;
    } else if (lore_ptr->monrace->get_kills_all_games() || lore_ptr->know_everything) {
        const auto &max_level = lore_ptr->monrace->max_level;
        const auto who = str_upcase_first(Who::who(lore_ptr->msex));
        if (depth_in_feet) {
            if (max_level) {
                lore_ptr->output.write(fmt::format(_("{}は通常地下 {} フィートから {} フィートの間で出現し", "{} is normally found at depths of {} to {} feet"), who, lore_ptr->monrace->level * 50, *max_level * 50));
            } else {
                lore_ptr->output.write(fmt::format(_("{}は通常地下 {} フィートで出現し", "{} is normally found at depths of {} feet"), who, lore_ptr->monrace->level * 50));
            }
        } else {
            if (max_level) {
                lore_ptr->output.write(fmt::format(_("{}は通常地下 {} 階から {} 階の間で出現し", "{} is normally found on dungeon levels {} to {}"), who, lore_ptr->monrace->level, *max_level));
            } else {
                lore_ptr->output.write(fmt::format(_("{}は通常地下 {} 階で出現し", "{} is normally found on dungeon level {}"), who, lore_ptr->monrace->level));
            }
        }

        lore_ptr->old = true;
    }

    if (lore_ptr->monrace_id == MonraceId::CHAMELEON) {
        lore_ptr->output.write(_("、他のモンスターに化ける。", "and can take the shape of other monster."));
        return false;
    }

    if (lore_ptr->old) {
        lore_ptr->output.write(_("、", ", and "));
    } else {
        lore_ptr->output.write(fmt::format(_("{}は", "{} "), str_upcase_first(Who::who(lore_ptr->msex))));
        lore_ptr->old = true;
    }

    return true;
}

void display_monster_speed_summary(lore_type *lore_ptr)
{
    const int speed = lore_ptr->speed - STANDARD_SPEED;
    const auto speed_color = lore_ptr->get_speed_color();

    lore_ptr->output.write(speed_color, fmt::format(_("速度:{:+} ", "speed:{:+} "), speed));
}

void display_monster_move(lore_type *lore_ptr)
{
    for (const auto &[text, color] : lore_ptr->build_speed_description()) {
        lore_ptr->output.write(color, text);
    }
}

void display_monster_never_move(lore_type *lore_ptr)
{
    if (lore_ptr->behavior_flags.has_not(MonsterBehaviorType::NEVER_MOVE)) {
        return;
    }

    if (lore_ptr->old) {
        lore_ptr->output.write(_("、しかし", ", but "));
    } else {
        lore_ptr->output.write(fmt::format(_("{}は", "{} "), str_upcase_first(Who::who(lore_ptr->msex))));
        lore_ptr->old = true;
    }

    lore_ptr->output.write(_("侵入者を追跡しない", "does not deign to chase intruders"));
}

void display_monster_exp_summary(lore_type *lore_ptr)
{
    if ((lore_ptr->monrace->get_kills_all_games() == 0) && !lore_ptr->know_everything) {
        lore_ptr->output.write(_("経験:??? ", "Exp:??? "));
        return;
    }
    lore_ptr->output.write(fmt::format(_("経験:{} ", "Exp:{} "), lore_ptr->monrace->mexp));
}

void display_monster_kills_summary(lore_type *lore_ptr)
{
    if (lore_ptr->kind_flags.has(MonsterKindType::UNIQUE)) {
        if (lore_ptr->monrace->get_witnessed_kills_this_game() == 0) {
            lore_ptr->output.write(TERM_L_GREEN, _("生存 ", "alive "));
            return;
        }

        lore_ptr->output.write(TERM_RED, _("死亡 ", "dead "));
        return;
    }

    lore_ptr->output.write(fmt::format(_("殺:{} ", "kill:{} "), lore_ptr->monrace->get_witnessed_kills_this_game()));

    if (!lore_ptr->monrace->population_flags.has(MonsterPopulationType::NAZGUL)) {
        return;
    }
    const auto remain = MonracePopulations::get_instance().get_population(lore_ptr->monrace_id).get_max_number();
    lore_ptr->output.write(fmt::format(_("残:{} ", "remain:{} "), remain));
}

void display_monster_kind_tags(lore_type *lore_ptr)
{
    if (lore_ptr->kind_flags.has(MonsterKindType::UNIQUE)) {
        lore_ptr->output.write(_("[ユニーク]", "[UNIQ]"));
    }

    switch (lore_ptr->msex) {
    case MonsterSex::MALE:
        lore_ptr->output.write(_("[男性]", "[male]"));
        break;
    case MonsterSex::FEMALE:
        lore_ptr->output.write(_("[女性]", "[female]"));
        break;
    case MonsterSex::NONE:
    case MonsterSex::MAX:
        break;
    }

    if (lore_ptr->misc_flags.has(MonsterMiscType::ELDRITCH_HORROR)) {
        lore_ptr->output.write(TERM_VIOLET, _("[狂気]", "[sanity-blasting]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ANIMAL)) {
        lore_ptr->output.write(TERM_L_GREEN, _("[自然界]", "[natural]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::EVIL)) {
        lore_ptr->output.write(TERM_L_DARK, _("[邪悪]", "[evil]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GOOD)) {
        lore_ptr->output.write(TERM_YELLOW, _("[善良]", "[good]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::UNDEAD)) {
        lore_ptr->output.write(TERM_VIOLET, _("[アンデッド]", "[undead]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::AMBERITE)) {
        lore_ptr->output.write(TERM_VIOLET, _("[アンバー]", "[Amberite]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DRAGON)) {
        lore_ptr->output.write(TERM_ORANGE, _("[ドラゴン]", "[dragon]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DEMON)) {
        lore_ptr->output.write(TERM_VIOLET, _("[デーモン]", "[demon]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GIANT)) {
        lore_ptr->output.write(TERM_L_UMBER, _("[巨人]", "[giant]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::TROLL)) {
        lore_ptr->output.write(TERM_BLUE, _("[トロル]", "[troll]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ORC)) {
        lore_ptr->output.write(TERM_UMBER, _("[オーク]", "[orc]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HUMAN)) {
        lore_ptr->output.write(TERM_L_WHITE, _("[人間]", "[human]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::QUANTUM)) {
        lore_ptr->output.write(TERM_VIOLET, _("[量子生物]", "[quantum]"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ANGEL)) {
        lore_ptr->output.write(TERM_YELLOW, _("[天使]", "[angel]"));
    }

    // [モンスター体構造] 体構造タグ (HUMANOID は既定なので記載省略)
    // 呼称・表示色は c コマンドのステータス表示と共用する (body-structure-policy.h)。
    const auto body_structure = lore_ptr->monrace->body_structure;
    if ((body_structure != BodyStructureType::HUMANOID) && (body_structure != BodyStructureType::MAX)) {
        lore_ptr->output.write(body_structure_color(body_structure), fmt::format("[{}]", body_structure_name(body_structure)));
    }

    // [文明水準] NONE (文明に属さない存在) は既定なので記載省略。
    const auto civilization = lore_ptr->monrace->civilization;
    if ((civilization != CivilizationLevel::NONE) && (civilization != CivilizationLevel::MAX)) {
        lore_ptr->output.write(TERM_L_UMBER, fmt::format(_("[{}文明]", "[{} Age]"), civilization_level_name(civilization)));
    }

    lore_ptr->output.write("\n");
}

void display_monster_kind(lore_type *lore_ptr)
{
    if (lore_ptr->kind_flags.has(MonsterKindType::PAPER)) {
        lore_ptr->output.write(TERM_WHITE, _("紙で出来た", " made of paper"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::WOODEN)) {
        lore_ptr->output.write(TERM_UMBER, _("木で出来た", " made of wood"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::IRON)) {
        lore_ptr->output.write(TERM_SLATE, _("鉄で出来た", " made of iron"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::COPPER)) {
        lore_ptr->output.write(TERM_ORANGE, _("銅で出来た", " made of copper"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::STONE)) {
        lore_ptr->output.write(TERM_L_WHITE, _("石で出来た", " made of stone"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SILVER)) {
        lore_ptr->output.write(TERM_WHITE, _("銀で出来た", " made of silver"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GOLD)) {
        lore_ptr->output.write(TERM_YELLOW, _("金で出来た", " made of gold"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::MITHRIL)) {
        lore_ptr->output.write(TERM_L_BLUE, _("ミスリルで出来た", " made of mithril"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ADAMANTITE)) {
        lore_ptr->output.write(TERM_L_DARK, _("アダマンタイトで出来た", " made of adamantite"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::FECES)) {
        lore_ptr->output.write(TERM_UMBER, _("糞で出来た", " made of feces"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::FLESH)) {
        lore_ptr->output.write(TERM_L_RED, _("肉で出来た", " made of flesh"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DARKSTEEL)) {
        lore_ptr->output.write(TERM_L_DARK, _("ダークスティールで出来た", " made of darksteel"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::WARPSTONE)) {
        lore_ptr->output.write(TERM_VIOLET, _("ワープストーンで出来た", " made of warpstone"));
    }

    bool has_specific_kind = false;

    if (lore_ptr->kind_flags.has(MonsterKindType::ELDRAZI)) {
        lore_ptr->output.write(TERM_WHITE, _("エルドラージ", " eldrazi"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ELF)) {
        lore_ptr->output.write(TERM_GREEN, _("エルフ", " elf"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DWARF)) {
        lore_ptr->output.write(TERM_ORANGE, _("ドワーフ", " dwarf"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HOBBIT)) {
        lore_ptr->output.write(TERM_WHITE, _("ホビット", " hobbit"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::QUYLTHLUG)) {
        lore_ptr->output.write(TERM_RED, _("クイルスルグ", " quylthlug"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SPIDER)) {
        lore_ptr->output.write(TERM_SLATE, _("蜘蛛", " spider"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DRAGON)) {
        lore_ptr->output.write(TERM_ORANGE, _("ドラゴン", " dragon"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DEMON)) {
        lore_ptr->output.write(TERM_VIOLET, _("デーモン", " demon"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GIANT)) {
        lore_ptr->output.write(TERM_L_UMBER, _("巨人", " giant"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::TROLL)) {
        lore_ptr->output.write(TERM_BLUE, _("トロル", " troll"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ORC)) {
        lore_ptr->output.write(TERM_UMBER, _("オーク", " orc"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HUMAN)) {
        lore_ptr->output.write(TERM_L_WHITE, _("人間", " human"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::QUANTUM)) {
        lore_ptr->output.write(TERM_VIOLET, _("量子生物", " quantum creature"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ANGEL)) {
        lore_ptr->output.write(TERM_YELLOW, _("天使", " angel"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::TANK)) {
        lore_ptr->output.write(TERM_SLATE, _("戦車", " tank"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ELEMENTAL)) {
        lore_ptr->output.write(TERM_ORANGE, _("エレメンタル", " elemental"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GOLEM)) {
        lore_ptr->output.write(TERM_ORANGE, _("ゴーレム", " golem"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::PUYO)) {
        lore_ptr->output.write(TERM_WHITE, _("ぷよ", " puyo"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::INSECT)) {
        lore_ptr->output.write(TERM_UMBER, _("昆虫", " insect"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ROBOT)) {
        lore_ptr->output.write(TERM_SLATE, _("ロボット", " robot"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::YAZYU)) {
        lore_ptr->output.write(TERM_SLATE, _("野獣先輩", " Beast Senior"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DOG)) {
        lore_ptr->output.write(TERM_SLATE, _("犬", " dog"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::CAT)) {
        lore_ptr->output.write(TERM_SLATE, _("猫", " cat"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::RABBIT)) {
        lore_ptr->output.write(TERM_SLATE, _("兎", " rabbit"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::PEASANT)) {
        lore_ptr->output.write(TERM_UMBER, _("農民", " peasant"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::RABBLE)) {
        lore_ptr->output.write(TERM_L_DARK, _("賤民", " rabble"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::NOBLE)) {
        lore_ptr->output.write(TERM_VIOLET, _("貴族", " noble"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::BEAST)) {
        lore_ptr->output.write(TERM_ORANGE, _("ビースト", " beast"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::LEECH)) {
        lore_ptr->output.write(TERM_L_RED, _("ヒル", " leech"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::JELLYFISH)) {
        lore_ptr->output.write(TERM_L_BLUE, _("クラゲ", " jellyfish"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::CITIZEN)) {
        lore_ptr->output.write(TERM_L_GREEN, _("市民", " citizen"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::TREEFOLK)) {
        lore_ptr->output.write(TERM_UMBER, _("ツリーフォーク", " treefolk"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::VIRUS)) {
        lore_ptr->output.write(TERM_L_GREEN, _("ウイルス", " virus"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SPHINX)) {
        lore_ptr->output.write(TERM_YELLOW, _("スフィンクス", " sphinx"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SCORPION)) {
        lore_ptr->output.write(TERM_L_UMBER, _("蜥", " scorpion"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::MINDCRAFTER)) {
        lore_ptr->output.write(TERM_VIOLET, _("超能力者", " mindcrafter"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::TANUKI)) {
        lore_ptr->output.write(TERM_L_UMBER, _("狸", " tanuki"));
        has_specific_kind = true;
    }
    if (lore_ptr->kind_flags.has(MonsterKindType::CHAMELEON)) {
        lore_ptr->output.write(TERM_L_GREEN, _("カメレオン", " chameleon"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::APE)) {
        lore_ptr->output.write(TERM_SLATE, _("類人猿", " ape"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HORSE)) {
        lore_ptr->output.write(TERM_UMBER, _("馬", " horse"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DEER)) {
        lore_ptr->output.write(TERM_L_UMBER, _("鹿", " deer"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ELEPHANT)) {
        lore_ptr->output.write(TERM_SLATE, _("象", " elephant"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::LIZARD)) {
        lore_ptr->output.write(TERM_GREEN, _("トカゲ", " lizard"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::AVATAR)) {
        lore_ptr->output.write(TERM_VIOLET, _("アヴァター", " avatar"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::NIGHTSHADE)) {
        lore_ptr->output.write(TERM_L_DARK, _("ナイトシェード", " nightshade"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HIPPO)) {
        lore_ptr->output.write(TERM_SLATE, _("カバ", " hippo"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::BAT)) {
        lore_ptr->output.write(TERM_L_DARK, _("コウモリ", " bat"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::PLANESWALKER)) {
        lore_ptr->output.write(TERM_VIOLET, _("プレインズウォーカー", " planeswalker"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::BOAR)) {
        lore_ptr->output.write(TERM_UMBER, _("猪", " boar"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ARCHER)) {
        lore_ptr->output.write(TERM_BLUE, _("アーチャー", " archer"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GUNNER)) {
        lore_ptr->output.write(TERM_L_DARK, _("ガンナー", " gunner"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SMITH)) {
        lore_ptr->output.write(TERM_ORANGE, _("鍍冶師", " smith"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::WHEEL)) {
        lore_ptr->output.write(TERM_SLATE, _("車輪", " wheel"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GREAT_OLD_ONE)) {
        lore_ptr->output.write(TERM_VIOLET, _("旧支配者", " Great Old One"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::FROG)) {
        lore_ptr->output.write(TERM_GREEN, _("カエル", " frog"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::BEHOLDER)) {
        lore_ptr->output.write(TERM_VIOLET, _("ビホルダー", " beholder"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::YEEK)) {
        lore_ptr->output.write(TERM_YELLOW, _("イーク", " yeek"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::AQUATIC_MAMMAL)) {
        lore_ptr->output.write(TERM_L_BLUE, _("水棲哺乳類", " aquatic mammal"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::FISH)) {
        lore_ptr->output.write(TERM_BLUE, _("魚類", " fish"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::BIRD)) {
        lore_ptr->output.write(TERM_L_UMBER, _("鳥", " bird"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::WALL)) {
        lore_ptr->output.write(TERM_L_DARK, _("壁", " wall"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::PLANT)) {
        lore_ptr->output.write(TERM_L_GREEN, _("植物", " plant"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::FUNGUS)) {
        lore_ptr->output.write(TERM_YELLOW, _("菌類", " fungus"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::TURTLE)) {
        lore_ptr->output.write(TERM_L_BLUE, _("亀", " turtle"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SNAKE)) {
        lore_ptr->output.write(TERM_L_GREEN, _("蛇", " snake"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::FAIRY)) {
        lore_ptr->output.write(TERM_VIOLET, _("妖精", " fairy"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::VAMPIRE)) {
        lore_ptr->output.write(TERM_L_DARK, _("吸血鬼", " vampire"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::BEAR)) {
        lore_ptr->output.write(TERM_UMBER, _("熊", " bear"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::VORTEX)) {
        lore_ptr->output.write(TERM_L_BLUE, _("ボルテックス", " vortex"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::OOZE)) {
        lore_ptr->output.write(TERM_SLATE, _("ウーズ", " ooze"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DINOSAUR)) {
        lore_ptr->output.write(TERM_UMBER, _("恐竜", " dinosaur"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::LICH)) {
        lore_ptr->output.write(TERM_L_DARK, _("リッチ", " lich"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GHOST)) {
        lore_ptr->output.write(TERM_WHITE, _("幽霊", " ghost"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::BERSERK)) {
        lore_ptr->output.write(TERM_RED, _("狂戦士", " berserk"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::EXPLOSIVE)) {
        lore_ptr->output.write(TERM_ORANGE, _("爆発物", " explosive"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::RAT)) {
        lore_ptr->output.write(TERM_L_UMBER, _("ネズミ", " rat"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::MINOTAUR)) {
        lore_ptr->output.write(TERM_UMBER, _("ミノタウロス", " minotaur"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SKAVEN)) {
        lore_ptr->output.write(TERM_L_RED, _("スケイヴン", " skaven"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::KOBOLD)) {
        lore_ptr->output.write(TERM_ORANGE, _("コボルド", " kobold"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::OGRE)) {
        lore_ptr->output.write(TERM_RED, _("オーガ", " ogre"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::BOVINE)) {
        lore_ptr->output.write(TERM_L_UMBER, _("牛", " bovine"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::MERFOLK)) {
        lore_ptr->output.write(TERM_L_BLUE, _("マーフォーク", " merfolk"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SHARK)) {
        lore_ptr->output.write(TERM_L_BLUE, _("サメ", " shark"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::MESUGAKI)) {
        lore_ptr->output.write(TERM_YELLOW, _("メスガキ", " mesugaki"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SAIYAN)) {
        lore_ptr->output.write(TERM_L_RED, _("サイヤ人", " saiyan"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HYDRA)) {
        lore_ptr->output.write(TERM_L_GREEN, _("ヒドラ", " hydra"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SHIP)) {
        lore_ptr->output.write(TERM_UMBER, _("船舶", " ship"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SLUG)) {
        lore_ptr->output.write(TERM_L_UMBER, _("ナメクジ", " slug"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::EYE)) {
        lore_ptr->output.write(TERM_L_BLUE, _("目", " eye"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ALIEN)) {
        lore_ptr->output.write(TERM_L_GREEN, _("異星人", " alien"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GRANDMA)) {
        lore_ptr->output.write(TERM_L_UMBER, _("ババア", " grandma"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::FUNGAS)) {
        lore_ptr->output.write(TERM_L_GREEN, _("菌類", " fungus"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::MIMIC)) {
        lore_ptr->output.write(TERM_YELLOW, _("ミミック", " mimic"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::IXITXACHITL)) {
        lore_ptr->output.write(TERM_L_BLUE, _("イクシツザチトル", " ixitxachitl"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::NAGA)) {
        lore_ptr->output.write(TERM_ORANGE, _("ナーガ", " naga"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::PERVERT)) {
        lore_ptr->output.write(TERM_VIOLET, _("変質者", " pervert"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::DEEPONE)) {
        lore_ptr->output.write(TERM_L_BLUE, _("深きもの", " deep one"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::PHYREXIAN)) {
        lore_ptr->output.write(TERM_L_DARK, _("ファイレクシア人", " phyrexian"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HORROR)) {
        lore_ptr->output.write(TERM_RED, _("ホラー", " horror"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::WORM)) {
        lore_ptr->output.write(TERM_YELLOW, _("ワーム", " worm"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::OCTOPUS)) {
        lore_ptr->output.write(TERM_BLUE, _("タコ", " octopus"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SQUID)) {
        lore_ptr->output.write(TERM_L_BLUE, _("イカ", " squid"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::FACE)) {
        lore_ptr->output.write(TERM_L_RED, _("顔面", " face"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HAND)) {
        lore_ptr->output.write(TERM_L_WHITE, _("手", " hand"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::MINDFLAYER)) {
        lore_ptr->output.write(TERM_VIOLET, _("マインドフレア", " mindflayer"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::NIBELUNG)) {
        lore_ptr->output.write(TERM_YELLOW, _("ニーベルング", " nibelung"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GNOME)) {
        lore_ptr->output.write(TERM_L_GREEN, _("ノーム", " gnome"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::KRAKEN)) {
        lore_ptr->output.write(TERM_L_DARK, _("クラーケン", " kraken"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HARPY)) {
        lore_ptr->output.write(TERM_L_UMBER, _("ハーピー", " harpy"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ALARM)) {
        lore_ptr->output.write(TERM_L_RED, _("警報機", " alarm"));
        has_specific_kind = true;
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::WEREWOLF)) {
        lore_ptr->output.write(TERM_L_DARK, _("人狼", " werewolf"));
        has_specific_kind = true;
    }

    // フォールバック処理：特定の種族が見つからない場合は「モンスター」と表示
    if (!has_specific_kind) {
        lore_ptr->output.write(_("モンスター", " creature"));
    }
}

void display_monster_alignment(lore_type *lore_ptr)
{
    if (lore_ptr->era_flags.has(MonsterEraType::PREHISTORIC)) {
        lore_ptr->output.write(TERM_L_UMBER, _("先史時代級の", " prehistoric-era"));
    }

    if (lore_ptr->era_flags.has(MonsterEraType::ANCIENT)) {
        lore_ptr->output.write(TERM_YELLOW, _("古代級の", " ancient-era"));
    }

    if (lore_ptr->era_flags.has(MonsterEraType::MEDIEVAL)) {
        lore_ptr->output.write(TERM_L_BLUE, _("中世級の", " medieval-era"));
    }

    if (lore_ptr->era_flags.has(MonsterEraType::EARLY_MODERN)) {
        lore_ptr->output.write(TERM_L_GREEN, _("近代級の", " early-modern-era"));
    }

    if (lore_ptr->era_flags.has(MonsterEraType::MODERN)) {
        lore_ptr->output.write(TERM_L_WHITE, _("現代級の", " modern-era"));
    }

    if (lore_ptr->era_flags.has(MonsterEraType::INFORMATION_AGE)) {
        lore_ptr->output.write(TERM_L_BLUE, _("情報化時代級の", " information-age"));
    }

    if (lore_ptr->era_flags.has(MonsterEraType::NANOTECH)) {
        lore_ptr->output.write(TERM_VIOLET, _("ナノテク級の", " nanotech-era"));
    }

    /* TODO 再定義
    if (lore_ptr->msex == monster_sex::MSEX_MALE && lore_ptr->msex == monster_sex::MSEX_FEMALE) {
        lore_ptr->output.write(TERM_VIOLET, _("両性具有であり", " hermaphroditic"));
    }
    */
    if (lore_ptr->kind_flags.has(MonsterKindType::MONKEY_SPACE)) {
        lore_ptr->output.write(TERM_L_UMBER, _("猿空間に属する", " belonging to monkey space"));
    }

    if (lore_ptr->misc_flags.has(MonsterMiscType::ELDRITCH_HORROR)) {
        lore_ptr->output.write(TERM_VIOLET, _("狂気を誘う", " sanity-blasting"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::NASTY)) {
        lore_ptr->output.write(TERM_L_DARK, _("クッソ汚い", " nasty"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::JOKE)) {
        lore_ptr->output.write(TERM_L_DARK, _("ふざけた", " jokeful"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ANIMAL)) {
        lore_ptr->output.write(TERM_L_GREEN, _("自然界の", " natural"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::EVIL)) {
        lore_ptr->output.write(TERM_L_DARK, _("邪悪なる", " evil"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::GOOD)) {
        lore_ptr->output.write(TERM_YELLOW, _("善良な", " good"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::WARRIOR)) {
        lore_ptr->output.write(TERM_ORANGE, _("戦士の", " warrior"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SOLDIER)) {
        lore_ptr->output.write(TERM_L_BLUE, _("兵士の", " soldier"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::ROGUE)) {
        lore_ptr->output.write(TERM_L_DARK, _("盗賊の", " rogue"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::PRIEST)) {
        lore_ptr->output.write(TERM_WHITE, _("プリーストの", " priest"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::MAGE)) {

        lore_ptr->output.write(TERM_RED, _("メイジの", " mage"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::PALADIN)) {
        lore_ptr->output.write(TERM_YELLOW, _("パラディンの", " paladin"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::RANGER)) {
        lore_ptr->output.write(TERM_GREEN, _("レンジャーの", " ranger"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SAMURAI)) {
        lore_ptr->output.write(TERM_RED, _("サムライの", " ranger"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::NINJA)) {
        lore_ptr->output.write(TERM_L_DARK, _("ニンジャの", " ninja"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::KARATEKA)) {
        lore_ptr->output.write(TERM_ORANGE, _("カラテカの", " karateka"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::YAKUZA)) {
        lore_ptr->output.write(TERM_L_DARK, _("ヤクザな", " yakuza"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::SUMOU_WRESTLER)) {
        lore_ptr->output.write(TERM_YELLOW, _("スモトリの", " sumou wrestler"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::UNDEAD)) {
        lore_ptr->output.write(TERM_VIOLET, _("アンデッドの", " undead"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::AMBERITE)) {
        lore_ptr->output.write(TERM_VIOLET, _("アンバーの王族の", " Amberite"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::CHOASIAN)) {
        lore_ptr->output.write(TERM_L_RED, _("混沌の王族の", " Chaosian"));
    }

    if (lore_ptr->kind_flags.has(MonsterKindType::HENTAI)) {
        lore_ptr->output.write(TERM_L_RED, _("それなんてエロゲな", " comming from HENTAI world"));
    }
}

/*!
 * @brief モンスターの経験値の思い出を表示する
 * @param creature クリーチャーへの参照
 * @param lore_ptr モンスターの思い出の情報へのポインター
 */
void display_monster_exp(CreatureEntity &creature, lore_type *lore_ptr)
{
#ifdef JP
    lore_ptr->output.write("を倒すことは");
#endif

    if (lore_ptr->monrace->plus_collapse) {
#ifdef JP
        lore_ptr->output.write(fmt::format("時空崩壊度に {}{}.{:06}% の変動を与え、", lore_ptr->monrace->plus_collapse > 0 ? "+" : "-", std::abs(lore_ptr->monrace->plus_collapse / 1000000), std::abs(lore_ptr->monrace->plus_collapse % 1000000)));
#else
        lore_ptr->output.write(fmt::format(" gives {}{}.{:06}% collapse degree to world and ", lore_ptr->monrace->plus_collapse > 0 ? "+" : "-", std::abs(lore_ptr->monrace->plus_collapse / 1000000), std::abs(lore_ptr->monrace->plus_collapse % 1000000)));

#endif
    }

    int64_t base_exp = lore_ptr->monrace->mexp * lore_ptr->monrace->level * 3 / 2;
    int64_t player_factor = (int64_t)creature.get_max_plv() + 2;

    int64_t exp_integer = base_exp / player_factor;
    int64_t exp_decimal = ((base_exp % player_factor * 1000 / player_factor) + 5) / 10;

#ifdef JP
    lore_ptr->output.write(fmt::format(" {} レベルのキャラクタにとって 約{}.{:02} ポイントの経験となる。", creature.get_level(), exp_integer, exp_decimal));
#else
    lore_ptr->output.write(fmt::format(" is worth about {}.{:02} point{}", exp_integer, exp_decimal, ((exp_integer == 1) && (exp_decimal == 0)) ? "" : "s"));

    concptr ordinal;
    switch (creature.get_level() % 10) {
    case 1:
        ordinal = "st";
        break;
    case 2:
        ordinal = "nd";
        break;
    case 3:
        ordinal = "rd";
        break;
    default:
        ordinal = "th";
        break;
    }

    concptr vowel;
    switch (creature.get_level()) {
    case 8:
    case 11:
    case 18:
        vowel = "n";
        break;
    default:
        vowel = "";
        break;
    }

    lore_ptr->output.write(fmt::format(" for a{} {}{} level character.  ", vowel, creature.get_level(), ordinal));
#endif
}

void set_monster_aura_summary(lore_type *lore_ptr)
{
    auto has_fire_aura = lore_ptr->aura_flags.has(MonsterAuraType::FIRE);
    auto has_cold_aura = lore_ptr->aura_flags.has(MonsterAuraType::COLD);
    auto has_elec_aura = lore_ptr->aura_flags.has(MonsterAuraType::ELEC);
    auto has_dirt_aura = lore_ptr->aura_flags.has(MonsterAuraType::DIRT);

    if (has_fire_aura || has_elec_aura || has_cold_aura || has_dirt_aura) {
        lore_ptr->lore_msgs.emplace_back(_("オーラ:", "aura:"), TERM_WHITE);
    }
    if (has_fire_aura) {
        lore_ptr->lore_msgs.emplace_back(_("炎", "fire"), TERM_RED);
    }
    if (has_cold_aura) {
        lore_ptr->lore_msgs.emplace_back(_("氷", "cold"), TERM_BLUE);
    }
    if (has_elec_aura) {
        lore_ptr->lore_msgs.emplace_back(_("電", "elec"), TERM_L_BLUE);
    }
    if (has_dirt_aura) {
        lore_ptr->lore_msgs.emplace_back(_("糞", "filth"), TERM_L_DARK);
    }
    if (has_fire_aura || has_elec_aura || has_cold_aura || has_dirt_aura) {
        lore_ptr->lore_msgs.emplace_back(" | ", TERM_WHITE);
    }
}

void display_monster_aura(lore_type *lore_ptr)
{
    auto has_fire_aura = lore_ptr->aura_flags.has(MonsterAuraType::FIRE);
    auto has_elec_aura = lore_ptr->aura_flags.has(MonsterAuraType::ELEC);
    auto has_cold_aura = lore_ptr->aura_flags.has(MonsterAuraType::COLD);
    if (has_fire_aura && has_elec_aura && has_cold_aura) {
        lore_ptr->output.write(
            TERM_VIOLET, fmt::format(_("{}は炎と氷とスパークに包まれている。", "{} is surrounded by flames, ice and electricity.  "), str_upcase_first(Who::who(lore_ptr->msex))));
    } else if (has_fire_aura && has_elec_aura) {
        lore_ptr->output.write(TERM_L_RED, fmt::format(_("{}は炎とスパークに包まれている。", "{} is surrounded by flames and electricity.  "), str_upcase_first(Who::who(lore_ptr->msex))));
    } else if (has_fire_aura && has_cold_aura) {
        lore_ptr->output.write(TERM_BLUE, fmt::format(_("{}は炎と氷に包まれている。", "{} is surrounded by flames and ice.  "), str_upcase_first(Who::who(lore_ptr->msex))));
    } else if (has_cold_aura && has_elec_aura) {
        lore_ptr->output.write(TERM_L_GREEN, fmt::format(_("{}は氷とスパークに包まれている。", "{} is surrounded by ice and electricity.  "), str_upcase_first(Who::who(lore_ptr->msex))));
    } else if (has_fire_aura) {
        lore_ptr->output.write(TERM_RED, fmt::format(_("{}は炎に包まれている。", "{} is surrounded by flames.  "), str_upcase_first(Who::who(lore_ptr->msex))));
    } else if (has_cold_aura) {
        lore_ptr->output.write(TERM_BLUE, fmt::format(_("{}は氷に包まれている。", "{} is surrounded by ice.  "), str_upcase_first(Who::who(lore_ptr->msex))));
    } else if (has_elec_aura) {
        lore_ptr->output.write(TERM_L_BLUE, fmt::format(_("{}はスパークに包まれている。", "{} is surrounded by electricity.  "), str_upcase_first(Who::who(lore_ptr->msex))));
    }

    if (lore_ptr->aura_flags.has(MonsterAuraType::DIRT)) {
        lore_ptr->output.write(TERM_L_DARK, fmt::format(_("{}は汚物にまみれている。", "{} is covered with filth.  "), str_upcase_first(Who::who(lore_ptr->msex))));
    }
}

void display_lore_this(CreatureEntity &creature, lore_type *lore_ptr)
{
    if ((lore_ptr->monrace->get_kills_all_games() == 0) && !lore_ptr->know_everything) {
        return;
    }

#ifdef JP
    lore_ptr->output.write("この");
#else
    if (lore_ptr->kind_flags.has(MonsterKindType::UNIQUE)) {
        lore_ptr->output.write("Killing this");
    } else {
        lore_ptr->output.write("A kill of this");
    }
#endif

    if (lore_ptr->monrace->alliance_idx != AllianceType::NONE) {
#ifdef JP
        lore_ptr->output.write(alliance_list.at(lore_ptr->monrace->alliance_idx)->name.c_str());
        lore_ptr->output.write("に所属している");
#else
        lore_ptr->output.write("belonging to ");
        lore_ptr->output.write(alliance_list.at(lore_ptr->monrace->alliance_idx)->name.c_str());
#endif
    }

    display_monster_alignment(lore_ptr);
    display_monster_kind(lore_ptr);
    display_monster_exp(creature, lore_ptr);
}

static void display_monster_escort_contents(lore_type *lore_ptr)
{
    if (!lore_ptr->has_reinforce()) {
        return;
    }

    lore_ptr->output.write(_("護衛の構成は", "These escorts"));
    if (lore_ptr->misc_flags.has(MonsterMiscType::ESCORT) || lore_ptr->misc_flags.has(MonsterMiscType::MORE_ESCORT)) {
        lore_ptr->output.write(_("少なくとも", " at the least"));
    }

    const auto &reinforces = lore_ptr->monrace->get_reinforces();
#ifdef JP
#else
    lore_ptr->output.write(" contain");
    const auto max_idx = reinforces.size() - 1;
    auto idx = 0U;
#endif

    for (const auto &reinforce : reinforces) {
#ifdef JP
#else
        const std::string prefix = (idx == 0) ? " " : (idx == max_idx) ? " and "
                                                                       : ", ";
        ++idx;
#endif
        if (!reinforce.is_valid()) {
            continue;
        }

        const auto &monrace = reinforce.get_monrace();
        if (monrace.kind_flags.has(MonsterKindType::UNIQUE)) {
            lore_ptr->output.write(fmt::format("{}{}", _("、", prefix), monrace.name));
            continue;
        }

#ifdef JP
        lore_ptr->output.write(fmt::format("、 {} 体の{}", reinforce.get_dice_as_string(), monrace.name));
#else
        const auto is_plural = reinforce.roll_max_dice() > 1;
        const auto &name = is_plural ? pluralize(monrace.name) : monrace.name.string();
        lore_ptr->output.write(fmt::format("{}{} {}", prefix, reinforce.get_dice_as_string(), name));
#endif
    }

    lore_ptr->output.write(_("で成り立っている。", ".  "));
}

void display_monster_collective(lore_type *lore_ptr)
{
    if (lore_ptr->misc_flags.has(MonsterMiscType::ESCORT) || lore_ptr->misc_flags.has(MonsterMiscType::MORE_ESCORT) || lore_ptr->has_reinforce()) {
        lore_ptr->output.write(fmt::format(_("{}は通常護衛を伴って現れる。", "{} usually appears with escorts.  "), str_upcase_first(Who::who(lore_ptr->msex))));
        display_monster_escort_contents(lore_ptr);
    } else if (lore_ptr->misc_flags.has(MonsterMiscType::HAS_FRIENDS)) {
        lore_ptr->output.write(fmt::format(_("{}は通常集団で現れる。", "{} usually appears in groups.  "), str_upcase_first(Who::who(lore_ptr->msex))));
    }
}

/*!
 * @brief モンスターの発射に関する情報を表示するルーチン /
 * Display monster launching information
 * @param creature クリーチャーへの参照
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 * @details
 * This function should only be called when display/dump a recall of
 * a monster.
 * @todo max_blows はゲームの中核的なパラメータの1つなのでどこかのヘッダに定数宣言しておきたい
 */
void display_monster_launching(CreatureEntity &creature, lore_type *lore_ptr)
{
    if (lore_ptr->ability_flags.has(MonsterAbilityType::ROCKET)) {
        add_lore_of_damage_skill(creature, lore_ptr, MonsterAbilityType::ROCKET, _("ロケット{}を発射する", "shoot a rocket{}"), TERM_UMBER);
        lore_ptr->rocket = true;
    }

    if (lore_ptr->ability_flags.has_not(MonsterAbilityType::SHOOT)) {
        return;
    }

    std::string msg;
    if (lore_ptr->is_details_known() || lore_ptr->know_everything) {
        msg = fmt::format(_("威力 {} の射撃をする", "fire an arrow (Power:{})"), lore_ptr->monrace->shoot_damage_dice.to_string());
    } else {
        msg = _("射撃をする", "fire an arrow");
    }

    lore_ptr->lore_msgs.emplace_back(msg, TERM_UMBER);
    lore_ptr->shoot = true;
}

void display_monster_sometimes(lore_type *lore_ptr)
{
    if (lore_ptr->lore_msgs.empty()) {
        return;
    }

    lore_ptr->output.write(fmt::format(_("{}は", "{}"), str_upcase_first(Who::who(lore_ptr->msex))));
    for (int n = 0; const auto &[msg, color] : lore_ptr->lore_msgs) {
#ifdef JP
        if (n != std::ssize(lore_ptr->lore_msgs) - 1) {
            const auto verb = conjugate_jverb(msg, JVerbConjugationType::OR);
            lore_ptr->output.write(color, verb);
            lore_ptr->output.write(color, "り");
            lore_ptr->output.write("、");
        } else {
            lore_ptr->output.write(color, msg);
        }
#else
        if (n == 0) {
            lore_ptr->output.write(" may ");
        } else if (n < std::ssize(lore_ptr->lore_msgs) - 1) {
            lore_ptr->output.write(", ");
        } else {
            lore_ptr->output.write(" or ");
        }

        lore_ptr->output.write(color, msg);
#endif
        n++;
    }

    lore_ptr->output.write(_("ことがある。", ".  "));
}

void display_monster_dead_spawns(lore_type *lore_ptr)
{
    if (lore_ptr->monrace->dead_spawns.empty()) {
        return;
    }

    if (!lore_ptr->know_everything && lore_ptr->monrace->get_kills_all_games() == 0) {
        return;
    }

    for (const auto &[numerator, denominator, spawn_monrace_id, dice_side, dice_num] : lore_ptr->monrace->dead_spawns) {
        const auto &spawn_monrace = MonraceList::get_instance().get_monrace(spawn_monrace_id);

#ifdef JP
        lore_ptr->output.write(fmt::format("{}は撃破されると確率{}/{}で{}d{}体の{}を産み落とす。",
            str_upcase_first(Who::who(lore_ptr->msex)),
            numerator, denominator,
            dice_num, dice_side,
            spawn_monrace.name));
#else
        lore_ptr->output.write(fmt::format("{} spawns {}d{} {} with probability {}/{} when defeated.  ",
            str_upcase_first(Who::who(lore_ptr->msex)),
            dice_num, dice_side,
            pluralize(spawn_monrace.name),
            numerator, denominator));
#endif
    }
}

/*!
 * @brief 行動する度に確率で起こす処理の一覧を思い出として表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 * @param entries 表示対象の指定 (分子, 分母, 対象のID)
 * @param lead_format 導入句の書式 (人称代名詞を {} で 1 つだけ取る)
 * @param tail 結びの語
 * @param describe_target 対象のIDから表示名を得る関数
 * @details 撃破時の生成と同じく、1 体でも倒すまでは表示しない。
 */
template <typename Id, typename TargetDescriber>
static void display_turn_action_entries(lore_type *lore_ptr, const std::vector<std::tuple<int, int, Id>> &entries, concptr lead_format, concptr tail, TargetDescriber describe_target)
{
    if (entries.empty()) {
        return;
    }

    if (!lore_ptr->know_everything && lore_ptr->monrace->get_kills_all_games() == 0) {
        return;
    }

    lore_ptr->output.write(fmt::format(fmt::runtime(lead_format), _(str_upcase_first(Who::who(lore_ptr->msex)), Who::who(lore_ptr->msex))));
    auto is_first = true;
    for (const auto &[numerator, denominator, target_id] : entries) {
        if (!is_first) {
            lore_ptr->output.write(_("、", ", "));
        }

        is_first = false;
        const std::string target_name = describe_target(target_id);
#ifdef JP
        lore_ptr->output.write(fmt::format("確率{}/{}で{}", numerator, denominator, target_name));
#else
        lore_ptr->output.write(fmt::format("{} (probability {}/{})", target_name, numerator, denominator));
#endif
    }

    lore_ptr->output.write(tail);
}

/*!
 * @brief モンスターの思い出に、行動する度に産み落とすモンスターを表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 */
void display_monster_spawn_monsters(lore_type *lore_ptr)
{
    display_turn_action_entries(lore_ptr, lore_ptr->monrace->spawn_monsters,
        _("{}は行動する度に、", "On each turn, {} may spawn "), _("を産み落とす。", ".  "),
        [](MonraceId monrace_id) { return MonraceList::get_instance().get_monrace(monrace_id).name.string(); });
}

/*!
 * @brief モンスターの思い出に、行動する度に生み出すアイテムを表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 */
void display_monster_spawn_items(lore_type *lore_ptr)
{
    display_turn_action_entries(lore_ptr, lore_ptr->monrace->spawn_items,
        _("{}は行動する度に、", "On each turn, {} may produce "), _("を生み出す。", ".  "),
        [](short bi_id) { return str_rtrim(BaseitemList::get_instance().get_baseitem(bi_id).stripped_name()); });
}

/*!
 * @brief モンスターの思い出に、行動する度に起こす足元の地形の変化を表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 */
void display_monster_terrain_changes(lore_type *lore_ptr)
{
    display_turn_action_entries(lore_ptr, lore_ptr->monrace->change_feats,
        _("{}は行動する度に、足元の地形を", "On each turn, {} may turn the terrain underfoot into "), _("に変える。", ".  "),
        [](FEAT_IDX terrain_id) { return TerrainList::get_instance().get_terrain(terrain_id).name; });
}

/*!
 * @brief 固定アイテム指定の一覧を思い出として表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 * @param drops 表示対象の指定 (equip_kinds / equip_tvals / drop_kinds / drop_tvals)
 * @param lead_format 導入句の書式 (人称代名詞を %s で 1 つだけ取る)
 * @param tail 結びの語
 * @param describe_item 1 件の指定から表示名を得る関数
 * @details 4 つのリストは「導入句・結び」と「表示名の求め方」だけが異なるため、
 *          確率・等級・個数ダイスの文面はここで共通化する。
 */
template <typename ItemDescriber>
static void display_drop_entries(lore_type *lore_ptr, const std::vector<MonraceDropKind> &drops, concptr lead_format, concptr tail, ItemDescriber describe_item)
{
    if (drops.empty()) {
        return;
    }

    if (!lore_ptr->know_everything && lore_ptr->monrace->get_kills_all_games() == 0) {
        return;
    }

    lore_ptr->output.write(fmt::format(fmt::runtime(lead_format), str_upcase_first(Who::who(lore_ptr->msex))));

    bool first = true;
    int previous_group = 0;
    for (const auto &kind : drops) {
        if (!first) {
            // 同じ排他グループが続く場合は択一であることが分かる接続詞にする。
            const auto continues_group = (kind.exclusive_group > 0) && (kind.exclusive_group == previous_group);
#ifdef JP
            lore_ptr->output.write(continues_group ? "、さもなくば" : "、");
#else
            lore_ptr->output.write(continues_group ? ", or otherwise " : ", ");
#endif
        }
        first = false;
        previous_group = kind.exclusive_group;

        const auto item_name = describe_item(kind);
        const auto dice_expression = kind.dice.to_string();

        // グレード修飾語を取得
        std::string grade_modifier = "";
        // kill_interval 指定時は「確実に N 体に 1 体」なので確率表記とは別に述べる。
        std::string interval_phrase = "";
        // 確率 1/1 の「必ず」は、確実指定 (kill_interval) や排他グループの
        // 末尾エントリでは冗長なので表記しない。
        const auto omits_probability = (kind.numerator >= kind.denominator) && ((kind.kill_interval > 1) || (kind.exclusive_group > 0));
#ifdef JP
        if (kind.grade == 1) {
            grade_modifier = "上質な";
        } else if (kind.grade == 2) {
            grade_modifier = "高級品の";
        }
        if (kind.kill_interval > 1) {
            interval_phrase = fmt::format("{}体目ごとに", kind.kill_interval);
        }
        // kill_interval / exclusive_group があり確率が 1/1 のときだけ確率表記を省く。
        // どちらも無い既存エントリの表示は一切変えない。
        if (omits_probability) {
            lore_ptr->output.write(fmt::format("{}{}{}を{}個", interval_phrase, grade_modifier, item_name, dice_expression));
        } else {
            lore_ptr->output.write(fmt::format("{}確率{}/{}で{}{}を{}個", interval_phrase, kind.numerator, kind.denominator, grade_modifier, item_name, dice_expression));
        }
#else
        if (kind.grade == 1) {
            grade_modifier = "excellent ";
        } else if (kind.grade == 2) {
            grade_modifier = "premium ";
        }
        if (kind.kill_interval > 1) {
            interval_phrase = fmt::format("on every {}-th kill ", kind.kill_interval);
        }
        if (omits_probability) {
            lore_ptr->output.write(fmt::format("{}{} {}{}", interval_phrase, dice_expression, grade_modifier, item_name));
        } else {
            lore_ptr->output.write(fmt::format("{}with probability {}/{} {} {}{}", interval_phrase, kind.numerator, kind.denominator, dice_expression, grade_modifier, item_name));
        }
#endif
    }

    lore_ptr->output.write(tail);
}

/*!
 * @brief アイテム種別 (tval) の表示名を返す
 * @param tval アイテム種別
 * @details 名称の定義はアイテム生成ウィザードと共用する (tval_desc_list)。
 *          表に無い種別 (NONE / GOLD / BOTTLE / NO_AMMO) は総称へフォールバックする。
 */
static std::string describe_item_kind(ItemKindType tval)
{
    const auto it = std::find_if(tval_desc_list.begin(), tval_desc_list.end(),
        [tval](const auto &entry) { return entry.tval == tval; });
    if (it == tval_desc_list.end()) {
        return _("アイテム", "item");
    }

    return it->desc;
}

//! ベースアイテムID指定 (`*_kinds`) の表示名を返す
static std::string describe_baseitem_entry(const MonraceDropKind &entry)
{
    return BaseitemList::get_instance().get_baseitem(entry.id).name;
}

/*!
 * @brief アイテム種別指定 (`*_tvals`) の表示名を返す
 * @details 種別のみの指定で、実際のベースアイテムは当該種別の中から無作為に選ばれる
 *          (`lookup_baseitem_id` の sval=0 経路) ため、個別のアイテム名ではなく
 *          種別名で表示する。
 */
static std::string describe_itemkind_entry(const MonraceDropKind &entry)
{
    return describe_item_kind(i2enum<ItemKindType>(entry.id));
}

/*!
 * @brief モンスターの思い出に生成時装備情報 (ベースアイテム指定) を表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 */
void display_equip_kind_items(lore_type *lore_ptr)
{
    display_drop_entries(lore_ptr, lore_ptr->monrace->equip_kinds,
        _("{}は", "{} may be equipped with "), _("装備している。", ".  "), describe_baseitem_entry);
}

/*!
 * @brief モンスターの思い出に生成時装備情報 (アイテム種別指定) を表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 */
void display_equip_tval_items(lore_type *lore_ptr)
{
    display_drop_entries(lore_ptr, lore_ptr->monrace->equip_tvals,
        _("{}は", "{} may be equipped with "), _("装備している。", ".  "), describe_itemkind_entry);
}

/*!
 * @brief モンスターの思い出に死亡時ドロップ情報 (ベースアイテム指定) を表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 */
void display_drop_kind_items(lore_type *lore_ptr)
{
    display_drop_entries(lore_ptr, lore_ptr->monrace->drop_kinds,
        _("{}は倒すと、", "When defeated, {} may drop "), _("落とす。", ".  "), describe_baseitem_entry);
}

/*!
 * @brief モンスターの思い出に死亡時ドロップ情報 (アイテム種別指定) を表示する
 * @param lore_ptr モンスターの思い出構造体への参照ポインタ
 */
void display_drop_tval_items(lore_type *lore_ptr)
{
    display_drop_entries(lore_ptr, lore_ptr->monrace->drop_tvals,
        _("{}は倒すと、", "When defeated, {} may drop "), _("落とす。", ".  "), describe_itemkind_entry);
}

void display_monster_guardian(lore_type *lore_ptr)
{
    bool is_kingpin = lore_ptr->misc_flags.has(MonsterMiscType::QUESTOR);
    is_kingpin &= lore_ptr->record->has_been_seen();
    is_kingpin &= MonracePopulations::get_instance().get_population(lore_ptr->monrace_id).get_max_number() > 0;
    is_kingpin &= lore_ptr->monrace->is_last_boss();
    if (is_kingpin) {
        lore_ptr->output.write(TERM_VIOLET, _("あなたはこのモンスターを殺したいという強い欲望を感じている...", "You feel an intense desire to kill this monster...  "));
    } else if (lore_ptr->misc_flags.has(MonsterMiscType::GUARDIAN)) {
        lore_ptr->output.write(TERM_L_RED, _("このモンスターはダンジョンの主である。", "This monster is the master of a dungeon."));
    }

    lore_ptr->output.write("\n");
}
