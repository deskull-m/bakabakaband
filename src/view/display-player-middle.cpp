#include "view/display-player-middle.h"
#include "combat/shoot.h"
#include "game-option/birth-options.h"
#include "game-option/special-options.h"
#include "inventory/inventory-slot-types.h"
#include "mind/stances-table.h"
#include "monster/monster-status.h"
#include "object-enchant/special-object-flags.h"
#include "object/tval-types.h"
#include "perception/object-perception.h"
#include "player-attack/monster-blow-attack.h"
#include "player-base/player-class.h"
#include "player-base/player-race.h"
#include "player-info/equipment-info.h"
#include "player-info/monk-data-type.h"
#include "player-info/race-types.h"
#include "player-status/player-hand-types.h"
#include "player/attack-defense-types.h"
#include "player/player-skill.h"
#include "player/player-status-flags.h"
#include "player/player-status-table.h"
#include "player/player-status.h"
#include "sv-definition/sv-bow-types.h"
#include "system/creature-entity.h"
#include "system/floor/floor-info.h"
#include "system/inner-game-data.h"
#include "system/item-entity.h"
#include "term/term-color-types.h"
#include "view/display-util.h"
#include "view/status-first-page.h"
#include "world/world-collapsion.h"
#include "world/world.h"
#include <fmt/format.h>

/*!
 * @brief プレイヤーの打撃能力修正を表示する
 * @param creature クリーチャーへの参照
 * @param hand 武器の装備部位ID
 * @param hand_entry 項目ID
 */
static void display_player_melee_bonus(CreatureEntity &creature, int hand, int hand_entry)
{
    HIT_PROB show_tohit = creature.get_dis_to_h(hand);
    int show_todam = creature.get_dis_to_d(hand);
    auto *o_ptr = creature.inventory[INVEN_MAIN_HAND + hand].get();

    if (o_ptr->is_known()) {
        show_tohit += o_ptr->to_h;
    }
    if (o_ptr->is_known()) {
        show_todam += o_ptr->to_d;
    }

    show_tohit += creature.get_skill_to_hit_melee() / BTH_PLUS_ADJ;

    const auto buf = fmt::format("({:+},{:+})", (int)show_tohit, (int)show_todam);
    if (!has_melee_weapon(creature, INVEN_MAIN_HAND) && !has_melee_weapon(creature, INVEN_SUB_HAND)) {
        display_player_one_line(ENTRY_BARE_HAND, buf, TERM_L_BLUE);
    } else if (creature.has_two_handed_weapons()) {
        display_player_one_line(ENTRY_TWO_HANDS, buf, TERM_L_BLUE);
    } else {
        display_player_one_line(hand_entry, buf, TERM_L_BLUE);
    }
}

/*!
 * @brief 右手に比べて左手の表示ルーチンが複雑なので分離
 * @param creature クリーチャーへの参照
 */
static void display_sub_hand(CreatureEntity &creature)
{
    if (can_attack_with_sub_hand(creature)) {
        display_player_melee_bonus(creature, 1, left_hander ? ENTRY_RIGHT_HAND2 : ENTRY_LEFT_HAND2);
        return;
    }

    CreatureClass pc(creature);
    if (!pc.equals(PlayerClassType::MONK) || ((empty_hands(creature, true) & EMPTY_HAND_MAIN) == 0)) {
        return;
    }

    if (pc.monk_stance_is(MonkStanceType::NONE)) {
        display_player_one_line(ENTRY_POSTURE, _("構えなし", "none"), TERM_YELLOW);
        return;
    }

    uint stance_num = enum2i(pc.get_monk_stance()) - 1;

    if (stance_num < monk_stances.size()) {
        display_player_one_line(ENTRY_POSTURE, fmt::format(_("{}の構え", "{} form"), monk_stances[stance_num].desc), TERM_YELLOW);
    }
}

/*!
 * @brief 弓による命中率とダメージの補正を表示する
 * @param creature クリーチャーへの参照
 */
