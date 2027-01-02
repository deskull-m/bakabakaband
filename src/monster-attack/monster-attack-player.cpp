/*!
 * @brief モンスターからプレイヤーへの直接攻撃処理
 */

#include "monster-attack/monster-attack-player.h"
#include "cmd-action/cmd-attack.h"
#include "cmd-action/cmd-pet.h"
#include "combat/attack-accuracy.h"
#include "combat/attack-criticality.h"
#include "combat/aura-counterattack.h"
#include "combat/combat-options-type.h"
#include "combat/hallucination-attacks-table.h"
#include "combat/monster-chaos-weapon.h"
#include "combat/monster-magical-brand.h"
#include "combat/slaying.h"
#include "core/disturbance.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "inventory/inventory-slot-types.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "melee/monster-attack-monster.h"
#include "mind/mind-ninja.h"
#include "mind/mind-samurai.h"
#include "monster-attack/monster-attack-describer.h"
#include "monster-attack/monster-attack-effect.h"
#include "monster-attack/monster-attack-switcher.h"
#include "monster-attack/monster-attack-table.h"
#include "monster-race/race-behavior-flags.h"
#include "monster-race/race-misc-flags.h"
#include "monster/monster-damage.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "monster/monster-info.h"
#include "monster/monster-status-setter.h"
#include "monster/monster-status.h"
#include "monster/smart-learn-types.h"
#include "object-hook/hook-armor.h"
#include "object/item-tester-hooker.h"
#include "pet/pet-fall-off.h"
#include "player-base/player-class.h"
#include "player-base/player-dancer.h"
#include "player-info/samurai-data-type.h"
#include "player/attack-defense-types.h"
#include "player/player-damage.h"
#include "player/player-skill.h"
#include "player/special-defense-types.h"
#include "spell-kind/earthquake.h"
#include "spell-kind/spells-teleport.h"
#include "spell-realm/spells-hex.h"
#include "status/action-setter.h"
#include "status/bad-status-setter.h"
#include "system/angband.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-record.h"
#include "timed-effect/player-cut.h"
#include "timed-effect/player-stun.h"
#include "tracking/health-bar-tracker.h"
#include "util/bit-flags-calculator.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "view/view-event.h"

/*!
 * @brief コンストラクタ
 * @param creature クリーチャーへの参照
 * @param m_idx 打撃を行うモンスターのID
 */
MonsterAttackPlayer::MonsterAttackPlayer(CreatureEntity &creature, short m_idx)
    : m_idx(m_idx)
    , m_ptr(&creature.get_floor()->get_monster(m_idx))
    , method(RaceBlowMethodType::NONE)
    , effect(RaceBlowEffectType::NONE)
    , do_silly_attack(one_in_(2) && creature.is_hallucinated())
    , creature_ptr(&creature)
{
}

/*!
 * @brief モンスターからプレイヤーへの打撃処理 / Attack the creature via physical attacks.
 */
