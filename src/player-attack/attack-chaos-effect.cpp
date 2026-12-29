/*!
 * @brief 特殊属性武器で攻撃した際の追加効果処理
 * @details
 * カオス属性、魔術属性、ゴールデンハンマー
 */

#include "player-attack/attack-chaos-effect.h"
#include "artifact/fixed-art-types.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "inventory/inventory-object.h"
#include "inventory/inventory-slot-types.h"
#include "monster-race//race-ability-mask.h"
#include "monster-race/race-flags-resistance.h"
#include "monster-race/race-resistance-mask.h"
#include "monster/monster-describer.h"
#include "monster/monster-info.h"
#include "monster/monster-status-setter.h"
#include "monster/monster-status.h"
#include "object/object-mark-types.h"
#include "player-attack/player-attack.h"
#include "player/attack-defense-types.h"
#include "realm/realm-hex-numbers.h"
#include "spell-kind/spells-polymorph.h"
#include "spell-kind/spells-sight.h"
#include "spell-kind/spells-teleport.h"
#include "spell-realm/spells-hex.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "util/bit-flags-calculator.h"
#include "util/string-processor.h"
#include "view/display-messages.h"

/*!
 * @brief 打撃でモンスターを混乱させる処理
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 * @param can_resist レベルで抵抗可能ならTRUE、できないならFALSE
 * @details
 * カオス属性や混乱の手
 */
static void attack_confuse(CreatureEntity &creature, player_attack_type *pa_ptr, bool can_resist = true)
{
    if (creature.has_special_attack(ATTACK_CONFUSE)) {
        creature.remove_special_attack(ATTACK_CONFUSE);
        msg_print(_("手の輝きがなくなった。", "Your hands stop glowing."));
        DeferredUpdateRequests::get_instance().set_flag(MainWindowRedrawingFlag::TIMED_EFFECT);
    }

    auto &monrace = *pa_ptr->monrace;
    if (monrace.resistance_flags.has(MonsterResistanceType::NO_CONF)) {
        if (is_original_ap_and_seen(creature, *pa_ptr->m_ptr)) {
            monrace.get_known_resistances().set(MonsterResistanceType::NO_CONF);
        }
        msg_print(_("{}には効果がなかった。", "{} is unaffected."), str_upcase_first(pa_ptr->m_name));

    } else if (can_resist && evaluate_percent(monrace.level)) {
        msg_print(_("{}には効果がなかった。", "{} is unaffected."), str_upcase_first(pa_ptr->m_name));
    } else {
        msg_print(_("{}は混乱したようだ。", "{} appears confused."), str_upcase_first(pa_ptr->m_name));
        (void)set_monster_confused(*creature.get_floor(), pa_ptr->m_idx, pa_ptr->m_ptr->get_remaining_confusion() + 10 + randint0(creature.get_level()) / 5);
    }
}

/*!
 * @brief 打撃でモンスターを朦朧とさせる処理
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 * @param can_resist レベルで抵抗可能ならTRUE、できないならFALSE
 * @details
 * 魔術属性
 */
static void attack_stun(CreatureEntity &creature, player_attack_type *pa_ptr, bool can_resist = true)
{
    auto &monrace = *pa_ptr->monrace;
    if (monrace.resistance_flags.has(MonsterResistanceType::NO_STUN)) {
        if (is_original_ap_and_seen(creature, *pa_ptr->m_ptr)) {
            monrace.get_known_resistances().set(MonsterResistanceType::NO_STUN);
        }
        msg_print(_("{}には効果がなかった。", "{} is unaffected."), str_upcase_first(pa_ptr->m_name));
    } else if (can_resist && evaluate_percent(monrace.level)) {
        msg_print(_("{}には効果がなかった。", "{} is unaffected."), str_upcase_first(pa_ptr->m_name));
    } else {
        msg_print(_("{}は朦朧としたようだ。", "{} appears stunned."), str_upcase_first(pa_ptr->m_name));
        (void)set_monster_stunned(*creature.get_floor(), pa_ptr->m_idx, pa_ptr->m_ptr->get_remaining_stun() + 10 + randint0(creature.get_level()) / 5);
    }
}

/*!
 * @brief 打撃でモンスターを恐怖させる処理
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 * @param can_resist レベルで抵抗可能ならTRUE、できないならFALSE
 * @details
 * 魔術属性
 */
