/*!
 * @file wizard-monster-timed-effect.cpp
 * @brief デバッグコマンドからモンスターへ時限効果を付ける
 */

#include "wizard/wizard-monster-timed-effect.h"
#include "core/asking-player.h"
#include "effect/effect-characteristics.h"
#include "locale/language-switcher.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "target/projection-path-calculator.h"
#include "target/target-getter.h"
#include "target/target-preparation.h"
#include "view/display-messages.h"
#include <fmt/format.h>
#include <stdexcept>
#include <string>
#include <tl/optional.hpp>

namespace {

constexpr int effect_turn_minimum = 0;
constexpr int effect_turn_maximum = 100000;
constexpr int effect_turn_default = 100;

/*!
 * @brief 時限効果のターン数を尋ねる
 * @return 0 から 100000。空欄のリターンは 100。ESC なら無効
 */
tl::optional<int> ask_effect_turns()
{
    const auto prompt = fmt::format(_("ターン数({}-{}): ", "Turns ({}-{}): "), effect_turn_minimum, effect_turn_maximum);
    const auto width = static_cast<int>(std::to_string(effect_turn_maximum).length());
    while (true) {
        const auto input = input_string(prompt, width, std::to_string(effect_turn_default), false);
        if (!input) {
            return tl::nullopt;
        }

        if (input->empty()) {
            return effect_turn_default;
        }

        try {
            const auto turns = std::stoi(*input);
            if ((turns < effect_turn_minimum) || (turns > effect_turn_maximum)) {
                msg_print(_("{}から{}の間で指定して下さい。", "It must be between {} to {}."), effect_turn_minimum, effect_turn_maximum);
                continue;
            }

            return turns;
        } catch (const std::invalid_argument &) {
            msg_print(_("数値を入力して下さい。", "Please input numeric value."));
        } catch (const std::out_of_range &) {
            msg_print(_("入力可能な数値の範囲を超えています。", "Input value overflows the maximum number."));
        }
    }
}

/*!
 * @brief 射撃と同じ射線上で、最初に当たる視界内のモンスターを返す
 * @param creature プレイヤーへの参照
 * @param dir 射撃と同じ方向またはターゲット
 * @return モンスター番号。いないときは無効
 */
tl::optional<int> find_aimed_monster(CreatureEntity &creature, const Direction &dir)
{
    const auto &floor = *creature.get_floor();
    const auto p_pos = creature.get_position();
    const auto range = AngbandSystem::get_instance().get_max_range();
    const auto pos_target = dir.get_target_position(p_pos, range);
    if (pos_target == p_pos) {
        return tl::nullopt;
    }

    const ProjectionPath path(floor, range, p_pos, p_pos, pos_target, PROJECT_STOP);
    for (const auto &pos : path) {
        if (pos == p_pos) {
            continue;
        }

        const auto &grid = floor.get_grid(pos);
        if (!grid.has_monster()) {
            continue;
        }

        if (!target_able(creature, grid.m_idx)) {
            return tl::nullopt;
        }

        return grid.m_idx;
    }

    return tl::nullopt;
}

}

/*!
 * @brief メニューやメッセージに出す時限効果の名前を返す
 * @param effect 時限効果
 * @return 効果名
 */
std::string_view monster_timed_effect_label(const CreatureTimedEffect effect)
{
    switch (effect) {
    case CreatureTimedEffect::SLEEP_OR_PARALYSIS:
        return _("睡眠", "sleep");
    case CreatureTimedEffect::ACCELERATION:
        return _("加速", "acceleration");
    case CreatureTimedEffect::DECELERATION:
        return _("減速", "deceleration");
    case CreatureTimedEffect::STUN:
        return _("朦朧", "stun");
    case CreatureTimedEffect::CONFUSION:
        return _("混乱", "confusion");
    case CreatureTimedEffect::FEAR:
        return _("恐怖", "fear");
    case CreatureTimedEffect::INVULNERABILITY:
        return _("無敵", "invulnerability");
    default:
        return _("時限効果", "timed effect");
    }
}

/*!
 * @brief 時限効果を付けた結果のメッセージを作る
 * @param monster_name 対象の名前
 * @param effect 設定した時限効果
 * @param turns 設定後の残りターン
 * @return 効果名と残りターンを含む文
 */
std::string format_monster_timed_effect_message(const std::string_view monster_name, const CreatureTimedEffect effect, const int turns)
{
    return fmt::format(_("{0}の{1}を{2}ターンにした。", "{0}: {1} is now {2}."), monster_name, monster_timed_effect_label(effect), turns);
}

/*!
 * @brief 視界内のモンスター 1 体へ時限効果を付ける
 * @param creature プレイヤーへの参照
 * @param effect 付与または解除する効果
 * @param clears 真なら残りターンを 0 にする
 * @details 耐性に関係なく設定する。無敵を 0 にしても行動エネルギーは進めない。HP は変えない。
 */
void grant_monster_timed_effect(CreatureEntity &creature, const CreatureTimedEffect effect, const bool clears)
{
    int turns = 0;
    if (!clears) {
        const auto input = ask_effect_turns();
        if (!input) {
            return;
        }

        turns = *input;
    }

    const auto dir = get_aim_dir(creature);
    if (!dir) {
        return;
    }

    const auto m_idx = find_aimed_monster(creature, dir);
    if (!m_idx) {
        msg_print(_("その方向に視界内のモンスターはいない。", "There is no monster in sight in that direction."));
        return;
    }

    auto &floor = *creature.get_floor();
    auto &monster = floor.m_list[*m_idx];
    monster.set_timed_effect(effect, static_cast<short>(turns));
    const auto remaining = monster.get_timed_effect(effect);
    const auto name = monster_desc(creature, monster, MD_WRONGDOER_NAME);
    msg_print(format_monster_timed_effect_message(name, effect, remaining));
}
