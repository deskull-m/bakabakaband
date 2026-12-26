/*!
 * @file monster-ability-caster.cpp
 * @brief モンスター化したプレイヤーが種族固有能力 (ability_flags) を行使する処理の実装
 */

#include "mind/monster-ability-caster.h"
#include "action/action-limited.h"
#include "avatar/avatar.h"
#include "blue-magic/blue-magic-caster.h"
#include "blue-magic/learnt-power-getter.h"
#include "core/asking-player.h"
#include "game-option/disturbance-options.h"
#include "game-option/input-options.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "monster-race/race-ability-mask.h"
#include "mspell/monster-power-table.h"
#include "mspell/mspell-checker.h"
#include "player-status/player-energy.h"
#include "racial/racial-util.h"
#include "realm/realm-types.h"
#include "spell/spell-info.h"
#include "status/bad-status-setter.h"
#include "status/base-status.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "term/screen-processor.h"
#include "util/enum-converter.h"
#include "view/display-messages.h"
#include <vector>

namespace {
/*!
 * @brief プレイヤーの現在 monrace から発動可能な能力一覧を収集する
 * @details monster_powers (青魔法として扱える能力テーブル) に存在し、かつ
 *          monrace.ability_flags が立っている能力のみを castable とみなす。
 */
std::vector<MonsterAbilityType> collect_usable_abilities(const CreatureEntity &creature)
{
    std::vector<MonsterAbilityType> abilities;
    const auto &ability_flags = creature.get_monrace().ability_flags;
    for (const auto &[ability, _] : monster_powers) {
        if (ability_flags.has(ability)) {
            abilities.push_back(ability);
        }
    }
    return abilities;
}
}

std::vector<MonsterAbilityType> collect_monster_abilities(const CreatureEntity &creature)
{
    if (creature.get_r_idx() == MonraceId::PLAYER) {
        return {};
    }
    return collect_usable_abilities(creature);
}

int calc_monster_ability_mana(CreatureEntity &creature, MonsterAbilityType ability)
{
    return mod_need_mana(creature, monster_powers.at(ability).smana, 0, RealmType::NONE);
}

PERCENTAGE calc_monster_ability_failure(CreatureEntity &creature, MonsterAbilityType ability)
{
    return calculate_blue_magic_failure_probability(creature, monster_powers.at(ability), calc_monster_ability_mana(creature, ability));
}

int make_monster_ability_racial_number(MonsterAbilityType ability)
{
    return static_cast<int>(RC_IDX_MONSTER_ABILITY_BASE) - enum2i(ability);
}

tl::optional<MonsterAbilityType> parse_monster_ability_racial_number(int number)
{
    if (number > RC_IDX_MONSTER_ABILITY_BASE) {
        return tl::nullopt;
    }
    return i2enum<MonsterAbilityType>(static_cast<int>(RC_IDX_MONSTER_ABILITY_BASE) - number);
}

bool use_monster_ability(CreatureEntity &creature, MonsterAbilityType ability)
{
    if (cmd_limit_confused(creature)) {
        return false;
    }

    if (!spell_is_inate(ability) && cmd_limit_anti_magic_terrain(creature)) {
        return false;
    }

    const auto &power = monster_powers.at(ability);
    const auto need_mana = calc_monster_ability_mana(creature, ability);
    if (need_mana > creature.get_current_mp()) {
        msg_print(_("ＭＰが足りません。", "You do not have enough mana to use this power."));
        if (!over_exert) {
            return false;
        }

        if (!input_check(_("それでも挑戦しますか? ", "Attempt it anyway? "))) {
            return false;
        }
    }

    const auto chance = calculate_blue_magic_failure_probability(creature, power, need_mana);
    if (evaluate_percent(chance)) {
        if (flush_failure) {
            flush();
        }

        msg_print(_("うまく能力を行使できなかった。", "You failed to concentrate hard enough!"));
        sound(SoundKind::FAIL);
        if (RF_ABILITY_SUMMON_MASK.has(ability)) {
            cast_learned_spell(creature, ability, false);
        }
    } else {
        sound(SoundKind::ZAP);
        if (!cast_learned_spell(creature, ability, true)) {
            return false;
        }
    }

    if (need_mana <= creature.get_current_mp()) {
        creature.sub_current_mp(need_mana);
    } else {
        const int oops = need_mana;
        creature.set_current_mp(0);
        creature.current_mp_frac = 0;
        msg_print(_("精神を集中しすぎて気を失ってしまった！", "You faint from the effort!"));
        (void)BadStatusSetter(creature).mod_paralysis(roll_spell_over_exertion_duration(oops));
        chg_virtue(creature, Virtue::KNOWLEDGE, -10);
        if (one_in_(2)) {
            const auto perm = one_in_(4);
            msg_print(_("体を悪くしてしまった！", "You have damaged your health!"));
            (void)dec_stat(creature, A_CON, 15 + randint1(10), perm);
        }
    }

    PlayerEnergy(creature).set_player_turn_energy(100);
    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(MainWindowRedrawingFlag::MP);
    static constexpr auto flags = {
        SubWindowRedrawingFlag::PLAYER,
        SubWindowRedrawingFlag::SPELL,
    };
    dur.set_flags(flags);
    return true;
}
