/*!
 * @brief プレイヤーの耐性と能力値を表示する
 * @date 2020/02/27
 * @author Hourier
 * @details
 * ここにこれ以上関数を引っ越してくるのは禁止。何ならここから更に分割していく
 */

#include "view/display-player-stat-info.h"
#include "inventory/inventory-slot-types.h"
#include "mutation/mutation-flag-types.h"
#include "object-enchant/tr-types.h"
#include "player-base/player-race.h"
#include "player-info/class-info.h"
#include "player-info/mimic-info-table.h"
#include "player/permanent-resistances.h"
#include "player/player-personality.h"
#include "player/player-status-table.h"
#include "player/player-status.h"
#include "system/creature-entity.h"
#include "system/item-entity.h"
#include "term/screen-processor.h"
#include "term/term-color-types.h"
#include "util/bit-flags-calculator.h"
#include "view/display-symbol.h"
#include "view/display-util.h"
#include <fmt/format.h>

/*!
 * @brief プレイヤーのパラメータ基礎値 (腕力等)を18以下になるようにして返す
 * @param creature クリーチャーへの参照
 * @param stat_num 能力値番号
 * @return 基礎値
 * @details 最大が18になるのはD&D由来
 */
static int calc_basic_stat(CreatureEntity &creature, int stat_num)
{
    // 新形式では単純に差分を返す（すでに10倍スケール）
    int e_adj = (creature.get_stat_top(stat_num) - creature.get_stat_max(stat_num)) / 10;
    return e_adj;
}

/*!
 * @brief 特殊な種族の時、腕力等の基礎パラメータを変動させる
 * @param creature クリーチャーへの参照
 * @param stat_num 能力値番号
 * @return 補正後の基礎パラメータ
 */
static int compensate_special_race(CreatureEntity &creature, int stat_num)
{
    if (!CreatureRace(&creature).equals(PlayerRaceType::ENT)) {
        return 0;
    }

    int r_adj = 0;
    switch (stat_num) {
    case A_STR:
    case A_CON:
        if (creature.get_level() > 25) {
            r_adj++;
        }
        if (creature.get_level() > 40) {
            r_adj++;
        }
        if (creature.get_level() > 45) {
            r_adj++;
        }
        break;
    case A_DEX:
        if (creature.get_level() > 25) {
            r_adj--;
        }
        if (creature.get_level() > 40) {
            r_adj--;
        }
        if (creature.get_level() > 45) {
            r_adj--;
        }
        break;
    }

    return r_adj;
}

/*!
 * @brief 能力値名を(もし一時的減少なら'x'を付けて)表示する
 * @param creature クリーチャーへの参照
 * @param stat_num 能力値番号
 * @param row 行数
 * @param stat_col 列数
 */
static void display_basic_stat_name(CreatureEntity &creature, int stat_num, int row, int stat_col)
{
    if (creature.get_stat_cur(stat_num) < creature.get_stat_max(stat_num)) {
        c_put_str(TERM_WHITE, stat_names_reduced[stat_num], row + stat_num + 1, stat_col + 1);
    } else {
        c_put_str(TERM_WHITE, stat_names[stat_num], row + stat_num + 1, stat_col + 1);
    }
}

/*!
 * @brief 能力値を、基本・種族補正・職業補正・性格補正・装備補正・合計・現在 (一時的減少のみ) の順で表示する
 * @param creature クリーチャーへの参照
 * @param stat_num 能力値番号
 * @param r_adj 種族補正値
 * @param c_adj 職業補正値
 * @param a_adj 性格補正値
 * @param e_adj 装備補正値
 * @param row 行数
 * @param stat_col 列数
 */
static void display_basic_stat_value(CreatureEntity &creature, int stat_num, int r_adj, int c_adj, int a_adj, int e_adj, int row, int stat_col)
{
    c_put_str(TERM_L_BLUE, fmt::format("{:3}", r_adj), row + stat_num + 1, stat_col + 13);

    c_put_str(TERM_L_BLUE, fmt::format("{:3}", c_adj), row + stat_num + 1, stat_col + 16);

    c_put_str(TERM_L_BLUE, fmt::format("{:3}", a_adj), row + stat_num + 1, stat_col + 19);

    c_put_str(TERM_L_BLUE, fmt::format("{:3}", e_adj), row + stat_num + 1, stat_col + 22);

    c_put_str(TERM_L_GREEN, cnv_stat(creature.get_stat_top(stat_num)), row + stat_num + 1, stat_col + 26);

    if (creature.get_stat_use(stat_num) < creature.get_stat_top(stat_num)) {
        c_put_str(TERM_YELLOW, cnv_stat(creature.get_stat_use(stat_num)), row + stat_num + 1, stat_col + 33);
    }
}

/*!
 * @brief 能力値を補正しつつ表示する
 * @param creature クリーチャーへの参照
 * @param row 行数
 * @param stat_col 列数
 */