void MonsterAttackPlayer::make_attack_normal()
{
    auto &creature = *this->creature_ptr;
    if (!this->check_no_blow()) {
        return;
    }

    // 自爆で攻撃者が消えても、開始前の種族の記録へ死亡数を残す。
    auto &record = this->m_ptr->get_record();
    const auto &monrace = this->m_ptr->get_monrace();
    this->rlev = ((monrace.level >= 1) ? monrace.level : 1) + this->m_ptr->get_melee_proficiency_bonus();
    angband_strcpy(this->m_name, monster_desc(creature, *this->m_ptr, 0), sizeof(this->m_name));
    angband_strcpy(this->ddesc, monster_desc(creature, *this->m_ptr, MD_WRONGDOER_NAME), sizeof(this->ddesc));
    if (CreatureClass(creature).samurai_stance_is(SamuraiStanceType::IAI) && !creature.get_floor()->is_melee_prevented_at(creature.get_position())) {
        msg_print(_("相手が襲いかかる前に素早く武器を振るった。", "You took sen, drew and cut in one motion before {} moved."), this->m_name);
        if (do_cmd_attack(creature, this->m_ptr->y, this->m_ptr->x, HISSATSU_IAI)) {
            return;
        }
    }

    if (this->attack_afterimage()) {
        // 残像のマスで殴った相手の爆発に巻き込まれて、プレイヤーが倒れることがある
        if (creature.is_dead() && !creature.get_floor()->inside_arena) {
            record.increment_killed_player_count();
        }

        return;
    }

    auto can_activate_kawarimi = randint0(55) < (creature.get_level() * 3 / 5 + 20);
    if (can_activate_kawarimi && kawarimi(creature, true)) {
        return;
    }

    // [B-2b5] 地震武器: 全打撃終了後にまとめて地震を起こす (プレイヤーの cause_earthquake 相当)。
    // 打撃ループ中に起こすと floor / monster 参照が無効化されうるため後段で処理する。
    // 打撃が変わり身 (kawarimi) 等で中断されても、ヒット済みで予約された地震は発生させるため、
    // 通常完了・中断離脱の両経路で共通に実行する。
    const auto execute_pending_earthquake = [this, &creature]() {
        if (this->do_quake && this->m_ptr->is_valid()) {
            earthquake(creature, this->m_ptr->get_position(), 10, this->m_idx);
        }
    };

    this->blinked = false;
    if (this->process_monster_blows()) {
        execute_pending_earthquake();
        return;
    }

    this->postprocess_monster_blows(record);
    execute_pending_earthquake();
}

/*!
 * @brief 今処理している打撃のダメージを (1d4 + 4) / 9 に減らす
 * @details 耐性や能力値の維持などで打撃を軽減できるときに、軽減の要因 1 つにつき 1 回呼ぶ
 */
void MonsterAttackPlayer::reduce_damage()
{
    this->damage = this->damage * (randint1(4) + 4) / 9;
}

/*!
 * @brief 踊り子の残像に惑わされたら、残像のマスを攻撃する
 * @return 残像を攻撃したら true
 * @details 隣の残像のマスにほかのモンスターがいればそのモンスターを殴り、いなければ空を切る
 */
bool MonsterAttackPlayer::attack_afterimage()
{
    auto &creature = *this->creature_ptr;
    const auto afterimage = PlayerDancer(creature).roll_afterimage(*this->m_ptr);
    if (!afterimage) {
        return false;
    }

    const auto &floor = *creature.get_floor();
    const auto t_idx = floor.get_grid(*afterimage).m_idx;
    // 残像のマスが隣にあるときだけ、そこにいる別のモンスターを殴る
    const auto is_adjacent = Grid::calc_distance(this->m_ptr->get_position(), *afterimage) == 1;
    if (is_adjacent && (t_idx > 0) && (t_idx != this->m_idx)) {
        const auto t_name = monster_desc(creature, floor.m_list[t_idx], 0);
        msg_print(_("{}は残像に惑わされ、{}に襲いかかった！", "{} is fooled by your afterimage and attacks {}!"), str_upcase_first(this->m_name), t_name);
        (void)monst_attack_monst(creature, this->m_idx, t_idx);
        return true;
    }

    msg_print(_("{}は残像に向かって空を切った。", "{} swings at your afterimage."), str_upcase_first(this->m_name));
    return true;
}

/*!
 * @brief 能力値の実値を求める
 * @param raw PlayerTypeに格納されている生値
 * @return 実値
 * @details AD&Dの記法に則り、19以上の値を取らなくしているので、格納方法が面倒
 */
int MonsterAttackPlayer::stat_value(const int raw)
{
    if (raw <= 18) {
        return raw;
    }

    return (raw - 18) / 10 + 18;
}

bool MonsterAttackPlayer::check_no_blow()
{
    auto &creature = *this->creature_ptr;
    const auto &monrace = this->m_ptr->get_monrace();
    if (monrace.behavior_flags.has(MonsterBehaviorType::NEVER_BLOW)) {
        return false;
    }

    if (creature.get_floor()->is_melee_prevented_at(this->m_ptr->get_position())) {
        return false;
    }

    return this->m_ptr->is_hostile();
}