static void attack_scare(CreatureEntity &creature, player_attack_type *pa_ptr, bool can_resist = true)
{
    auto &monrace = *pa_ptr->monrace;
    if (monrace.resistance_flags.has(MonsterResistanceType::NO_FEAR)) {
        if (is_original_ap_and_seen(creature, *pa_ptr->m_ptr)) {
            monrace.get_known_resistances().set(MonsterResistanceType::NO_FEAR);
        }
        msg_print(_("{}には効果がなかった。", "{} is unaffected."), str_upcase_first(pa_ptr->m_name));
    } else if (can_resist && evaluate_percent(monrace.level)) {
        msg_print(_("{}には効果がなかった。", "{} is unaffected."), str_upcase_first(pa_ptr->m_name));
    } else {
        msg_print(_("{}は恐怖して逃げ出した！", "{} flees in terror!"), str_upcase_first(pa_ptr->m_name));
        (void)set_monster_monfear(*creature.get_floor(), pa_ptr->m_idx, pa_ptr->m_ptr->get_remaining_fear() + 10 + randint0(creature.get_level()) / 5);
    }
}

/*!
 * @brief 打撃でモンスターを無力化する処理
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 * @details
 * 魔術属性
 */
static void attack_dispel(CreatureEntity &creature, player_attack_type *pa_ptr)
{
    if (pa_ptr->monrace->ability_flags.has_none_of(RF_ABILITY_ATTACK_MASK) && pa_ptr->monrace->ability_flags.has_none_of(RF_ABILITY_INDIRECT_MASK)) {
        return;
    }

    auto dd = 2;
    if (pa_ptr->m_ptr->get_timed_effect(CreatureTimedEffect::DECELERATION)) {
        dd += 1;
    }
    if (pa_ptr->m_ptr->get_timed_effect(CreatureTimedEffect::ACCELERATION)) {
        dd += 2;
    }
    if (pa_ptr->m_ptr->get_timed_effect(CreatureTimedEffect::INVULNERABILITY)) {
        dd += 3;
    }

    msg_print(_("武器が敵の魔力を吸い取った！", "The weapon drains mana from your enemy!"));
    dispel_monster_status(creature, pa_ptr->m_idx);

    auto sp = Dice::roll(dd, 8);
    creature.set_current_mp(std::min(creature.get_max_mp(), creature.get_current_mp() + sp));
    DeferredUpdateRequests::get_instance().set_flag(MainWindowRedrawingFlag::MP);
}

/*!
 * @brief 打撃でモンスターを調査する処理
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 * @details
 * 魔術属性
 */
static void attack_probe(CreatureEntity &creature, player_attack_type *pa_ptr)
{
    msg_print(_("刃が敵を調査した...", "The blade probed your enemy..."));
    msg_erase();
    msg_print(probed_monster_info(creature, *pa_ptr->m_ptr, *pa_ptr->monrace));
    msg_erase();
    const auto mes = pa_ptr->monrace->probe_lore();
    if (mes) {
        msg_print(*mes);
        msg_erase();
    }
}

/*!
 * @breif カオス武器でのテレポート・アウェイを行うか判定する (抵抗されたら無効)
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 * @return 抵抗されたらTRUE、アウェイされるならFALSE
 */
static bool judge_tereprt_resistance(CreatureEntity &creature, player_attack_type *pa_ptr)
{
    switch (judge_teleport_resistance(creature, *pa_ptr->m_ptr)) {
    case TeleportResistance::IMMUNE:
        msg_print(_("{}には効果がなかった。", "{} is unaffected!"), str_upcase_first(pa_ptr->m_name));
        return true;
    case TeleportResistance::RESISTED:
        msg_print(_("{}は抵抗力を持っている！", "{} resists!"), str_upcase_first(pa_ptr->m_name));
        return true;
    case TeleportResistance::NONE:
    default:
        return false;
    }
}

/*!
 * @brief カオス武器でのテレポート・アウェイを実行する
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 * @param num 現在の攻撃回数 (テレポートしてしまったら追加攻撃できないのでその補正)
 */
static void attack_teleport_away(CreatureEntity &creature, player_attack_type *pa_ptr, int *num)
{
    if (judge_tereprt_resistance(creature, pa_ptr)) {
        return;
    }

    msg_print(_("{}は消えた！", "{} disappears!"), str_upcase_first(pa_ptr->m_name));
    teleport_away(creature, pa_ptr->m_idx, 50, TELEPORT_PASSIVE);
    *num = pa_ptr->num_blow + 1;
    *(pa_ptr->mdeath) = true;
}

/*!
 * @brief カオス武器でのテレポート・アウェイを実行する
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 * @param y モンスターのY座標
 * @param x モンスターのX座標
 * @param num 現在の攻撃回数 (対象が消えてしまったら追加攻撃できないのでその補正)
 * @details 変身したモンスターは別の番号へ置き直されるので、対象の番号・参照・種族・名前を取り直す。
 * 変身にも元の種族での置き直しにも失敗すると対象は消えるので、残りの打撃を打ち切る。
 */