static void process_stats(CreatureEntity &creature, int row, int stat_col)
{
    for (int i = 0; i < A_MAX; i++) {
        // 種族・職業・性格・装備の補正はプレイヤーの能力値計算でだけ適用される。
        // モンスターの能力値は生成時に決まった本来の値そのものなので、補正欄は全て 0 にする
        int r_adj = 0;
        int c_adj = 0;
        int a_adj = 0;
        int e_adj = 0;
        if (creature.is_player()) {
            if (creature.get_mimic_form() != MimicKindType::NONE) {
                r_adj = mimic_info.at(creature.get_mimic_form()).r_adj[i];
            } else if (creature.race != nullptr) {
                r_adj = creature.get_race_info()->r_adj[i];
            }
            r_adj += compensate_special_race(creature, i);
            if (creature.pclass_ref != nullptr) {
                c_adj = (*creature.get_class_info()).c_adj[i];
            }
            if (creature.personality != nullptr) {
                a_adj = (*creature.get_personality_info()).a_adj[i];
            }
            e_adj = calc_basic_stat(creature, i) - r_adj - c_adj - a_adj;
        }

        display_basic_stat_name(creature, i, row, stat_col);
        if (creature.get_stat_max(i) == creature.get_stat_max_max(i)) {
            c_put_str(TERM_WHITE, "!", row + i + 1, _(stat_col + 6, stat_col + 4));
        }

        const auto stat_str = cnv_stat(creature.get_stat_max(i));
        c_put_str(TERM_BLUE, stat_str, row + i + 1, stat_col + 13 - stat_str.length());

        display_basic_stat_value(creature, i, r_adj, c_adj, a_adj, e_adj, row, stat_col);
    }
}

/*!
 * @brief pval付きの装備に依るステータス補正を表示する
 * @param c 補正後の表示記号
 * @param a 表示色
 * @param o_ptr 装備品への参照ポインタ
 * @param stat 能力値番号
 * @param flags 装備品に立っているフラグ
 */
static DisplaySymbol compensate_stat_by_weapon(uint8_t color, ItemEntity *o_ptr, tr_type tr_flag, const TrFlags &flags)
{
    DisplaySymbol symbol(color, '*');
    if (o_ptr->pval > 0) {
        symbol.color = TERM_L_GREEN;
        if (o_ptr->pval < 10) {
            symbol.character = '0' + o_ptr->pval;
        }
    }

    if (flags.has(tr_flag)) {
        symbol.color = TERM_GREEN;
    }

    if (o_ptr->pval < 0) {
        symbol.color = TERM_RED;
        if (o_ptr->pval > -10) {
            symbol.character = '0' - o_ptr->pval;
        }
    }

    return symbol;
}

/*!
 * @brief 装備品を走査してpval付きのものをそれと分かるように表示する
 * @param creature クリーチャーへの参照
 * @param flags 装備品に立っているフラグ
 * @param row 行数
 * @param col 列数
 */
static void display_equipments_compensation(CreatureEntity &creature, int row, int *col)
{
    for (const auto i_idx : INVEN_WIELDING_SLOTS) {
        // 体構造的に存在しない部位は列ごと消す (列見出しと同条件)
        if (!creature.should_display_equipment_slot(i_idx)) {
            continue;
        }

        ItemEntity *o_ptr;
        o_ptr = creature.inventory[i_idx].get();
        auto flags = o_ptr->get_flags_known();
        for (int stat = 0; stat < A_MAX; stat++) {
            DisplaySymbol symbol(TERM_SLATE, '.');
            if (flags.has(TR_STATUS_LIST[stat])) {
                symbol = compensate_stat_by_weapon(symbol.color, o_ptr, TR_SUST_STATUS_LIST[stat], flags);
            } else if (flags.has(TR_SUST_STATUS_LIST[stat])) {
                symbol = { TERM_GREEN, 's' };
            }

            term_putch(*col, row + stat + 1, symbol);
        }

        (*col)++;
    }
}

/*!
 * @brief 各能力値の補正
 * @param creature クリーチャーへの参照
 * @param stat 能力値番号
 */