/*!
 * @brief モンスターからプレイヤーへの打撃処理本体
 * @return 打撃に反応してプレイヤーがその場から離脱したかどうか
 */
bool MonsterAttackPlayer::process_monster_blows()
{
    auto &creature = *this->creature_ptr;
    const auto &monrace = this->m_ptr->get_monrace();
    const auto blow_count = static_cast<int>(monrace.blows.size());
    for (auto ap_cnt = 0; ap_cnt < blow_count; ap_cnt++) {
        this->obvious = false;
        this->damage = 0;
        this->act = nullptr;
        this->effect = monrace.blows[ap_cnt].effect;
        this->method = monrace.blows[ap_cnt].method;
        this->damage_dice = monrace.blows[ap_cnt].damage_dice;

        if (!this->check_monster_continuous_attack()) {
            break;
        }

        // effect が RaceBlowEffectType::NONE (無効値)になることはあり得ないはずだが、万一そう
        // なっていたら単に攻撃を打ち切る。
        // MonsterRaceDefinitions の "B:" トークンに effect 以降を書き忘れた場合が該当する。
        if (this->effect == RaceBlowEffectType::NONE) {
            plog("unexpected: MonsterAttackPlayer::effect == RaceBlowEffectType::NONE");
            break;
        }

        // フレーバーの打撃は必中扱い。それ以外は通常の命中判定を行う。
        this->ac = static_cast<ARMOUR_CLASS>(creature.get_ac());

        // [フェーズ B-2 二刀流対応 / 提案 B4] 物理打撃で使う武器スロットを決定。
        // (CreatureEntity::select_melee_weapon_slot に集約。対モンスター経路と共用)
        this->weapon_slot_for_blow = this->m_ptr->select_melee_weapon_slot(ap_cnt, this->method);

        bool hit;
        if (this->effect == RaceBlowEffectType::FLAVOR) {
            hit = true;
        } else {
            int power = mbe_info[enum2i(this->effect)].power;
            // [フェーズ B-2c / 二刀流対応] 武器による命中ボーナス
            if (this->weapon_slot_for_blow >= 0) {
                power += this->m_ptr->inventory[this->weapon_slot_for_blow]->to_h;
            }
            // [提案C2第3弾] 能力値(STR/DEX)を近接命中へ反映 (applies_stat_combat_bonus・既定OFF)。
            power += this->m_ptr->get_melee_stat_hit_bonus();
            hit = check_hit_from_monster_to_player(creature, power, this->rlev, this->m_ptr->get_remaining_stun());
        }

        notify_view_melee(*this->m_ptr, creature, hit, enum2i(this->method));

        if (hit) {
            // 命中した。命中処理と思い出処理を行う。
            // 打撃そのものは対邪悪結界で撃退した可能性がある。
            const bool protect = !this->process_monster_attack_hit();
            this->increase_blow_type_seen(ap_cnt);

            // 撃退成功時はそのまま次の打撃へ移行。
            if (protect) {
                continue;
            }

            // モンスターの打撃を受けた回数を記録
            creature.plus_incident_tree("HIT_BY_MONSTER", 1);

            // 打撃手段ごとの記録
            const std::string method_tag = get_blow_method_tag(this->method);
            const std::string method_key = "HIT_BY_MONSTER/METHOD/" + method_tag;
            creature.plus_incident_tree(method_key, 1);

            // 打撃効果ごとの記録
            const std::string effect_tag = get_blow_effect_tag(this->effect);
            const std::string effect_key = "HIT_BY_MONSTER/EFFECT/" + effect_tag;
            creature.plus_incident_tree(effect_key, 1);

            // 撃退失敗時は落馬処理、変わり身のテレポート処理を行う。
            check_fall_off_horse(creature, this);

            // 変わり身のテレポートが成功したら攻撃を打ち切り、プレイヤーが離脱した旨を返す。
            if (kawarimi(creature, false)) {
                return true;
            }
        } else {
            // 命中しなかった。回避時の処理、思い出処理を行う。
            this->process_monster_attack_evasion();
            this->increase_blow_type_seen(ap_cnt);
        }
    }

    // 通常はプレイヤーはその場にとどまる。
    return false;
}