static void attack_polymorph(CreatureEntity &creature, player_attack_type *pa_ptr, POSITION y, POSITION x, int *num)
{
    const auto &monrace = *pa_ptr->monrace;
    if (monrace.kind_flags.has(MonsterKindType::UNIQUE) || monrace.misc_flags.has(MonsterMiscType::QUESTOR) || monrace.resistance_flags.has_any_of(RFR_EFF_RESIST_CHAOS_MASK)) {
        return;
    }

    if (polymorph_monster(creature, y, x)) {
        msg_print(_("{}は変化した！", "{} changes!"), str_upcase_first(pa_ptr->m_name));
        *(pa_ptr->fear) = false;
        pa_ptr->weak = false;
    } else {
        msg_print(_("{}には効果がなかった。", "{} is unaffected."), str_upcase_first(pa_ptr->m_name));
    }

    // 変身したモンスターは別の番号へ置き直されるので、番号・参照・種族・名前を取り直す
    pa_ptr->m_idx = pa_ptr->g_ptr->m_idx;
    pa_ptr->m_ptr = &creature.get_floor()->get_monster(pa_ptr->m_idx);
    if (!pa_ptr->m_ptr->is_valid()) {
        *num = pa_ptr->num_blow + 1;
        *(pa_ptr->mdeath) = true;
        return;
    }

    pa_ptr->r_idx = pa_ptr->m_ptr->get_r_idx();
    pa_ptr->monrace = pa_ptr->m_ptr->get_monrace_shared();
    angband_strcpy(pa_ptr->m_name, monster_desc(creature, *pa_ptr->m_ptr, 0), sizeof(pa_ptr->m_name));
}

/*!
 * @brief ゴールデンハンマーによるアイテム奪取処理
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 */
static void attack_golden_hammer(CreatureEntity &creature, player_attack_type *pa_ptr)
{
    auto &floor = *creature.get_floor();
    auto &monster = floor.get_monster(pa_ptr->m_idx);

    // [フェーズ A-4] inventory[] のパックスロットから先頭の有効アイテムを 1 個盗む
    INVENTORY_IDX src_slot = -1;
    for (INVENTORY_IDX i = 0; i < INVEN_PACK; i++) {
        if (monster.inventory[i]->is_valid()) {
            src_slot = i;
            break;
        }
    }
    if (src_slot < 0) {
        return;
    }

    auto &item_in_pack = *monster.inventory[src_slot];
    auto stolen = item_in_pack.clone();
    const auto item_name = describe_flavor(creature, stolen, OD_NAME_ONLY);
    stolen.held_m_idx = 0;
    stolen.marked.clear().set(OmType::TOUCHED);
    item_in_pack.wipe();
    if (monster.get_inven_cnt() > 0) {
    }
    msg_print(_("{}を奪った。", "You snatched {}."), item_name);
    creature.store_item(stolen);
}

/*!
 * @brief カオス武器その他でモンスターのステータスを変化させる
 * @param creature クリーチャーへの参照
 * @param pa_ptr 直接攻撃構造体への参照ポインタ
 * @param y モンスターのY座標
 * @param x モンスターのX座標
 * @param num 現在の攻撃回数
 */
void change_monster_stat(CreatureEntity &creature, player_attack_type *pa_ptr, const POSITION y, const POSITION x, int *num)
{
    auto should_confuse = creature.has_special_attack(ATTACK_CONFUSE);
    should_confuse |= pa_ptr->chaos_effect == CE_CONFUSION;
    should_confuse |= pa_ptr->mode == HISSATSU_CONF;
    should_confuse |= SpellHex(creature).is_spelling_specific(HEX_CONFUSION);
    if (should_confuse) {
        attack_confuse(creature, pa_ptr);
    }

    if (pa_ptr->magical_effect == MagicalBrandEffectType::STUN) {
        attack_stun(creature, pa_ptr, false);
    }

    if (pa_ptr->magical_effect == MagicalBrandEffectType::SCARE) {
        attack_scare(creature, pa_ptr, false);
    }

    if (pa_ptr->magical_effect == MagicalBrandEffectType::DISPELL) {
        attack_dispel(creature, pa_ptr);
    }

    if (pa_ptr->magical_effect == MagicalBrandEffectType::PROBE) {
        attack_probe(creature, pa_ptr);
    }

    if (pa_ptr->chaos_effect == CE_TELE_AWAY) {
        attack_teleport_away(creature, pa_ptr, num);
    }

    if (pa_ptr->chaos_effect == CE_POLYMORPH && (randint1(90) > pa_ptr->m_ptr->get_monrace().level)) {
        attack_polymorph(creature, pa_ptr, y, x, num);
    }

    const auto &item = *creature.inventory[enum2i(INVEN_MAIN_HAND) + pa_ptr->hand];
    if (item.is_specific_artifact(FixedArtifactId::G_HAMMER)) {
        attack_golden_hammer(creature, pa_ptr);
    }
}