static void display_bow_hit_damage(CreatureEntity &creature)
{
    const auto &item = *creature.inventory[INVEN_BOW];
    auto show_tohit = creature.get_dis_to_h_b();
    auto show_todam = 0;
    if (item.is_known()) {
        show_tohit += item.to_h;
        show_todam += item.to_d;
    }

    const auto tval = item.bi_key.tval();
    const auto median_skill_exp = PlayerSkill::weapon_exp_at(PlayerSkillRank::MASTER) / 2;
    const auto &weapon_exps = creature.weapon_exp[tval];
    constexpr auto bow_magnification = 200;
    constexpr auto xbow_magnification = 400;
    if (tval == ItemKindType::NONE) {
        show_tohit += (weapon_exps[0] - median_skill_exp) / bow_magnification;
    } else {
        const auto sval = item.bi_key.sval().value();
        const auto weapon_exp = weapon_exps[sval];
        if (item.is_cross_bow()) {
            show_tohit += weapon_exp / xbow_magnification;
        } else {
            show_tohit += (weapon_exp - median_skill_exp) / bow_magnification;
        }
    }

    show_tohit += creature.get_skill_to_hit_bow() / BTH_PLUS_ADJ;
    display_player_one_line(ENTRY_SHOOT_HIT_DAM, fmt::format("({:+},{:+})", show_tohit, show_todam), TERM_L_BLUE);
}

/*!
 * @brief 射撃武器倍率を表示する
 * @param creature クリーチャーへの参照
 */
static void display_shoot_magnification(CreatureEntity &creature)
{
    int tmul = 0;
    if (creature.inventory[INVEN_BOW]->is_valid()) {
        tmul = creature.inventory[INVEN_BOW]->get_arrow_magnification();
        if (creature.has_xtra_might()) {
            tmul++;
        }

        tmul = tmul * (100 + (int)(adj_str_td[creature.get_stat_index(A_STR)]) - 128);
    }

    display_player_one_line(ENTRY_SHOOT_POWER, fmt::format("x{}.{:02}", tmul / 100, tmul % 100), TERM_L_BLUE);
}

/*!
 * @brief プレイヤーの速度から表示色を決める
 * @param creature クリーチャーへの参照
 * @param base_speed プレイヤーの速度
 */
static TERM_COLOR decide_speed_color(CreatureEntity &creature, const int base_speed)
{
    TERM_COLOR attr;
    if (base_speed > 0) {
        if (!creature.get_riding()) {
            attr = TERM_L_GREEN;
        } else {
            attr = TERM_GREEN;
        }
    } else if (base_speed == 0) {
        if (!creature.get_riding()) {
            attr = TERM_L_BLUE;
        } else {
            attr = TERM_GREEN;
        }
    } else {
        if (!creature.get_riding()) {
            attr = TERM_L_UMBER;
        } else {
            attr = TERM_RED;
        }
    }

    return attr;
}

/*!
 * @brief 何らかの効果による一時的な速度変化を計算する
 * @param creature クリーチャーへの参照
 * @return プレイヤーの速度
 */
static int calc_temporary_speed(CreatureEntity &creature)
{
    if (!creature.is_player()) {
        return 0;
    }
    int tmp_speed = 0;
    if (!creature.get_riding()) {
        if (creature.is_fast()) {
            tmp_speed += 10;
        }

        if (creature.is_decelerated()) {
            tmp_speed -= 10;
        }

        if (creature.get_timed_effect(CreatureTimedEffect::LIGHTSPEED)) {
            tmp_speed = 99;
        }
    } else {
        const auto &m_ref = creature.get_floor()->get_monster(creature.get_riding());
        if (m_ref.is_accelerated()) {
            tmp_speed += 10;
        }

        if (m_ref.is_decelerated()) {
            tmp_speed -= 10;
        }
    }

    return tmp_speed;
}

