/*!
 * @file monster-attack-lose.cpp
 * @brief 病気や能力低下を与えるモンスターの打撃の処理
 */

#include "monster-attack/monster-attack-lose.h"
#include "mind/mind-mirror-master.h"
#include "monster-attack/monster-attack-player.h"
#include "monster-attack/monster-attack-status.h"
#include "player-base/player-race.h"
#include "player/player-damage.h"
#include "player/player-status-flags.h"
#include "player/player-status-resist.h"
#include "status/bad-status-setter.h"
#include "status/base-status.h"
#include "status/element-resistance.h"
#include "status/poison-resistance-checker.h"
#include "system/creature-entity.h"
#include "view/display-messages.h"

/*!
 * @brief 病気ダメージを計算する (毒耐性があれば、(1d4 + 4) / 9になる。二重耐性なら更に(1d4 + 4) / 9)
 * @param creature クリーチャーへの参照
 * @param monap_ptr モンスターからプレイヤーへの直接攻撃構造体への参照ポインタ
 * @details 10% (毒の一次耐性があれば4%、二重耐性ならば1.6%)の確率で耐久が低下し、更に1/10の確率で永久低下する
 */
void calc_blow_disease(CreatureEntity &creature, MonsterAttackPlayer *monap_ptr)
{
    if (creature.has_resist_pois()) {
        monap_ptr->damage = monap_ptr->damage * (randint1(4) + 4) / 9;
    }

    if (is_oppose_pois(creature)) {
        monap_ptr->damage = monap_ptr->damage * (randint1(4) + 4) / 9;
    }

    monap_ptr->total_damage += take_hit(creature, DAMAGE_ATTACK, monap_ptr->damage, monap_ptr->ddesc);
    if (creature.is_dead() || check_multishadow(creature)) {
        return;
    }

    if (!PoisonResistanceChecker::has_resistance(creature) && BadStatusSetter(creature).mod_poison(randint1(monap_ptr->rlev) + 5)) {
        monap_ptr->obvious = true;
    }

    bool disease_possibility = randint1(100) > calc_nuke_damage_rate(creature);
    if (disease_possibility || (randint1(100) > 10) || CreatureRace(&creature).equals(PlayerRaceType::ANDROID)) {
        return;
    }

    bool perm = one_in_(10);
    if (dec_stat(creature, A_CON, randint1(10), perm)) {
        msg_print(_("病があなたを蝕んでいる気がする。", "You feel sickly."));
        monap_ptr->obvious = true;
    }
}

/*!
 * @brief 能力値を 1 つ下げる打撃のダメージを計算する (維持があれば、(1d4 + 4) / 9になる)
 * @param creature クリーチャーへの参照
 * @param monap_ptr モンスターからプレイヤーへの直接攻撃構造体への参照ポインタ
 * @param stat 下げる能力値の種類
 */
void calc_blow_lose_stat(CreatureEntity &creature, MonsterAttackPlayer *monap_ptr, int stat)
{
    if (has_sustain_stat(creature, stat)) {
        monap_ptr->damage = monap_ptr->damage * (randint1(4) + 4) / 9;
    }

    monap_ptr->total_damage += take_hit(creature, DAMAGE_ATTACK, monap_ptr->damage, monap_ptr->ddesc);
    if (creature.is_dead() || check_multishadow(creature)) {
        return;
    }

    if (do_dec_stat(creature, stat)) {
        monap_ptr->obvious = true;
    }
}

/*!
 * @brief 全能力低下ダメージを計算する (維持があれば、1つに付き-3%軽減する)
 * @param creature クリーチャーへの参照
 * @param monap_ptr モンスターからプレイヤーへの直接攻撃構造体への参照ポインタ
 */
void calc_blow_lose_all(CreatureEntity &creature, MonsterAttackPlayer *monap_ptr)
{
    int damage_ratio = 100;
    for (int stat = A_STR; stat < A_MAX; stat++) {
        if (has_sustain_stat(creature, stat)) {
            damage_ratio -= 3;
        }
    }

    monap_ptr->damage = monap_ptr->damage * damage_ratio / 100;
    monap_ptr->total_damage += take_hit(creature, DAMAGE_ATTACK, monap_ptr->damage, monap_ptr->ddesc);
    if (creature.is_dead() || check_multishadow(creature)) {
        return;
    }

    process_lose_all_attack(creature, monap_ptr);
}