/*!
 * @brief プレイヤー死亡等でモンスターからプレイヤーへの直接攻撃処理を途中で打ち切るかどうかを判定する
 * @return 攻撃続行ならばTRUE、打ち切りになったらFALSE
 */
bool MonsterAttackPlayer::check_monster_continuous_attack()
{
    auto &creature = *this->creature_ptr;
    if (!this->m_ptr->is_valid() || (this->method == RaceBlowMethodType::NONE)) {
        return false;
    }

    const auto &monrace = this->m_ptr->get_monrace();
    if (this->m_ptr->is_pet() && monrace.kind_flags.has(MonsterKindType::UNIQUE) && (this->method == RaceBlowMethodType::EXPLODE)) {
        this->method = RaceBlowMethodType::HIT;
        this->damage_dice.num /= 10;
    }

    const auto is_neighbor = Grid::calc_distance(creature.get_position(), this->m_ptr->get_position()) <= 1;
    return creature.is_playing() && !creature.is_dead() && is_neighbor && !creature.is_leaving();
}

/*!
 * @brief モンスターから直接攻撃を1回受けた時の処理
 * @return 対邪悪結界により攻撃が当たらなかったらFALSE、それ以外はTRUE
 * @param creature クリーチャーへの参照
 * @param monap_ptr モンスターからプレイヤーへの直接攻撃構造体への参照ポインタ
 * @details 最大4 回/モンスター/ターン、このルーチンを通る
 */
bool MonsterAttackPlayer::process_monster_attack_hit()
{
    auto &creature = *this->creature_ptr;
    disturb(creature, true, true);
    if (this->effect_protecion_from_evil()) {
        return false;
    }

    this->do_cut = false;
    this->do_stun = false;
    this->touched = false;
    describe_monster_attack_method(this);
    this->describe_silly_attacks();
    this->describe_weapon_attack();
    this->obvious = true;
    this->damage = this->damage_dice.roll();
    if (this->explode) {
        this->damage = 0;
    }

    // [提案C2第3弾] 能力値(STR)を近接ダメージへ反映 (applies_stat_combat_bonus・既定OFF)。
    if (!this->explode) {
        this->damage += this->m_ptr->get_melee_stat_damage_bonus();
        if (this->damage < 0) {
            this->damage = 0;
        }
    }

    // [フェーズ B-2b / 二刀流対応] 装備武器によるダメージボーナス
    // weapon_slot_for_blow は process_monster_blows() で設定され、
    // 物理打撃 (HIT/PUNCH/SLASH/STING) かつ武器装備時のみ有効
    // スレイ・ブランド・会心・ヴォーパルはプレイヤーの打撃処理と共通の calc_weapon_melee_damage() を
    // 再利用し、武器を装備したモンスターがプレイヤーと同一の武器ダメージを与えるようにする。
    if (!this->explode && this->weapon_slot_for_blow >= 0) {
        auto &weapon = *this->m_ptr->inventory[this->weapon_slot_for_blow];
        const auto hand = this->weapon_slot_for_blow - enum2i(INVEN_MAIN_HAND);
        // 魔術ブランド (TR_BRAND_MAGIC): 効果を抽選し、追加ダイスを武器ダメージへ含める。
        const auto magical_effect = roll_monster_magical_brand_effect(weapon);
        const auto weapon_damage = calc_weapon_melee_damage(*this->m_ptr, weapon, creature, hand, monster_magical_brand_extra_dice(magical_effect));
        this->damage += weapon_damage;

        // 吸血武器: プレイヤーの吸血処理と同じく、生命のあるプレイヤーから HP を吸収して回復する。
        const auto did_heal = this->m_ptr->get_current_hp() < this->m_ptr->get_max_hp();
        const auto drained = apply_weapon_vampiric_drain(*this->m_ptr, weapon, creature, weapon_damage);
        if (drained > 0) {
            HealthBarTracker::get_instance().set_flag_if_tracking(this->m_idx);
            if (this->m_ptr->is_visible_on_map() && did_heal) {
                msg_print(_("{}はあなたから生命力を吸い取った！", "{} drains life from you!"), str_upcase_first(this->m_name));
            }
        }

        // 地震武器: プレイヤーと同じ条件で地震を予約する。実発生は全打撃終了後 (make_attack_normal)。
        if (!this->explode && does_weapon_cause_earthquake(weapon, weapon_damage)) {
            this->do_quake = true;
        }

        // カオス武器: プレイヤーと同じ確率で吸血/地震/混乱/テレポートの追加効果を与える。
        // 地震は do_quake 予約に集約する。変身 (POLYMORPH_TARGET) はプレイヤーが is_unique の
        // ため発生しない (念のため無視する)。
        if (apply_monster_weapon_chaos_effect(*this->m_ptr, weapon, creature, creature, this->m_idx, 0, weapon_damage) == ChaosWeaponDeferred::EARTHQUAKE) {
            this->do_quake = true;
        }

        // 魔術ブランド: 追加ダイスは上で反映済み。朦朧/恐怖の状態異常を適用する
        // (魔力吸収 DISPELL はプレイヤーバフ解呪プリミティブが無いため非対象)。
        apply_monster_magical_brand_status(*this->m_ptr, magical_effect, creature, creature, this->m_idx);

        // 毒針: 通常ダメージを毒針の即死/1ダメージ判定で上書きする。
        // プレイヤーは UNIQUE 扱い (is_unique) のため即死せず 1 ダメージに抑えられる。
        if (const auto needle_damage = poison_needle_blow_damage(weapon, creature)) {
            this->damage = *needle_damage;
        }
    }

    switch_monster_blow_to_player(creature, this);
    this->select_cut_stun();
    this->calc_player_cut();
    this->process_player_stun();
    this->monster_explode();
    this->process_sadist_reaction();
    process_aura_counterattack(creature, this);
    return true;
}