/*!
 * @brief プレイヤーの最終的な速度を表示する
 * @param creature クリーチャーへの参照
 * @param attr 表示色
 * @param base_speed プレイヤーの素の速度
 * @param tmp_speed アイテム等で一時的に変化した速度量
 */
static void display_player_speed(CreatureEntity &creature, TERM_COLOR attr, int base_speed, int tmp_speed)
{
    std::string buf;
    if (tmp_speed) {
        if (!creature.get_riding()) {
            if (creature.get_timed_effect(CreatureTimedEffect::LIGHTSPEED)) {
                buf = _("光速化 (+99)", "Lightspeed (+99)");
            } else {
                buf = fmt::format("({:+}{:+})", base_speed - tmp_speed, tmp_speed);
            }
        } else {
            buf = fmt::format(_("乗馬中 ({:+}{:+})", "Riding ({:+}{:+})"), base_speed - tmp_speed, tmp_speed);
        }

        if (tmp_speed > 0) {
            attr = TERM_YELLOW;
        } else {
            attr = TERM_VIOLET;
        }
    } else {
        if (!creature.get_riding()) {
            buf = fmt::format("({:+})", base_speed);
        } else {
            buf = fmt::format(_("乗馬中 ({:+})", "Riding ({:+})"), base_speed);
        }
    }

    display_player_one_line(ENTRY_SPEED, buf, attr);
    display_player_one_line(ENTRY_LEVEL, fmt::format("{}", creature.get_level()), TERM_L_GREEN);
}

/*!
 * @brief プレイヤーの現在経験値・最大経験値・次のレベルまでに必要な経験値を表示する
 * @param creature クリーチャーへの参照
 * @details モンスターは経験値テーブルを持たないため、次レベル経験値は表示しない
 * (level == 0 のとき player_exp[level - 1] が配列範囲外となるのを防ぐ)。
 */
static void display_player_exp(CreatureEntity &creature)
{
    CreatureRace pr(&creature);
    int e = pr.equals(PlayerRaceType::ANDROID) ? ENTRY_EXP_ANDR : ENTRY_CUR_EXP;
    if (creature.get_exp() >= creature.get_max_exp()) {
        display_player_one_line(e, fmt::format("{}", creature.get_exp()), TERM_L_GREEN);
    } else {
        display_player_one_line(e, fmt::format("{}", creature.get_exp()), TERM_YELLOW);
    }

    if (!pr.equals(PlayerRaceType::ANDROID)) {
        display_player_one_line(ENTRY_MAX_EXP, fmt::format("{}", creature.get_max_exp()), TERM_L_GREEN);
    }

    e = pr.equals(PlayerRaceType::ANDROID) ? ENTRY_EXP_TO_ADV_ANDR : ENTRY_EXP_TO_ADV;

    if (!creature.is_player() || creature.get_level() <= 0) {
        // モンスター (または無効レベル) は player_exp テーブルを参照できない
        display_player_one_line(e, "-----", TERM_L_GREEN);
        return;
    }

    if (creature.get_level() >= PY_MAX_LEVEL) {
        display_player_one_line(e, "*****", TERM_L_GREEN);
    } else {
        const auto exp = calc_next_level_exp(creature.get_level(), creature.expfact, pr.equals(PlayerRaceType::ANDROID));
        display_player_one_line(e, fmt::format("{}", exp), TERM_L_GREEN);
    }
}

/*!
 * @brief ゲーム内の経過時間を表示する
 * @param creature クリーチャーへの参照
 * @details fmt をstring で受けているのはClang対策
 */
