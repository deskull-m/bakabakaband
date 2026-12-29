#include "effect/effect-player-resist-hurt.h"
#include "artifact/fixed-art-types.h"
#include "blue-magic/blue-magic-checker.h"
#include "combat/ac-damage-reduction.h"
#include "combat/attack-accuracy.h"
#include "core/window-redrawer.h"
#include "effect/effect-player.h"
#include "hpmp/hp-mp-processor.h"
#include "inventory/inventory-damage.h"
#include "inventory/inventory-slot-types.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "mind/mind-mirror-master.h"
#include "monster-attack/monster-attack-table.h"
#include "mutation/mutation-investor-remover.h"
#include "object-enchant/object-curse.h"
#include "object/object-broken.h"
#include "player-base/player-race.h"
#include "player-info/race-info.h"
#include "player/player-damage.h"
#include "player/player-status-flags.h"
#include "player/player-status-resist.h"
#include "spell-kind/spells-equipment.h"
#include "spell-kind/spells-teleport.h"
#include "spell/spells-status.h"
#include "status/bad-status-setter.h"
#include "status/base-status.h"
#include "status/element-resistance.h"
#include "status/experience.h"
#include "status/shape-changer.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/item-entity.h"
#include "system/player-type-definition.h"
#include "util/enum-converter.h"
#include "view/display-messages.h"
#include "world/world.h"

// 毒を除く4元素.
void effect_player_elements(
    CreatureEntity &creature, EffectPlayerType *ep_ptr, std::string_view attack_message, int (*damage_func)(CreatureEntity &, int, std::string_view, bool))
{
    if (creature.is_blind()) {
        msg_print(attack_message);
    }

    ep_ptr->get_damage = (*damage_func)(creature, ep_ptr->dam, ep_ptr->killer, false);
}