/*!
 * @brief 対邪悪結界が効いている状態で邪悪なモンスターから直接攻撃を受けた時の処理
 * @return briefに書いた条件＋確率が満たされたらTRUE、それ以外はFALSE
 */
bool MonsterAttackPlayer::effect_protecion_from_evil()
{
    auto &creature = *this->creature_ptr;
    auto &monrace = MonraceList::get_instance().get_monrace(this->m_ptr->get_r_idx());
    auto is_protected = creature.is_protected_from_evil();
    is_protected &= monrace.kind_flags.has(MonsterKindType::EVIL);
    is_protected &= (randint0(100) + creature.get_level() - this->rlev) > 50;
    if (!is_protected) {
        return false;
    }

    if (is_original_ap_and_seen(creature, *this->m_ptr)) {
        monrace.get_known_creature_kinds().set(MonsterKindType::EVIL);
    }

#ifdef JP
    this->abbreviate ? msg_print("撃退した。") : msg_print("{}は撃退された。", str_upcase_first(this->m_name));
    this->abbreviate = 1; /* 2回目以降は省略 */
#else
    msg_print("{} is repelled.", str_upcase_first(this->m_name));
#endif

    return true;
}

void MonsterAttackPlayer::describe_silly_attacks()
{
    if (this->act == nullptr) {
        return;
    }

    if (this->do_silly_attack) {
#ifdef JP
        this->abbreviate = -1;
#endif
        this->act = rand_choice(silly_attacks);
    }

#ifdef JP
    if (this->abbreviate == 0) {
        msg_print("{}に{}", str_upcase_first(this->m_name), this->act);
    } else if (this->abbreviate == 1) {
        msg_print(this->act);
    } else {
        /* if (this->abbreviate == -1) */
        msg_print("{}{}", str_upcase_first(this->m_name), this->act);
    }

    this->abbreviate = 1; /*2回目以降は省略 */
#else
    msg_print("{} {}{}", str_upcase_first(this->m_name), this->act, this->do_silly_attack ? " you." : "");
#endif
}