static void display_playtime_in_game(CreatureEntity &creature)
{
    const auto &[day, hour, min] = AngbandWorld::get_instance().extract_date_time(InnerGameData::get_instance().get_start_race());
    const auto is_days_countable = day < MAX_DAYS;
    const auto mes = is_days_countable ? fmt::format(_("{}日目 {:2}:{:02}", "Day {} {:2}:{:02}"), day, hour, min) : fmt::format(_("*****日目 {:2}:{:02}", "Day ***** {:2}:{:02}"), hour, min);
    display_player_one_line(ENTRY_DAY, mes, TERM_L_GREEN);
    display_player_one_line(ENTRY_WORLD_COLLAPSE, fmt::format("{:3}.{:06}%", wc_ptr->collapse_degree / 1000000, wc_ptr->collapse_degree % 1000000), TERM_L_GREEN);

    if (creature.hp >= creature.maxhp) {
        display_player_one_line(ENTRY_HP, fmt::format("{:4}/{:4}", creature.hp, creature.maxhp), TERM_L_GREEN);
    } else if (creature.hp > (creature.maxhp * hitpoint_warn) / 10) {
        display_player_one_line(ENTRY_HP, fmt::format("{:4}/{:4}", creature.hp, creature.maxhp), TERM_YELLOW);
    } else {
        display_player_one_line(ENTRY_HP, fmt::format("{:4}/{:4}", creature.hp, creature.maxhp), TERM_RED);
    }

    // SP は常に表示する。max_mp <= 0 のクリーチャー（多くのモンスター等）は
    // 生成時に max_mp/current_mp とも 0 で初期化済みのため 0/0 と表示する。
    if (creature.get_max_mp() <= 0) {
        display_player_one_line(ENTRY_SP, fmt::format("{:4}/{:4}", creature.get_current_mp(), creature.get_max_mp()), TERM_SLATE);
    } else if (creature.get_current_mp() >= creature.get_max_mp()) {
        display_player_one_line(ENTRY_SP, fmt::format("{:4}/{:4}", creature.get_current_mp(), creature.get_max_mp()), TERM_L_GREEN);
    } else if (creature.get_current_mp() > (creature.get_max_mp() * mana_warn) / 10) {
        display_player_one_line(ENTRY_SP, fmt::format("{:4}/{:4}", creature.get_current_mp(), creature.get_max_mp()), TERM_YELLOW);
    } else {
        display_player_one_line(ENTRY_SP, fmt::format("{:4}/{:4}", creature.get_current_mp(), creature.get_max_mp()), TERM_RED);
    }
}

/*!
 * @brief プレイヤーステータス表示の中央部分を表示するサブルーチン
 * @param creature クリーチャーへの参照
 * Prints the following information on the screen.
 */
void display_player_middle(CreatureEntity &creature)
{
    if (creature.is_player()) {
        if (can_use_monster_blows_as_player(creature)) {
            // モンスタープレイで素手のときは、両手の打撃修正の代わりに種族の打撃を並べる
            auto entry = ENTRY_MONSTER_BLOW1;
            for (const auto &summary : describe_monster_blows_as_player(creature)) {
                display_player_one_line(entry++, fmt::format("{} {}", summary.method, summary.damage), TERM_L_BLUE);
            }
        } else {
            if (can_attack_with_main_hand(creature)) {
                display_player_melee_bonus(creature, 0, left_hander ? ENTRY_LEFT_HAND1 : ENTRY_RIGHT_HAND1);
            }

            display_sub_hand(creature);
        }
        display_bow_hit_damage(creature);
        display_shoot_magnification(creature);
    }
    display_player_one_line(ENTRY_BASE_AC, fmt::format("[{},{:+}]", creature.get_dis_ac(), creature.get_dis_to_a()), TERM_L_BLUE);

    int base_speed = creature.get_speed() - 110;
    if (creature.get_action() == ACTION_SEARCH) {
        base_speed += 10;
    }

    TERM_COLOR attr = decide_speed_color(creature, base_speed);
    int tmp_speed = calc_temporary_speed(creature);
    display_player_speed(creature, attr, base_speed, tmp_speed);
    display_player_exp(creature);
    display_player_one_line(ENTRY_GOLD, fmt::format("{}", creature.get_au()), TERM_L_GREEN);
    display_playtime_in_game(creature);
    display_player_one_line(ENTRY_PLAY_TIME, AngbandWorld::get_instance().format_real_playtime(), TERM_L_GREEN);
}