static int compensation_stat_by_mutation(CreatureEntity &creature, int stat)
{
    int compensation = 0;
    if (stat == A_STR) {
        if (creature.get_mutations().has(PlayerMutationType::HYPER_STR)) {
            compensation += 4;
        }
        if (creature.get_mutations().has(PlayerMutationType::PUNY)) {
            compensation -= 4;
        }
        if (creature.get_timed_effect(CreatureTimedEffect::TSUYOSHI)) {
            compensation += 4;
        }
        return compensation;
    }

    if (stat == A_WIS || stat == A_INT) {
        if (creature.get_mutations().has(PlayerMutationType::HYPER_INT)) {
            compensation += 4;
        }
        if (creature.get_mutations().has(PlayerMutationType::MORONIC)) {
            compensation -= 4;
        }
        return compensation;
    }

    if (stat == A_DEX) {
        if (creature.get_mutations().has(PlayerMutationType::IRON_SKIN)) {
            compensation -= 1;
        }
        if (creature.get_mutations().has(PlayerMutationType::LIMBER)) {
            compensation += 3;
        }
        if (creature.get_mutations().has(PlayerMutationType::ARTHRITIS)) {
            compensation -= 3;
        }
        return compensation;
    }

    if (stat == A_CON) {
        if (creature.get_mutations().has(PlayerMutationType::RESILIENT)) {
            compensation += 4;
        }
        if (creature.get_mutations().has(PlayerMutationType::XTRA_FAT)) {
            compensation += 2;
        }
        if (creature.get_mutations().has(PlayerMutationType::ALBINO)) {
            compensation -= 4;
        }
        if (creature.get_mutations().has(PlayerMutationType::FLESH_ROT)) {
            compensation -= 2;
        }
        if (creature.get_timed_effect(CreatureTimedEffect::TSUYOSHI)) {
            compensation += 4;
        }
        return compensation;
    }

    if (stat == A_CHR) {
        if (creature.get_mutations().has(PlayerMutationType::SILLY_VOI)) {
            compensation -= 4;
        }
        if (creature.get_mutations().has(PlayerMutationType::BLANK_FAC)) {
            compensation -= 1;
        }
        if (creature.get_mutations().has(PlayerMutationType::FLESH_ROT)) {
            compensation -= 1;
        }
        if (creature.get_mutations().has(PlayerMutationType::SCALES)) {
            compensation -= 1;
        }
        if (creature.get_mutations().has(PlayerMutationType::WART_SKIN)) {
            compensation -= 2;
        }
        if (creature.get_mutations().has(PlayerMutationType::ILL_NORM)) {
            compensation = 0;
        }
        return compensation;
    }

    return 0;
}

/*!
 * @brief 突然変異 (と、つよしスペシャル)による能力値の補正有無で表示する記号を変える
 * @param creature クリーチャーへの参照
 * @param stat 能力値番号
 * @param c 補正後の表示記号
 * @param a 表示色
 */
static DisplaySymbol change_display_by_mutation(CreatureEntity &creature, int stat, const DisplaySymbol &symbol_initial)
{
    int compensation = compensation_stat_by_mutation(creature, stat);
    if (compensation == 0) {
        return symbol_initial;
    }

    DisplaySymbol symbol = { symbol_initial.color, '*' };
    if (compensation > 0) {
        symbol.color = TERM_L_GREEN;
        if (compensation < 10) {
            symbol.character = '0' + compensation;
        }
    }

    if (compensation < 0) {
        symbol.color = TERM_RED;
        if (compensation > -10) {
            symbol.character = '0' - compensation;
        }
    }

    return symbol;
}

/*!
 * @brief 能力値を走査し、突然変異 (と、つよしスペシャル)で補正をかける必要があればかける
 * @param creature クリーチャーへの参照
 * @param col 列数
 * @param row 行数
 */
static void display_mutation_compensation(CreatureEntity &creature, int row, int col)
{
    TrFlags flags;
    player_flags(creature, flags);

    for (int stat = 0; stat < A_MAX; stat++) {
        auto symbol = change_display_by_mutation(creature, stat, { TERM_SLATE, '.' });
        if (flags.has(TR_SUST_STATUS_LIST[stat])) {
            symbol = { TERM_GREEN, 's' };
        }

        term_putch(col, row + stat + 1, symbol);
    }
}

/*!
 * @brief プレイヤーの特性フラグ一覧表示2b /
 * Special display, part 2b
 * @param creature クリーチャーへの参照
 * @details
 * <pre>
 * How to print out the modifications and sustains.
 * Positive mods with no sustain will be light green.
 * Positive mods with a sustain will be dark green.
 * Sustains (with no modification) will be a dark green 's'.
 * Negative mods (from a curse) will be red.
 * Huge mods (>9), like from MICoMorgoth, will be a '*'
 * No mod, no sustain, will be a slate '.'
 * </pre>
 */
void display_player_stat_info(CreatureEntity &creature)
{
    int stat_col = 22;
    int row = 3;
    c_put_str(TERM_WHITE, _("能力", "Stat"), row, stat_col + 1);
    c_put_str(TERM_BLUE, _("  基本", "  Base"), row, stat_col + 7);
    c_put_str(TERM_L_BLUE, _(" 種 職 性 装 ", "RacClaPerMod"), row, stat_col + 13);
    c_put_str(TERM_L_GREEN, _("合計", "Actual"), row, stat_col + _(28, 26));
    c_put_str(TERM_YELLOW, _("現在", "Current"), row, stat_col + _(35, 33));
    process_stats(creature, row, stat_col);

    int col = stat_col + 41;
    c_put_str(TERM_WHITE, build_equipment_column_labels(creature), row, col);
    c_put_str(TERM_L_GREEN, _("能力修正", "Modification"), row - 1, col);

    display_equipments_compensation(creature, row, &col);
    display_mutation_compensation(creature, row, col);
}