/*!
 * @brief 武器を装備したモンスターの打撃に「〜で攻撃された」という追加メッセージを表示する
 * @details weapon_slot_for_blow が有効 (物理打撃かつ武器装備時) の場合のみ表示する。
 */
void MonsterAttackPlayer::describe_weapon_attack()
{
    if (this->weapon_slot_for_blow < 0) {
        return;
    }

    const auto &weapon = *this->m_ptr->inventory[this->weapon_slot_for_blow];
    if (!weapon.is_valid()) {
        return;
    }

    const auto weapon_name = describe_flavor(*this->creature_ptr, weapon, OD_NAME_ONLY | OD_OMIT_PREFIX | OD_NO_PLURAL | OD_OMIT_LOOT_MARK);
    msg_print(_("{}は{}で攻撃してきた。", "{} attacks you with {}."), str_upcase_first(this->m_name), weapon_name);
}

/*!
 * @brief 切り傷と朦朧が同時に発生した時、片方を無効にする
 */
void MonsterAttackPlayer::select_cut_stun()
{
    if (!this->do_cut || !this->do_stun) {
        return;
    }

    if (one_in_(2)) {
        this->do_cut = false;
    } else {
        this->do_stun = false;
    }
}

void MonsterAttackPlayer::calc_player_cut()
{
    auto &creature = *this->creature_ptr;
    if (!this->do_cut) {
        return;
    }

    auto cut_plus = PlayerCut::get_accumulation(this->damage_dice.maxroll(), this->damage);
    if (cut_plus > 0) {
        (void)BadStatusSetter(creature).mod_cut(cut_plus);
    }
}

/*!
 * @brief 朦朧を蓄積させる
 * @param creature クリーチャーへの参照
 * @param monap_ptr モンスター打撃への参照ポインタ
 * @details
 * 痛恨の一撃ならば朦朧蓄積ランクを1上げる.
 * 2%の確率で朦朧蓄積ランクを1上げる.
 * 肉体のパラメータが合計80を超える水準に強化されていたら朦朧蓄積ランクを1下げる.
 */
void MonsterAttackPlayer::process_player_stun()
{
    auto &creature = *this->creature_ptr;
    if (!this->do_stun) {
        return;
    }

    auto total = this->damage_dice.maxroll();
    auto accumulation_rank = PlayerStun::get_accumulation_rank(total, this->damage);
    const auto is_firecracker = this->method == RaceBlowMethodType::FIRECRACKER;
    if (is_firecracker) {
        // 爆竹は朦朧を主目的とする攻撃種別。ダメージが小さくても確実に朦朧させるため下限を設ける。
        accumulation_rank = calc_firecracker_stun_rank(accumulation_rank);
    }

    if (accumulation_rank == 0) {
        return;
    }

    if ((total < this->damage) && (accumulation_rank <= 6)) {
        accumulation_rank++;
    }

    if (one_in_(50)) {
        accumulation_rank++;
    }

    auto str = this->stat_value(creature.get_stat_cur(A_STR));
    auto dex = this->stat_value(creature.get_stat_cur(A_DEX));
    auto con = this->stat_value(creature.get_stat_cur(A_CON));
    auto is_powerful_body = str + dex + con > 80;
    if (is_powerful_body) {
        accumulation_rank--;
    }

    if (is_firecracker) {
        // 痛恨の一撃や偶発の加算で往年の変愚のような permanent-stun にならないよう頭打ちにする。
        accumulation_rank = std::min(accumulation_rank, FIRECRACKER_STUN_RANK_CAP);
    }

    auto stun_plus = PlayerStun::get_accumulation(accumulation_rank);
    if (stun_plus > 0) {
        (void)BadStatusSetter(creature).mod_stun(stun_plus);
    }
}