void effect_player_poison(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    bool double_resist = is_oppose_pois(creature);
    if (creature.is_blind()) {
        msg_print(_("毒で攻撃された！", "You are hit by poison!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_pois_damage_rate(creature) / 100;

    if ((!(double_resist || creature.has_resist_pois())) && one_in_(CHANCE_ABILITY_SCORE_DECREASE) && !check_multishadow(creature)) {
        do_dec_stat(creature, A_CON);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);

    if (!(double_resist || creature.has_resist_pois()) && !check_multishadow(creature)) {
        (void)BadStatusSetter(creature).mod_poison(randint0(ep_ptr->dam) + 10);
    }
}

void effect_player_nuke(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    bool double_resist = is_oppose_pois(creature);
    if (creature.is_blind()) {
        msg_print(_("放射能で攻撃された！", "You are hit by radiation!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_nuke_damage_rate(creature) / 100;

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
    if ((double_resist || creature.has_resist_pois()) || check_multishadow(creature)) {
        return;
    }

    (void)BadStatusSetter(creature).mod_poison(randint0(ep_ptr->dam) + 10);
    if (one_in_(5)) { /* 6 */
        msg_print(_("奇形的な変身を遂げた！", "You undergo a freakish metamorphosis!"));
        if (one_in_(4)) { /* 4 */
            do_poly_self(creature);
        } else {
            status_shuffle(creature);
        }
    }

    if (one_in_(6)) {
        inventory_damage(creature, BreakerAcid(), 2);
    }
}

void effect_player_missile(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何かで攻撃された！", "You are hit by something!"));
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

/*!
 * @brief 物理的な爆発 (モンスターの自爆) によるダメージを与える
 * @details 物理的な打撃と同じく AC で軽減する
 */
void effect_player_explosion(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    ep_ptr->dam = reduce_damage_by_ac(ep_ptr->dam, creature.get_ac());
    effect_player_missile(creature, ep_ptr);
}

void effect_player_holy_fire(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何かで攻撃された！", "You are hit by something!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_holy_fire_damage_rate(creature, CALC_RAND) / 100;

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_hell_fire(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何かで攻撃された！", "You are hit by something!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_hell_fire_damage_rate(creature, CALC_RAND) / 100;

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

/*!
 * @brief モンスターの射撃がプレイヤーに命中したかを AC で判定する
 * @details 打撃の HURT と同じ基本命中値を使い、装備している弓の命中修正を加える。
 */
static bool check_hit_arrow(CreatureEntity &creature, const EffectPlayerType &effect)
{
    if (!effect.m_ptr) {
        return true;
    }

    auto power = mbe_info[enum2i(RaceBlowEffectType::HURT)].power;
    const auto &bow = effect.m_ptr->inventory[INVEN_BOW];
    if (bow && bow->is_valid() && (bow->bi_key.tval() == ItemKindType::BOW)) {
        power += bow->to_h;
    }

    return check_hit_from_monster_to_player(creature, power, effect.rlev, effect.m_ptr->get_remaining_stun());
}

/*!
 * @brief 射撃が外れた時の処理。落馬や変わり身が起きないようダメージも 0 にする
 */
static void miss_arrow(EffectPlayerType *ep_ptr)
{
    sound(SoundKind::MISS);
    ep_ptr->dam = 0;
}

void effect_player_arrow(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        if (!check_hit_arrow(creature, *ep_ptr)) {
            miss_arrow(ep_ptr);
            msg_print(_("何かが体をかすめた。", "Something whizzes past you."));
            return;
        }

        ep_ptr->dam = reduce_damage_by_high_ac(ep_ptr->dam, creature.get_ac());
        sound(SoundKind::SHOOT_HIT);
        msg_print(_("何か鋭いもので攻撃された！", "You are hit by something sharp!"));
        ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
        return;
    }

    if (has_invuln_arrow(creature)) {
        msg_print(_("矢を斬り捨てた！", "You cut down the arrow!"));
        return;
    }

    if (creature.is_tough() && one_in_(100 / (2 + creature.get_level()))) {
        msg_print(_("灘神影流、弾丸すべり！", "Bullet slipping of Nada-Shinkage-Arts!"));
        return;
    }

    if (!check_hit_arrow(creature, *ep_ptr)) {
        miss_arrow(ep_ptr);
        msg_print(_("矢は当たらなかった。", "The arrow misses you."));
        return;
    }

    ep_ptr->dam = reduce_damage_by_high_ac(ep_ptr->dam, creature.get_ac());
    sound(SoundKind::SHOOT_HIT);
    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_plasma(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何かとても熱いもので攻撃された！", "You are hit by something *HOT*!"));
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);

    if (!creature.has_resist_sound() && !check_multishadow(creature)) {
        const auto plus_stun = randnum1<short>((ep_ptr->dam > 40) ? 35 : (ep_ptr->dam * 3 / 4 + 5));
        (void)BadStatusSetter(creature).mod_stun(plus_stun);
    }

    if (!(creature.has_resist_fire() || is_oppose_fire(creature) || creature.has_immune_fire())) {
        inventory_damage(creature, BreakerAcid(), 3);
    }
}

/*!
 * @brief 地獄属性によるダメージを受ける
 * @param creature クリーチャーへの参照
 * @param em_ptr プレイヤー効果情報への参照ポインタ
 * @details
 * 幽霊は回復する。追加効果で経験値吸収。
 */

void effect_player_nether(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("地獄の力で攻撃された！", "You are hit by nether forces!"));
    }

    bool evaded = check_multishadow(creature);

    if (CreatureRace(&creature).equals(PlayerRaceType::SPECTRE)) {
        if (!evaded) {
            hp_player(creature, ep_ptr->dam / 4);
        }
        ep_ptr->get_damage = 0;
        return;
    }

    ep_ptr->dam = ep_ptr->dam * calc_nether_damage_rate(creature, CALC_RAND) / 100;

    if (!creature.has_resist_neth() && !evaded) {
        drain_exp(creature, 200 + (creature.get_exp() / 100), 200 + (creature.get_exp() / 1000), 75);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

/*!
 * @brief 水流属性によるダメージを受ける
 * @param creature クリーチャーへの参照
 * @param em_ptr プレイヤー効果情報への参照ポインタ
 * @details
 * 追加効果で朦朧と混乱、冷気同様のインベントリ破壊。
 */
void effect_player_water(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何か湿ったもので攻撃された！", "You are hit by something wet!"));
    }

    if (check_multishadow(creature)) {
        ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
        return;
    }

    ep_ptr->dam = ep_ptr->dam * calc_water_damage_rate(creature, CALC_RAND) / 100;

    BIT_FLAGS has_res_water = creature.has_resist_water();
    BadStatusSetter bss(creature);
    if (!check_multishadow(creature)) {
        if (!creature.has_resist_sound() && !has_res_water) {
            (void)bss.mod_stun(randnum1<short>(40));
        }

        if (!creature.has_resist_conf() && !has_res_water) {
            (void)bss.mod_confusion(randint1(5) + 5);
        }

        if (one_in_(5) && !has_res_water) {
            inventory_damage(creature, BreakerCold(), 3);
        }
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_chaos(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("無秩序の波動で攻撃された！", "You are hit by a wave of anarchy!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_chaos_damage_rate(creature, CALC_RAND) / 100;
    if (check_multishadow(creature)) {
        ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
        return;
    }

    BadStatusSetter bss(creature);
    if (!creature.has_resist_conf() && !creature.has_resist_chaos()) {
        (void)bss.mod_confusion(randint0(20) + 10);
    }

    if (!creature.has_resist_chaos()) {
        (void)bss.mod_hallucination(randnum1<short>(10));
        if (one_in_(3)) {
            msg_print(_("あなたの身体はカオスの力で捻じ曲げられた！", "Your body is twisted by chaos!"));
            (void)gain_mutation(creature, 0);
        }
    }
    if (!creature.has_resist_neth() && !creature.has_resist_chaos()) {
        drain_exp(creature, 5000 + (creature.get_exp() / 100), 500 + (creature.get_exp() / 1000), 75);
    }

    if (!creature.has_resist_chaos() || one_in_(9)) {
        inventory_damage(creature, BreakerElec(), 2);
        inventory_damage(creature, BreakerFire(), 2);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_shards(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何か鋭いもので攻撃された！", "You are hit by something sharp!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_shards_damage_rate(creature, CALC_RAND) / 100;

    if (!creature.has_resist_shard() && !check_multishadow(creature)) {
        (void)BadStatusSetter(creature).mod_cut(static_cast<TIME_EFFECT>(ep_ptr->dam));
    }

    if (!creature.has_resist_shard() || one_in_(13)) {
        inventory_damage(creature, BreakerCold(), 2);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_sound(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("轟音で攻撃された！", "You are hit by a loud noise!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_sound_damage_rate(creature, CALC_RAND) / 100;

    if (!creature.has_resist_sound() && !check_multishadow(creature)) {
        const auto plus_stun = randnum1<short>((ep_ptr->dam > 90) ? 35 : (ep_ptr->dam / 3 + 5));
        (void)BadStatusSetter(creature).mod_stun(plus_stun);
    }

    if (!creature.has_resist_sound() || one_in_(13)) {
        inventory_damage(creature, BreakerCold(), 2);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_confusion(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何か混乱するもので攻撃された！", "You are hit by something puzzling!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_conf_damage_rate(creature, CALC_RAND) / 100;
    BadStatusSetter bss(creature);
    if (!creature.has_resist_conf() && !check_multishadow(creature)) {
        (void)bss.mod_confusion(randint1(20) + 10);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_disenchant(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何かさえないもので攻撃された！", "You are hit by something static!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_disenchant_damage_rate(creature, CALC_RAND) / 100;

    if (!creature.has_resist_disen() && !check_multishadow(creature)) {
        (void)apply_disenchant(creature, 0);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_nexus(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何か奇妙なもので攻撃された！", "You are hit by something strange!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_nexus_damage_rate(creature, CALC_RAND) / 100;

    if (!creature.has_resist_shard() && !check_multishadow(creature)) {
        apply_nexus(*ep_ptr->m_ptr, creature);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_force(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("運動エネルギーで攻撃された！", "You are hit by kinetic force!"));
    }
    if (!creature.has_resist_sound() && !check_multishadow(creature)) {
        (void)BadStatusSetter(creature).mod_stun(randnum1<short>(20));
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_rocket(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("爆発があった！", "There is an explosion!"));
    }

    BadStatusSetter bss(creature);
    if (!creature.has_resist_sound() && !check_multishadow(creature)) {
        (void)bss.mod_stun(randnum1<short>(20));
    }

    ep_ptr->dam = ep_ptr->dam * calc_rocket_damage_rate(creature, CALC_RAND) / 100;
    if (!creature.has_resist_shard() && !check_multishadow(creature)) {
        (void)bss.mod_cut((ep_ptr->dam / 2));
    }

    if (!creature.has_resist_shard() || one_in_(12)) {
        inventory_damage(creature, BreakerCold(), 3);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_inertial(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何か遅いもので攻撃された！", "You are hit by something slow!"));
    }

    if (!check_multishadow(creature)) {
        (void)BadStatusSetter(creature).mod_deceleration(randint0(4) + 4, false);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_lite(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    const auto is_blind = creature.is_blind();
    if (is_blind) {
        msg_print(_("何かで攻撃された！", "You are hit by something!"));
    }

    if (!is_blind && !creature.has_resist_lite() && !creature.has_resist_blind() && !check_multishadow(creature)) {
        (void)BadStatusSetter(creature).mod_blindness(randint1(5) + 2);
    }

    ep_ptr->dam = ep_ptr->dam * calc_lite_damage_rate(creature, CALC_RAND) / 100;

    CreatureRace race(&creature);
    if (race.life() == PlayerRaceLifeType::UNDEAD && race.tr_flags().has(TR_VUL_LITE)) {
        if (!check_multishadow(creature)) {
            msg_print(_("光で肉体が焦がされた！", "The light scorches your flesh!"));
        }
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);

    if (!creature.get_timed_effect(CreatureTimedEffect::WRAITH_FORM) || check_multishadow(creature)) {
        return;
    }

    creature.set_timed_effect(CreatureTimedEffect::WRAITH_FORM, 0);
    msg_print(_("閃光のため非物質的な影の存在でいられなくなった。", "The light forces you out of your incorporeal shadow form."));

    auto &dur = DeferredUpdateRequests::get_instance();
    dur.request_monster_update_and_map_redrawing();
    dur.set_flag(MainWindowRedrawingFlag::TIMED_EFFECT);
}

void effect_player_dark(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    const auto is_blind = creature.is_blind();
    if (is_blind) {
        msg_print(_("何かで攻撃された！", "You are hit by something!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_dark_damage_rate(creature, CALC_RAND) / 100;

    auto go_blind = !is_blind;
    go_blind &= !creature.has_resist_blind();
    go_blind &= !(creature.has_resist_dark() || creature.has_immune_dark());
    go_blind &= !check_multishadow(creature);

    if (go_blind) {
        (void)BadStatusSetter(creature).mod_blindness(randint1(5) + 2);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

static void effect_player_time_addition(CreatureEntity &creature)
{
    switch (randint1(10)) {
    case 1:
    case 2:
    case 3:
    case 4:
    case 5: {
        if (CreatureRace(&creature).equals(PlayerRaceType::ANDROID)) {
            break;
        }

        msg_print(_("人生が逆戻りした気がする。", "You feel like a chunk of the past has been ripped away."));
        lose_exp(creature, 100 + (creature.get_exp() / 100) * MON_DRAIN_LIFE);
        break;
    }
    case 6:
    case 7:
    case 8:
    case 9:
        msg_print(creature.decrease_ability_random());
        break;
    case 10:
        msg_print(creature.decrease_ability_all());
        break;
    }
}

/*!
 * @brief 時間逆転属性によるダメージを受ける
 * @param creature クリーチャーへの参照
 * @param em_ptr プレイヤー効果情報への参照ポインタ
 */
void effect_player_time(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("過去からの衝撃に攻撃された！", "You are hit by a blast from the past!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_time_damage_rate(creature, CALC_RAND) / 100;

    bool evaded = check_multishadow(creature);

    if (creature.has_resist_time() && !evaded) {
        msg_print(_("時間が通り過ぎていく気がする。", "You feel as if time is passing you by."));
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);

    if (!creature.has_resist_time() && !evaded) {
        effect_player_time_addition(creature);
    }
}

void effect_player_gravity(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何か重いもので攻撃された！", "You are hit by something heavy!"));
    }

    msg_print(_("周辺の重力がゆがんだ。", "Gravity warps around you."));

    if (!check_multishadow(creature)) {
        teleport_player(creature, 5, TELEPORT_PASSIVE);
        BadStatusSetter bss(creature);
        if (!creature.has_levitation()) {
            (void)bss.mod_deceleration(randint0(4) + 4, false);
        }

        if (!(creature.has_resist_sound() || creature.has_levitation())) {
            const auto plus_stun = randnum1<short>((ep_ptr->dam > 90) ? 35 : (ep_ptr->dam / 3 + 5));
            (void)bss.mod_stun(plus_stun);
        }
    }

    ep_ptr->dam = ep_ptr->dam * calc_gravity_damage_rate(creature, CALC_RAND) / 100;
    if (!creature.has_levitation() || one_in_(13)) {
        inventory_damage(creature, BreakerCold(), 2);
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_disintegration(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("純粋なエネルギーで攻撃された！", "You are hit by pure energy!"));
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_death_ray(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何か非常に冷たいもので攻撃された！", "You are hit by something extremely cold!"));
    }

    ep_ptr->dam = ep_ptr->dam * calc_deathray_damage_rate(creature, CALC_RAND) / 100;
    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_mana(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("魔法のオーラで攻撃された！", "You are hit by an aura of magic!"));
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_psy_spear(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("エネルギーの塊で攻撃された！", "You are hit by an energy!"));
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_FORCE, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_meteor(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何かが空からあなたの頭上に落ちてきた！", "Something falls from the sky on you!"));
    }

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
    if (!creature.has_resist_shard() || one_in_(13)) {
        if (!creature.has_immune_fire()) {
            inventory_damage(creature, BreakerFire(), 2);
        }
        inventory_damage(creature, BreakerCold(), 2);
    }
}

void effect_player_icee(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何か鋭く冷たいもので攻撃された！", "You are hit by something sharp and cold!"));
    }

    ep_ptr->get_damage = cold_dam(creature, ep_ptr->dam, ep_ptr->killer, false);
    if (check_multishadow(creature)) {
        return;
    }

    BadStatusSetter bss(creature);
    if (!creature.has_resist_shard()) {
        (void)bss.mod_cut(static_cast<TIME_EFFECT>(Dice::roll(5, 8)));
    }

    if (!creature.has_resist_sound()) {
        (void)bss.mod_stun(randnum1<short>(15));
    }

    if ((!(creature.has_resist_cold() || is_oppose_cold(creature))) || one_in_(12)) {
        if (!creature.has_immune_cold()) {
            inventory_damage(creature, BreakerCold(), 3);
        }
    }
}

void effect_player_hand_doom(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if ((creature.does_save_against(ep_ptr->rlev)) && !check_multishadow(creature)) {
        msg_print(_("しかし効力を跳ね返した！", "You resist the effects!"));
    } else {
        if (!check_multishadow(creature)) {
            msg_print(_("あなたは命が薄まっていくように感じた！", "You feel your life fade away!"));
            curse_equipment(creature, 40, 20);
        }

        ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->m_name);

        if (creature.hp < 1) {
            creature.hp = 1;
        }
    }
}

void effect_player_void(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    auto effect_mes = creature.is_blind() ? _("何かに身体が引っ張りこまれる！", "Something absorbs you!")
                                          : _("周辺の空間が歪んだ。", "Sight warps around you.");
    msg_print(effect_mes);
    if (!check_multishadow(creature) && !creature.has_levitation() && !creature.has_anti_tele()) {
        (void)BadStatusSetter(creature).mod_deceleration(randint0(4) + 4, false);
    }

    ep_ptr->dam = ep_ptr->dam * calc_void_damage_rate(creature, CALC_RAND) / 100;
    if (!creature.has_levitation() || one_in_(13)) {
        inventory_damage(creature, BreakerCold(), 2);
    }
    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}

void effect_player_abyss(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    const auto is_blind = creature.is_blind();
    const auto effect_mes = is_blind ? _("身体が沈み込む気がする！", "You feel you are sinking into something!")
                                     : _("深淵があなたを誘い込んでいる！", "You are falling into the abyss!");
    msg_print(effect_mes);
    ep_ptr->dam = ep_ptr->dam * calc_abyss_damage_rate(creature, CALC_RAND) / 100;
    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
    BadStatusSetter bss(creature);
    if (check_multishadow(creature)) {
        return;
    }

    if (!creature.has_levitation()) {
        (void)bss.mod_deceleration(randint0(4) + 4, false);
    }

    if (is_blind) {
        return;
    }

    msg_print(_("深淵から何かがあなたを覗き込んでいる！", "Something gazes at you from the abyss!"));
    if (!creature.has_resist_chaos()) {
        (void)bss.mod_hallucination(randnum1<short>(10));
    }

    if (!creature.has_resist_conf()) {
        (void)bss.mod_confusion(randnum1<short>(10));
    }

    if (!creature.has_resist_fear()) {
        (void)bss.mod_fear(randnum1<short>(10));
    }
}

void effect_player_spider_string(CreatureEntity &creature, EffectPlayerType *ep_ptr)
{
    if (creature.is_blind()) {
        msg_print(_("何かネバネバしたもので攻撃された！", "You are hit by something sticky!"));
    } else {
        msg_print(_("蜘蛛糸に絡まれた！", "You are entangled in spider webs!"));
    }

    // 蜘蛛糸に対する抵抗はない（新しい属性なので）
    // ダメージはほとんどないが、行動阻害が主効果
    ep_ptr->dam = std::max(ep_ptr->dam / 10, 1);

    BadStatusSetter bss(creature);

    // 移動速度低下（糸に絡まる）
    if (!check_multishadow(creature)) {
        const auto plus_slow = randnum1<short>((ep_ptr->dam > 50) ? 20 : (ep_ptr->dam / 3 + 5));
        (void)bss.mod_deceleration(plus_slow, false);

        // 高確率で混乱（パニック状態）
        if (one_in_(3)) {
            (void)bss.mod_confusion(randnum1<short>(10));
        }

        // 低確率で麻痺（完全に絡まった状態）
        if (one_in_(10)) {
            (void)bss.mod_paralysis(randnum1<short>(3));
            msg_print(_("蜘蛛糸に完全に身動きを封じられた！", "You are completely bound by the spider webs!"));
        }
    }

    // 装備品に影響（糸で汚れる）
    inventory_damage(creature, BreakerAcid(), 5);

    ep_ptr->get_damage = take_hit(creature, DAMAGE_ATTACK, ep_ptr->dam, ep_ptr->killer);
}
