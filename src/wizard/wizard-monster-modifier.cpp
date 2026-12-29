/*!
 * @file wizard-monster-modifier.cpp
 * @brief モンスター設定のデバッグメニュー
 * @details 生成・召喚・時限効果の付与をまとめたサブメニュー。cmd-wizard.cpp の m から開く。
 */

#include "wizard/wizard-monster-modifier.h"
#include "core/asking-player.h"
#include "io/input-key-requester.h"
#include "system/creature-timed-effect-types.h"
#include "system/enums/monrace/monrace-id.h"
#include "term/screen-processor.h"
#include "util/enum-converter.h"
#include "util/int-char-converter.h"
#include "view/display-messages.h"
#include "wizard/wizard-monster-timed-effect.h"
#include "wizard/wizard-monster-unique.h"
#include "wizard/wizard-spells.h"
#include <algorithm>
#include <array>
#include <sstream>
#include <string>
#include <tuple>

/*!
 * @brief モンスター設定コマンド一覧表
 */
constexpr std::array wizard_monster_modifier_menu_table = {
    std::make_tuple('a', _("睡眠を付与", "Grant sleep")),
    std::make_tuple('A', _("睡眠を解除", "Clear sleep")),
    std::make_tuple('b', _("加速を付与", "Grant acceleration")),
    std::make_tuple('B', _("加速を解除", "Clear acceleration")),
    std::make_tuple('c', _("減速を付与", "Grant deceleration")),
    std::make_tuple('C', _("減速を解除", "Clear deceleration")),
    std::make_tuple('d', _("朦朧を付与", "Grant stun")),
    std::make_tuple('D', _("朦朧を解除", "Clear stun")),
    std::make_tuple('e', _("混乱を付与", "Grant confusion")),
    std::make_tuple('E', _("混乱を解除", "Clear confusion")),
    std::make_tuple('f', _("恐怖を付与", "Grant fear")),
    std::make_tuple('F', _("恐怖を解除", "Clear fear")),
    std::make_tuple('g', _("無敵を付与", "Grant invulnerability")),
    std::make_tuple('G', _("無敵を解除", "Clear invulnerability")),
    std::make_tuple('h', _("モンスターの群れ生成", "Summon monsters")),
    std::make_tuple('i', _("指定モンスター生成", "Summon target monster")),
    std::make_tuple('j', _("指定モンスターをペットとして生成", "Summon target monster as pet")),
    std::make_tuple('k', _("指定モンスターをクローンとして生成", "Summon target monster as clone")),
    std::make_tuple('l', _("フロア相当のモンスター生成", "Generate monsters for this floor")),
    std::make_tuple('L', _("フロア相当のモンスター召喚", "Summon monsters for this floor")),
    std::make_tuple('m', _("フロア相当のユニーク生成", "Generate unique monsters for this floor")),
    std::make_tuple('M', _("フロア相当のユニーク召喚", "Summon unique monsters for this floor")),
};

/*!
 * @brief モンスター設定コマンドの一覧を表示する
 */
static void display_wizard_monster_modifier_menu()
{
    for (auto y = 1U; y <= wizard_monster_modifier_menu_table.size(); y++) {
        term_erase(14, y, 64);
    }

    int r = 1;
    int c = 15;
    for (const auto &[symbol, desc] : wizard_monster_modifier_menu_table) {
        std::stringstream ss;
        ss << symbol << ") " << desc;
        put_str(ss.str(), r++, c);
    }
}

/*!
 * @brief 繰り返し回数を 1〜999 に収めて返す
 */
static int modifier_repeat_count()
{
    const auto requested = command_arg == 0 ? 1 : static_cast<int>(command_arg);
    return std::clamp(requested, 1, 999);
}

/*!
 * @brief モンスターのデバッグサブメニューの入力を受け付ける
 * @param creature クリーチャーへの参照
 */
void wizard_monster_modifier(CreatureEntity &creature)
{
    screen_save();
    display_wizard_monster_modifier_menu();

    const auto command = input_command("Monster Command: ");
    const auto cmd = command.value_or(ESCAPE);
    screen_load();

    switch (cmd) {
    case ESCAPE:
    case ' ':
    case '\n':
    case '\r':
        break;
    case 'a':
        grant_monster_timed_effect(creature, CreatureTimedEffect::SLEEP_OR_PARALYSIS, false);
        break;
    case 'A':
        grant_monster_timed_effect(creature, CreatureTimedEffect::SLEEP_OR_PARALYSIS, true);
        break;
    case 'b':
        grant_monster_timed_effect(creature, CreatureTimedEffect::ACCELERATION, false);
        break;
    case 'B':
        grant_monster_timed_effect(creature, CreatureTimedEffect::ACCELERATION, true);
        break;
    case 'c':
        grant_monster_timed_effect(creature, CreatureTimedEffect::DECELERATION, false);
        break;
    case 'C':
        grant_monster_timed_effect(creature, CreatureTimedEffect::DECELERATION, true);
        break;
    case 'd':
        grant_monster_timed_effect(creature, CreatureTimedEffect::STUN, false);
        break;
    case 'D':
        grant_monster_timed_effect(creature, CreatureTimedEffect::STUN, true);
        break;
    case 'e':
        grant_monster_timed_effect(creature, CreatureTimedEffect::CONFUSION, false);
        break;
    case 'E':
        grant_monster_timed_effect(creature, CreatureTimedEffect::CONFUSION, true);
        break;
    case 'f':
        grant_monster_timed_effect(creature, CreatureTimedEffect::FEAR, false);
        break;
    case 'F':
        grant_monster_timed_effect(creature, CreatureTimedEffect::FEAR, true);
        break;
    case 'g':
        grant_monster_timed_effect(creature, CreatureTimedEffect::INVULNERABILITY, false);
        break;
    case 'G':
        grant_monster_timed_effect(creature, CreatureTimedEffect::INVULNERABILITY, true);
        break;
    case 'h':
        wiz_summon_horde(creature);
        break;
    case 'i':
        wiz_summon_specific_monster(creature, i2enum<MonraceId>(command_arg));
        break;
    case 'j':
        wiz_summon_pet(creature, i2enum<MonraceId>(command_arg));
        break;
    case 'k':
        wiz_summon_clone(creature, i2enum<MonraceId>(command_arg));
        break;
    case 'l':
        wiz_generate_random_monster(creature, modifier_repeat_count());
        break;
    case 'L':
        wiz_summon_random_monster(creature, modifier_repeat_count());
        break;
    case 'm':
        place_floor_unique_monsters(creature, UniqueMonsterPlacement::GENERATE);
        break;
    case 'M':
        place_floor_unique_monsters(creature, UniqueMonsterPlacement::SUMMON);
        break;
    default:
        msg_print("That is not a valid debug command.");
        break;
    }
}