void MonsterAttackPlayer::monster_explode()
{
    auto &creature = *this->creature_ptr;
    if (!this->explode) {
        return;
    }

    sound(SoundKind::EXPLODE);
    MonsterDamageProcessor mdp(creature, this->m_idx, this->m_ptr->hp + 1, &this->fear, AttributeType::NONE);
    if (mdp.mon_take_hit("")) {
        this->blinked = false;
        this->alive = false;
    }
}

/*!
 * @brief 一部の打撃種別の場合のみ、避けた旨のメッセージ表示と盾技能スキル向上を行う
 * @param creature クリーチャーへの参照
 * @param monap_ptr モンスターからプレイヤーへの直接攻撃構造体への参照ポインタ
 */
void MonsterAttackPlayer::process_monster_attack_evasion()
{
    switch (this->method) {
    case RaceBlowMethodType::HIT:
    case RaceBlowMethodType::TOUCH:
    case RaceBlowMethodType::PUNCH:
    case RaceBlowMethodType::KICK:
    case RaceBlowMethodType::CLAW:
    case RaceBlowMethodType::BITE:
    case RaceBlowMethodType::STING:
    case RaceBlowMethodType::SLASH:
    case RaceBlowMethodType::BUTT:
    case RaceBlowMethodType::CRUSH:
    case RaceBlowMethodType::ENGULF:
    case RaceBlowMethodType::CHARGE:
        this->describe_attack_evasion();
        this->gain_armor_exp();
        this->gain_evasion_exp();
        this->damage = 0;
        return;
    default:
        return;
    }
}

void MonsterAttackPlayer::describe_attack_evasion()
{
    auto &creature = *this->creature_ptr;
    if (!this->m_ptr->is_visible_on_map()) {
        return;
    }

    disturb(creature, true, true);
#ifdef JP
    auto is_suiken = creature.has_special_attack(ATTACK_SUIKEN);
    if (this->abbreviate) {
        msg_print("{}かわした。", is_suiken ? "奇妙な動きで" : "");
    } else {
        msg_print("{}{}の攻撃をかわした。", is_suiken ? "奇妙な動きで" : "", str_upcase_first(this->m_name));
    }

    this->abbreviate = 1; /* 2回目以降は省略 */
#else
    msg_print("{} misses you.", str_upcase_first(this->m_name));
#endif
}

void MonsterAttackPlayer::gain_armor_exp()
{
    auto &creature = *this->creature_ptr;
    const auto o_ptr_mh = creature.inventory[INVEN_MAIN_HAND].get();
    const auto o_ptr_sh = creature.inventory[INVEN_SUB_HAND].get();
    if (!o_ptr_mh->is_protector() && !o_ptr_sh->is_protector()) {
        return;
    }

    auto cur = creature.get_skill_exp(PlayerSkillKindType::SHIELD);
    auto max = class_skills_info[enum2i(creature.pclass)].s_max[PlayerSkillKindType::SHIELD];
    if (cur >= max) {
        return;
    }

    const auto &monrace = this->m_ptr->get_monrace();
    auto target_level = monrace.level;
    short increment = 0;
    if ((cur / 100) < target_level) {
        auto addition = (cur / 100 + 15) < target_level ? (target_level - (cur / 100 + 15)) : 0;
        increment += 1 + addition;
    }

    creature.set_skill_exp(PlayerSkillKindType::SHIELD, std::min<short>(max, cur + increment));
    DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::BONUS);
}

void MonsterAttackPlayer::gain_evasion_exp()
{
    auto &creature = *this->creature_ptr;
    // 装備重量が軽い（300ポンド以下）時のみ回避技能の経験値を獲得
    auto equipment_weight = 0;
    equipment_weight += creature.inventory[INVEN_BODY]->weight;
    equipment_weight += creature.inventory[INVEN_HEAD]->weight;
    equipment_weight += creature.inventory[INVEN_OUTER]->weight;
    equipment_weight += creature.inventory[INVEN_ARMS]->weight;
    equipment_weight += creature.inventory[INVEN_FEET]->weight;

    if (equipment_weight > 300) {
        return;
    }

    PlayerSkill(creature).gain_evasion_skill_exp();
}

/*!
 * @brief モンスターの打撃情報を蓄積させる
 * @param ap_cnt モンスターの打撃 N回目
 * @details どの敵が何をしてきたか正しく認識できていなければ情報を蓄積しない.
 * 非自明な類の打撃については、そのダメージが 0 ならば基本的に知識が増えない.
 * 但し、既に一定以上の知識があれば常に知識が増える(何をされたのか察知できる).
 */
void MonsterAttackPlayer::increase_blow_type_seen(const int ap_cnt)
{
    auto &creature = *this->creature_ptr;
    if (!is_original_ap_and_seen(creature, *this->m_ptr) || this->do_silly_attack) {
        return;
    }

    auto &monrace = MonraceList::get_instance().get_monrace(this->m_ptr->get_r_idx());
    if (ap_cnt >= static_cast<int>(monrace.get_seen_blows().size())) {
        monrace.get_seen_blows().resize(ap_cnt + 1, 0);
    }

    if (!this->obvious && (this->damage == 0) && (monrace.get_seen_blows()[ap_cnt] <= 10)) {
        return;
    }

    if (monrace.get_seen_blows()[ap_cnt] < MAX_UCHAR) {
        monrace.get_seen_blows()[ap_cnt]++;
    }
}

void MonsterAttackPlayer::postprocess_monster_blows(MonraceRecord &record)
{
    auto &creature = *this->creature_ptr;
    SpellHex spell_hex(*this->creature_ptr);
    spell_hex.store_vengeful_damage(this->total_damage);
    spell_hex.eyes_on_eyes(this->m_idx, this->total_damage);
    musou_counterattack(creature, this);
    this->process_thief_teleport(spell_hex);
    if (creature.is_dead() && (record.get_killed_player_count() < MAX_SHORT) && !creature.get_floor()->inside_arena) {
        record.increment_killed_player_count();
    }

    if (this->m_ptr->is_visible_on_map() && this->fear && this->alive && !creature.is_dead()) {
        sound(SoundKind::FLEE);
        msg_print(_("{}は恐怖で逃げ出した！", "{} flees in terror!"), str_upcase_first(this->m_name));
    }

    CreatureClass(creature).break_samurai_stance({ SamuraiStanceType::IAI });
}

void MonsterAttackPlayer::process_thief_teleport(const SpellHex &spell_hex)
{
    auto &creature = *this->creature_ptr;
    if (!this->blinked || !this->alive || creature.is_dead()) {
        return;
    }

    if (spell_hex.check_hex_barrier(this->m_idx, HEX_ANTI_TELE)) {
        msg_print(_("泥棒は笑って逃げ...ようとしたがバリアに防がれた。", "The thief flees laughing...? But a magic barrier obstructs it."));
    } else {
        msg_print(_("泥棒は笑って逃げた！", "The thief flees laughing!"));
        teleport_away(creature, this->m_idx, MAX_PLAYER_SIGHT * 2 + 5, TELEPORT_SPONTANEOUS);
    }
}

/*!
 * @brief サディストモンスターの特殊反応処理
 * @details サディストはプレイヤーに苦痛を与えると興奮し、攻撃力が一時的に上昇する
 */
void MonsterAttackPlayer::process_sadist_reaction()
{
    auto &creature = *this->creature_ptr;
    const auto &monrace = this->m_ptr->get_monrace();

    if (!monrace.misc_flags.has(MonsterMiscType::SADIST)) {
        return;
    }

    // プレイヤーにダメージを与えた場合の興奮状態
    if (this->damage > 0 && one_in_(4)) {
        (void)set_monster_monfear(*creature.get_floor(), this->m_idx, 0);

        // 一時的な攻撃力上昇（怒り状態付与）
        this->m_ptr->set_constant_flag(MonsterConstantFlagType::ANGER);

        if (this->m_ptr->is_visible_on_map()) {
            msg_print(_("{}は他者の苦痛に興奮している！", "{} gets excited by others' pain!"), str_upcase_first(this->m_name));
        }
    }
}
