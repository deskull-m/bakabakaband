#include "player/player-status-flags.h"
#include "artifact/fixed-art-types.h"
#include "inventory/inventory-slot-types.h"
#include "mind/mind-elementalist.h"
#include "mind/mind-priest.h"
#include "monster-race/race-feature-flags.h"
#include "monster-race/race-flags-resistance.h"
#include "mutation/mutation-flag-types.h"
#include "object-enchant/object-ego.h"
#include "object-enchant/tr-types.h"
#include "object-enchant/trc-types.h"
#include "object-hook/hook-weapon.h"
#include "player-ability/player-charisma.h"
#include "player-ability/player-constitution.h"
#include "player-ability/player-dexterity.h"
#include "player-ability/player-intelligence.h"
#include "player-ability/player-strength.h"
#include "player-ability/player-wisdom.h"
#include "player-base/player-class.h"
#include "player-base/player-race.h"
#include "player-info/class-info.h"
#include "player-info/equipment-info.h"
#include "player-info/mimic-info-table.h"
#include "player-status/player-basic-statistics.h"
#include "player-status/player-hand-types.h"
#include "player-status/player-infravision.h"
#include "player-status/player-speed.h"
#include "player-status/player-stealth.h"
#include "player/attack-defense-types.h"
#include "player/digestion-processor.h"
#include "player/player-realm.h"
#include "player/player-skill.h"
#include "player/player-status.h"
#include "player/race-info-table.h"
#include "player/special-defense-types.h"
#include "realm/realm-hex-numbers.h"
#include "realm/realm-song-numbers.h"
#include "realm/realm-types.h"
#include "spell-realm/spells-hex.h"
#include "spell-realm/spells-song.h"
#include "sv-definition/sv-weapon-types.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "util/bit-flags-calculator.h"
#include "util/string-processor.h"

namespace {
/*!
 * @brief モンスターとしてゲームを始めたプレイヤーか
 * @details 敵モンスターは除く (敵モンスターの種族由来の耐性は CreatureEntity の virtual が別に集計する)
 */
bool is_playing_as_monster(const CreatureEntity &creature)
{
    return creature.is_player() && (creature.get_r_idx() != MonraceId::PLAYER);
}

/*!
 * @brief 特性フラグに対応するモンスター種族の耐性・弱点フラグを返す
 * @details 対応は敵モンスターの耐性判定 (CreatureEntity::has_resist_fire() 等) と同じ
 */
EnumClassFlagGroup<MonsterResistanceType> get_monster_resistances_for(tr_type tr_flag)
{
    using Mrt = MonsterResistanceType;
    switch (tr_flag) {
    case TR_RES_ACID:
        return { Mrt::RESIST_ACID, Mrt::IMMUNE_ACID };
    case TR_RES_ELEC:
        return { Mrt::RESIST_ELEC, Mrt::IMMUNE_ELEC };
    case TR_RES_FIRE:
        return { Mrt::RESIST_FIRE, Mrt::IMMUNE_FIRE };
    case TR_RES_COLD:
        return { Mrt::RESIST_COLD, Mrt::IMMUNE_COLD };
    case TR_RES_POIS:
        return { Mrt::RESIST_POISON, Mrt::IMMUNE_POISON };
    case TR_RES_CONF:
        return { Mrt::NO_CONF };
    case TR_RES_FEAR:
        return { Mrt::NO_FEAR };
    case TR_RES_SOUND:
        return { Mrt::RESIST_SOUND };
    case TR_RES_LITE:
        return { Mrt::RESIST_LITE };
    case TR_RES_DARK:
        return { Mrt::RESIST_DARK };
    case TR_RES_CHAOS:
        return { Mrt::RESIST_CHAOS };
    case TR_RES_DISEN:
        return { Mrt::RESIST_DISENCHANT };
    case TR_RES_SHARDS:
        return { Mrt::RESIST_SHARDS };
    case TR_RES_NEXUS:
        return { Mrt::RESIST_NEXUS };
    case TR_RES_NETHER:
        return { Mrt::RESIST_NETHER };
    case TR_RES_TIME:
        return { Mrt::RESIST_TIME };
    case TR_RES_WATER:
        return { Mrt::RESIST_WATER };
    case TR_IM_ACID:
        return { Mrt::IMMUNE_ACID };
    case TR_IM_ELEC:
        return { Mrt::IMMUNE_ELEC };
    case TR_IM_FIRE:
        return { Mrt::IMMUNE_FIRE };
    case TR_IM_COLD:
        return { Mrt::IMMUNE_COLD };
    case TR_VUL_ACID:
        return { Mrt::HURT_ACID };
    case TR_VUL_ELEC:
        return { Mrt::HURT_ELEC };
    case TR_VUL_FIRE:
        return { Mrt::HURT_FIRE };
    case TR_VUL_COLD:
        return { Mrt::HURT_COLD };
    case TR_VUL_LITE:
        return { Mrt::HURT_LITE };
    default:
        return {};
    }
}

/*!
 * @brief モンスターとしてゲームを始めたプレイヤーが、その種族の地形移動能力を持つか
 */
bool has_monster_feature_as_player(const CreatureEntity &creature, MonsterFeatureType feature)
{
    return is_playing_as_monster(creature) && creature.get_monrace().feature_flags.has(feature);
}

/*!
 * @brief 指定した特性フラグが得られている要因となる flag_cause 型のうち以下の基本的な物のフラグ集合を取得する
 * 装備品のアイテムスロット / 種族上の体得 / 職業上の体得
 * @param tr_flag 特性フラグ
 * @return tr_flag が得られる要因となるフラグの集合
 */
BIT_FLAGS common_cause_flags(CreatureEntity &creature, tr_type tr_flag)
{
    BIT_FLAGS result = check_equipment_flags(creature, tr_flag);

    // モンスターとしてゲームを始めたプレイヤーは、その種族が本来持つ耐性・弱点を種族由来として持つ
    if (has_monster_resistance_as_player(creature, tr_flag)) {
        set_bits(result, FLAG_CAUSE_RACE);
    }

    if (CreatureRace(&creature).tr_flags().has(tr_flag)) {
        set_bits(result, FLAG_CAUSE_RACE);
    }

    if (CreatureClass(creature).tr_flags().has(tr_flag)) {
        set_bits(result, FLAG_CAUSE_CLASS);
    }

    if (CreatureClass(creature).stance_tr_flags().has(tr_flag)) {
        set_bits(result, FLAG_CAUSE_STANCE);
    }

    return result;
}

}

/*!
 * @brief モンスターとしてゲームを始めたプレイヤーが、その種族が本来持つ耐性・弱点として特性フラグを持つか
 * @param creature クリーチャーへの参照
 * @param tr_flag 特性フラグ
 * @return 持つなら true。通常のプレイヤーと敵モンスターは常に false
 */
bool has_monster_resistance_as_player(const CreatureEntity &creature, tr_type tr_flag)
{
    if (!is_playing_as_monster(creature)) {
        return false;
    }

    // テレパシーは耐性ではないが、種族が本来持つ能力として同じく種族由来で持つ (#9730)
    if (tr_flag == TR_TELEPATHY) {
        return creature.get_monrace().misc_flags.has(MonsterMiscType::TELEPATHY);
    }

    const auto &monrace_resistances = creature.get_monrace().resistance_flags;
    using Mrt = MonsterResistanceType;

    // 盲目・呪いの耐性は敵モンスター側に対応する耐性が無いので、全属性に完全な耐性を持つ種族だけが持つ
    if ((tr_flag == TR_RES_BLIND) || (tr_flag == TR_RES_CURSE)) {
        return monrace_resistances.has(Mrt::RESIST_ALL);
    }

    const auto resistances = get_monster_resistances_for(tr_flag);
    if (resistances.none()) {
        return false;
    }

    if (monrace_resistances.has_any_of(resistances)) {
        return true;
    }

    // 全属性に完全な耐性を持つ種族 (はぐれメタル等) は、弱点以外の耐性・免疫を全て持つ (#9647)
    const EnumClassFlagGroup<Mrt> vulnerabilities{ Mrt::HURT_ACID, Mrt::HURT_ELEC, Mrt::HURT_FIRE, Mrt::HURT_COLD, Mrt::HURT_LITE };
    return monrace_resistances.has(Mrt::RESIST_ALL) && !resistances.has_any_of(vulnerabilities);
}

/*!
 * @brief モンスターとしてゲームを始めたプレイヤーが、全属性に完全な耐性を持つ種族か
 * @details 敵モンスターの RESIST_ALL と同じく、魔法・ブレス・ボルト等の効果を完全に無効化する (#9647)
 * @param creature クリーチャーへの参照
 * @return 持つなら true。通常のプレイヤーと敵モンスターは常に false
 */
bool has_monster_total_immunity_as_player(const CreatureEntity &creature)
{
    return is_playing_as_monster(creature) && creature.get_monrace().resistance_flags.has(MonsterResistanceType::RESIST_ALL);
}

/*!
 * @brief モンスターとしてゲームを始めたプレイヤーが、最大HPを固定される種族 (FIXED_HP) か
 * @details はぐれメタルのように打たれ弱さが種族の特徴である種族は、レベルや耐久に依らず
 * 最大HPを種族の HP ダイスの期待値に固定する
 * @param creature クリーチャーへの参照
 * @return 固定されるなら true。通常のプレイヤーと敵モンスターは常に false
 */
bool has_monster_fixed_hp_as_player(const CreatureEntity &creature)
{
    return is_playing_as_monster(creature) && creature.get_monrace().misc_flags.has(MonsterMiscType::FIXED_HP);
}

/*!
 * @brief モンスターとしてゲームを始めたプレイヤーが、全てのアイテムを捕食できる種族 (ALL_EAT) か
 * @details この種族は食べ過ぎにもならない (set_food())
 * @param creature クリーチャーへの参照
 * @return 捕食できるなら true。通常のプレイヤーと敵モンスターは常に false
 */
bool can_eat_all_items_as_player(const CreatureEntity &creature)
{
    return is_playing_as_monster(creature) && creature.get_monrace().misc_flags.has(MonsterMiscType::ALL_EAT);
}

/*!
 * @brief モンスターとしてゲームを始めたプレイヤーが、その種族が本来持つ耐性・弱点として持つ特性フラグを全て返す
 * @param creature クリーチャーへの参照
 * @return 特性フラグの集合。通常のプレイヤーと敵モンスターは空
 */
TrFlags get_monster_resistance_flags_as_player(const CreatureEntity &creature)
{
    TrFlags flags;
    for (auto i = 0; i < TR_FLAG_MAX; i++) {
        const auto tr_flag = static_cast<tr_type>(i);
        if (has_monster_resistance_as_player(creature, tr_flag)) {
            flags.set(tr_flag);
        }
    }

    return flags;
}

constexpr auto SPELL_SW = 22;
constexpr auto SPELL_WALL = 20;

BIT_FLAGS convert_inventory_slot_type_to_flag_cause(inventory_slot_type inventory_slot)
{
    switch (inventory_slot) {
    case INVEN_MAIN_HAND:
        return FLAG_CAUSE_INVEN_MAIN_HAND;
    case INVEN_SUB_HAND:
        return FLAG_CAUSE_INVEN_SUB_HAND;
    case INVEN_BOW:
        return FLAG_CAUSE_INVEN_BOW;
    case INVEN_MAIN_RING:
        return FLAG_CAUSE_INVEN_MAIN_RING;
    case INVEN_SUB_RING:
        return FLAG_CAUSE_INVEN_SUB_RING;
    case INVEN_NECK:
        return FLAG_CAUSE_INVEN_NECK;
    case INVEN_LITE:
        return FLAG_CAUSE_INVEN_LITE;
    case INVEN_BODY:
        return FLAG_CAUSE_INVEN_BODY;
    case INVEN_OUTER:
        return FLAG_CAUSE_INVEN_OUTER;
    case INVEN_HEAD:
        return FLAG_CAUSE_INVEN_HEAD;
    case INVEN_ARMS:
        return FLAG_CAUSE_INVEN_ARMS;
    case INVEN_FEET:
        return FLAG_CAUSE_INVEN_FEET;
    case INVEN_ASSHOLE:
        return FLAG_CAUSE_INVEN_ASSHOLE;

    default:
        return 0;
    }
}

/*!
 * @brief 装備による所定の特性フラグを得ているかを一括して取得する関数。
 */
BIT_FLAGS check_equipment_flags(CreatureEntity &creature, tr_type tr_flag)
{
    ItemEntity *o_ptr;
    BIT_FLAGS result = 0L;
    for (const auto i_idx : INVEN_WIELDING_SLOTS) {
        o_ptr = creature.inventory[i_idx].get();
        if (!o_ptr->is_valid()) {
            continue;
        }

        const auto flags = o_ptr->get_flags();

        if (flags.has(tr_flag)) {
            set_bits(result, convert_inventory_slot_type_to_flag_cause(i_idx));
        }
    }

    // [Phase 2.6] 拡張装備スロット (モンスターのみ) も集計対象に含める
    for (const auto &item_ptr : creature.get_extended_inventory()) {
        if (!item_ptr || !item_ptr->is_valid()) {
            continue;
        }
        if (item_ptr->get_flags().has(tr_flag)) {
            set_bits(result, FLAG_CAUSE_INVEN_EXTENDED);
        }
    }
    return result;
}

BIT_FLAGS player_flags_brand_pois(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_BRAND_POIS);

    if (creature.has_special_attack(ATTACK_POIS)) {
        set_bits(result, FLAG_CAUSE_MAGIC_TIME_EFFECT);
    }

    return result;
}

BIT_FLAGS player_flags_brand_acid(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_BRAND_ACID);

    if (creature.has_special_attack(ATTACK_ACID)) {
        set_bits(result, FLAG_CAUSE_MAGIC_TIME_EFFECT);
    }

    return result;
}

BIT_FLAGS player_flags_brand_elec(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_BRAND_ELEC);

    if (creature.has_special_attack(ATTACK_ELEC)) {
        set_bits(result, FLAG_CAUSE_MAGIC_TIME_EFFECT);
    }

    return result;
}

BIT_FLAGS player_flags_brand_fire(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_BRAND_FIRE);

    if (creature.has_special_attack(ATTACK_FIRE)) {
        set_bits(result, FLAG_CAUSE_MAGIC_TIME_EFFECT);
    }

    return result;
}

BIT_FLAGS player_flags_brand_cold(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_BRAND_COLD);

    if (creature.has_special_attack(ATTACK_COLD)) {
        set_bits(result, FLAG_CAUSE_MAGIC_TIME_EFFECT);
    }

    return result;
}

/*!
 * @brief プレイヤーの所持するフラグのうち、tr_flagに対応するものを返す
 * @param creature クリーチャーへの参照
 * @param tr_flag 要求する装備フラグ
 */
BIT_FLAGS get_player_flags(CreatureEntity &creature, tr_type tr_flag)
{
    switch (tr_flag) {
    case TR_STR:
        return PlayerStrength(creature).get_all_flags();
    case TR_INT:
        return PlayerIntelligence(creature).get_all_flags();
    case TR_WIS:
        return PlayerWisdom(creature).get_all_flags();
    case TR_DEX:
        return PlayerDexterity(creature).get_all_flags();
    case TR_CON:
        return PlayerConstitution(creature).get_all_flags();
    case TR_CHR:
        return PlayerCharisma(creature).get_all_flags();
    case TR_MAGIC_MASTERY:
        return has_magic_mastery(creature);
    case TR_FORCE_WEAPON:
        return check_equipment_flags(creature, tr_flag);
    case TR_STEALTH:
        return PlayerStealth(creature).get_all_flags();
    case TR_SEARCH:
        return 0;
    case TR_INFRA:
        return PlayerInfravision(creature).get_all_flags();
    case TR_TUNNEL:
        return 0;
    case TR_SPEED:
        return PlayerSpeed(creature).get_all_flags();
    case TR_BLOWS:
        return 0;
    case TR_CHAOTIC:
    case TR_VAMPIRIC:
    case TR_SLAY_ANIMAL:
    case TR_SLAY_EVIL:
    case TR_SLAY_UNDEAD:
    case TR_SLAY_DEMON:
    case TR_SLAY_ORC:
    case TR_SLAY_TROLL:
    case TR_SLAY_GIANT:
    case TR_SLAY_DRAGON:
    case TR_SLAY_MALE:
    case TR_SLAY_FEMALE:
    case TR_KILL_DRAGON:
    case TR_KILL_MALE:
    case TR_KILL_FEMALE:
    case TR_VORPAL:
        return check_equipment_flags(creature, tr_flag);
    case TR_EARTHQUAKE:
        return has_earthquake(creature);
    case TR_BRAND_POIS:
        return player_flags_brand_pois(creature);
    case TR_BRAND_ACID:
        return player_flags_brand_acid(creature);
    case TR_BRAND_ELEC:
        return player_flags_brand_elec(creature);
    case TR_BRAND_FIRE:
        return player_flags_brand_fire(creature);
    case TR_BRAND_COLD:
        return player_flags_brand_cold(creature);

    case TR_SUST_STR:
        return has_sustain_str(creature);
    case TR_SUST_INT:
        return has_sustain_int(creature);
    case TR_SUST_WIS:
        return has_sustain_wis(creature);
    case TR_SUST_DEX:
        return has_sustain_dex(creature);
    case TR_SUST_CON:
        return has_sustain_con(creature);
    case TR_SUST_CHR:
        return has_sustain_chr(creature);
    case TR_RIDING:
        return check_equipment_flags(creature, tr_flag);
    case TR_EASY_SPELL:
        return has_easy_spell(creature);
    case TR_IM_ACID:
        return has_immune_acid(creature);
    case TR_IM_ELEC:
        return has_immune_elec(creature);
    case TR_IM_FIRE:
        return has_immune_fire(creature);
    case TR_IM_COLD:
        return has_immune_cold(creature);
    case TR_THROW:
        return check_equipment_flags(creature, tr_flag);
    case TR_REFLECT:
        return has_reflect(creature);
    case TR_FREE_ACT:
        return has_free_act(creature);
    case TR_HOLD_EXP:
        return has_hold_exp(creature);
    case TR_RES_ACID:
        return has_resist_acid(creature);
    case TR_RES_ELEC:
        return has_resist_elec(creature);
    case TR_RES_FIRE:
        return has_resist_fire(creature);
    case TR_RES_COLD:
        return has_resist_cold(creature);
    case TR_RES_POIS:
        return has_resist_pois(creature);
    case TR_RES_FEAR:
        return has_resist_fear(creature);
    case TR_RES_LITE:
        return has_resist_lite(creature);
    case TR_RES_DARK:
        return has_resist_dark(creature);
    case TR_RES_BLIND:
        return has_resist_blind(creature);
    case TR_RES_CONF:
        return has_resist_conf(creature);
    case TR_RES_SOUND:
        return has_resist_sound(creature);
    case TR_RES_SHARDS:
        return has_resist_shard(creature);
    case TR_RES_NETHER:
        return has_resist_neth(creature);
    case TR_RES_NEXUS:
        return has_resist_nexus(creature);
    case TR_RES_CHAOS:
        return has_resist_chaos(creature);
    case TR_RES_DISEN:
        return has_resist_disen(creature);
    case TR_RES_TIME:
        return has_resist_time(creature);
    case TR_RES_WATER:
        return has_resist_water(creature);
    case TR_RES_CURSE:
        return has_resist_curse(creature);

    case TR_SH_FIRE:
        return has_sh_fire(creature);
    case TR_SH_ELEC:
        return has_sh_elec(creature);
    case TR_SLAY_HUMAN:
        return check_equipment_flags(creature, tr_flag);
    case TR_SH_COLD:
        return has_sh_cold(creature);
    case TR_NO_TELE:
        return has_anti_tele(creature);
    case TR_NO_MAGIC:
        return has_anti_magic(creature);
    case TR_DEC_MANA:
        return has_dec_mana(creature);
    case TR_TY_CURSE:
        return check_equipment_flags(creature, tr_flag);
    case TR_WARNING:
        return has_warning(creature);
    case TR_HIDE_TYPE:
    case TR_SHOW_MODS:
    case TR_SLAY_GOOD:
        return check_equipment_flags(creature, tr_flag);
    case TR_LEVITATION:
        return has_levitation(creature);
    case TR_LITE_1:
        return has_lite(creature);
    case TR_SEE_INVIS:
        return has_see_inv(creature);
    case TR_TELEPATHY:
        return has_esp_telepathy(creature);
    case TR_SLOW_DIGEST:
        return has_slow_digest(creature);
    case TR_REGEN:
        return has_regenerate(creature);
    case TR_XTRA_MIGHT:
        return has_xtra_might(creature);
    case TR_XTRA_SHOTS:
    case TR_IGNORE_ACID:
    case TR_IGNORE_ELEC:
    case TR_IGNORE_FIRE:
    case TR_IGNORE_COLD:
    case TR_ACTIVATE:
    case TR_DRAIN_EXP:
    case TR_TELEPORT:
        return check_equipment_flags(creature, tr_flag);
    case TR_AGGRAVATE:
    case TR_NASTY_AGGRAVATE:
        return 0;
    case TR_BLESSED:
        return has_bless_blade(creature);
    case TR_BLESSED_EVIL:
        return has_evil_bless_blade(creature);
    case TR_XXX_94:
    case TR_KILL_GOOD:
    case TR_KILL_ANIMAL:
    case TR_KILL_EVIL:
    case TR_KILL_UNDEAD:
    case TR_KILL_DEMON:
    case TR_KILL_ORC:
    case TR_KILL_TROLL:
    case TR_KILL_GIANT:
    case TR_KILL_HUMAN:
        return check_equipment_flags(creature, tr_flag);
    case TR_ESP_ANIMAL:
        return has_esp_animal(creature);
    case TR_ESP_NASTY:
        return has_esp_nasty(creature);
    case TR_ESP_HOMO:
        return has_esp_homo(creature);
    case TR_ESP_UNDEAD:
        return has_esp_undead(creature);
    case TR_ESP_DEMON:
        return has_esp_demon(creature);
    case TR_ESP_ORC:
        return has_esp_orc(creature);
    case TR_ESP_TROLL:
        return has_esp_troll(creature);
    case TR_ESP_GIANT:
        return has_esp_giant(creature);
    case TR_ESP_DRAGON:
        return has_esp_dragon(creature);
    case TR_ESP_HUMAN:
        return has_esp_human(creature);
    case TR_ESP_EVIL:
        return has_esp_evil(creature);
    case TR_ESP_GOOD:
        return has_esp_good(creature);
    case TR_ESP_NONLIVING:
        return has_esp_nonliving(creature);
    case TR_ESP_UNIQUE:
        return has_esp_unique(creature);
    case TR_FULL_NAME:
    case TR_FIXED_FLAVOR:
    case TR_ADD_L_CURSE:
    case TR_ADD_H_CURSE:
    case TR_DRAIN_HP:
    case TR_DRAIN_MANA:
    case TR_LITE_2:
    case TR_LITE_3:
    case TR_LITE_M1:
    case TR_LITE_M2:
    case TR_LITE_M3:
    case TR_LITE_FUEL:
    case TR_CALL_ANIMAL:
    case TR_CALL_DEMON:
    case TR_CALL_DRAGON:
    case TR_CALL_UNDEAD:
    case TR_COWARDICE:
    case TR_LOW_MELEE:
    case TR_LOW_AC:
        return check_equipment_flags(creature, tr_flag);
    case TR_HARD_SPELL:
        return has_hard_spell(creature);
    case TR_FAST_DIGEST:
    case TR_SLOW_REGEN:
        return check_equipment_flags(creature, tr_flag);
    case TR_MIGHTY_THROW:
        return has_mighty_throw(creature);
    case TR_EASY2_WEAPON:
        return has_easy2_weapon(creature);
    case TR_DOWN_SAVING:
        return has_down_saving(creature);
    case TR_NO_AC:
        return has_no_ac(creature);
    case TR_XXX_142:
        return check_equipment_flags(creature, tr_flag);
    case TR_INVULN_ARROW:
        return has_invuln_arrow(creature);
    case TR_DARK_SOURCE:
    case TR_SUPPORTIVE:
    case TR_BERS_RAGE:
    case TR_BRAND_MAGIC:
        return check_equipment_flags(creature, tr_flag);
    case TR_IMPACT:
        return has_impact(creature);
    case TR_VUL_ACID:
        return has_vuln_acid(creature);
    case TR_VUL_COLD:
        return has_vuln_cold(creature);
    case TR_VUL_ELEC:
        return has_vuln_elec(creature);
    case TR_VUL_FIRE:
        return has_vuln_fire(creature);
    case TR_VUL_LITE:
        return has_vuln_lite(creature);
    case TR_IM_DARK:
        return has_immune_dark(creature);
    case TR_NASTY:
    case TR_JOKE:
    case TR_FULL_BODY:
    case TR_INDESTRUCTIBLE:
    case TR_NEVER_MOVE:
    case TR_INVEN_ACTIVATE:
        return 0;
    case TR_SELF_FIRE:
    case TR_SELF_COLD:
    case TR_SELF_ELEC:
    case TR_WORLD_END:
    case TR_PERSISTENT_CURSE:
    case TR_MEGATON_COIN:
        return check_equipment_flags(creature, tr_flag);
    case TR_VUL_CURSE:
        return has_vuln_curse(creature);
    case TR_SUSHI:
    case TR_STANDARDIZED:
        break;
    case TR_IM_LITE:
        return has_immune_lite(creature);

    case TR_FLAG_MAX:
        break;
    }
    return 0;
}

/*!
 * @brief プレイヤーが壁破壊進行を持っているかを返す。
 */
bool has_kill_wall(CreatureEntity &creature)
{
    if (creature.get_mimic_form() == MimicKindType::DEMON_LORD || music_singing(creature, MUSIC_WALL)) {
        return true;
    }

    // 騎乗中は従来どおり乗騎の能力で決まる
    if ((creature.get_riding() == 0) && has_monster_feature_as_player(creature, MonsterFeatureType::KILL_WALL)) {
        return true;
    }

    if (creature.get_riding() == 0) {
        return false;
    }

    const auto &riding_monster = creature.get_floor()->get_monster(creature.get_riding());
    const auto &riding_monrace = riding_monster.get_monrace();
    return riding_monrace.feature_flags.has(MonsterFeatureType::KILL_WALL);
}

/*!
 * @brief プレイヤーが壁通過を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたらTRUE
 * @details 騎乗状態でなければ、時限または種族特性で壁抜けできるか否か.
 * 騎乗状態ならば、そのモンスターとプレイヤーが両方壁抜けできるか否か.
 */
bool has_pass_wall(CreatureEntity &creature)
{
    auto can_player_pass_wall = creature.get_timed_effect(CreatureTimedEffect::WRAITH_FORM) > 0;
    can_player_pass_wall |= creature.get_timed_effect(CreatureTimedEffect::TIM_PASS_WALL) > 0;
    can_player_pass_wall |= CreatureRace(&creature).equals(PlayerRaceType::SPECTRE);
    can_player_pass_wall |= has_monster_feature_as_player(creature, MonsterFeatureType::PASS_WALL);
    if (creature.get_riding() == 0) {
        return can_player_pass_wall;
    }

    const auto &monster = creature.get_floor()->get_monster(creature.get_riding());
    const auto &monrace = monster.get_monrace();
    return can_player_pass_wall && monrace.feature_flags.has(MonsterFeatureType::PASS_WALL);
}

/*!
 * @brief プレイヤーが強力射を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_xtra_might(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_XTRA_MIGHT);
}

/*!
 * @brief プレイヤーが邪悪感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_evil(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_ESP_EVIL);
    if (PlayerRealm(creature).is_realm_hex()) {
        if (SpellHex(creature).is_spelling_specific(HEX_DETECT_EVIL)) {
            result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
        }
    }
    return result;
}

/*!
 * @brief プレイヤーが自然界の動物感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_animal(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_ANIMAL);
}

/*!
 * @brief プレイヤーがクッソ汚い奴らの感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_nasty(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_NASTY);
}

/*!
 * @brief プレイヤーがホモ（レズ）感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_homo(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_HOMO);
}

/*!
 * @brief プレイヤーがアンデッド感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_undead(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_UNDEAD);
}

/*!
 * @brief プレイヤーが悪魔感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_demon(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_DEMON);
}

/*!
 * @brief プレイヤーがオーク感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_orc(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_ORC);
}

/*!
 * @brief プレイヤーがトロル感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_troll(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_TROLL);
}

/*!
 * @brief プレイヤーが巨人感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_giant(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_GIANT);
}

/*!
 * @brief プレイヤーがドラゴン感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_dragon(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_DRAGON);
}

/*!
 * @brief プレイヤーが人間感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_human(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_HUMAN);
}

/*!
 * @brief プレイヤーが善良感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_good(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_GOOD);
}

/*!
 * @brief プレイヤーが無生物感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_nonliving(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_NONLIVING);
}

/*!
 * @brief プレイヤーがユニーク感知を持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_unique(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_ESP_UNIQUE);
}

/*!
 * @brief プレイヤーがテレパシーを持っているかを返す。
 * @param creature クリーチャーへの参照
 * @return 持っていたら所持前提ビットフラグを返す。
 */
BIT_FLAGS has_esp_telepathy(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_TELEPATHY);

    if (creature.is_time_limit_esp() || creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    if (creature.get_mutations().has(PlayerMutationType::ESP)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    return result;
}

/*!
 * @brief 善の神に祝福された装備をしている要因を返す
 * @param creature クリーチャーへの参照
 * @return 要因となるフラグの集合
 */
BIT_FLAGS has_bless_blade(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_BLESSED);
}

/*!
 * @brief 邪の神に祝福された装備をしている要因を返す
 * @param creature クリーチャーへの参照
 * @return 要因となるフラグの集合
 */
BIT_FLAGS has_evil_bless_blade(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_BLESSED_EVIL);
}

BIT_FLAGS has_easy2_weapon(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_EASY2_WEAPON);
}

BIT_FLAGS has_down_saving(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_DOWN_SAVING);
}

BIT_FLAGS has_no_ac(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_NO_AC);
}

BIT_FLAGS has_invuln_arrow(CreatureEntity &creature)
{
    if (creature.is_blind()) {
        return 0;
    }

    return common_cause_flags(creature, TR_INVULN_ARROW);
}

void check_no_flowed(CreatureEntity &creature)
{
    ItemEntity *o_ptr;
    bool has_sw = false, has_kabe = false;

    creature.set_no_flowed(false);

    if (has_pass_wall(creature) && !has_kill_wall(creature)) {
        creature.set_no_flowed(true);
        return;
    }

    PlayerRealm pr(creature);
    if (!pr.realm1().is_available()) {
        creature.set_no_flowed(false);
        return;
    }

    for (const auto i_idx : INVEN_PACK_SLOTS) {
        const auto &bi_key = creature.inventory[i_idx]->bi_key;
        if (bi_key == BaseitemKey(ItemKindType::NATURE_BOOK, 2)) {
            has_sw = true;
        }

        if (bi_key == BaseitemKey(ItemKindType::CRAFT_BOOK, 2)) {
            has_kabe = true;
        }
    }

    for (const auto this_o_idx : creature.get_floor()->grid_array[creature.y][creature.x].o_idx_list) {
        o_ptr = creature.get_floor()->o_list[this_o_idx].get();

        if (o_ptr->bi_key == BaseitemKey(ItemKindType::NATURE_BOOK, 2)) {
            has_sw = true;
        }
        if (o_ptr->bi_key == BaseitemKey(ItemKindType::CRAFT_BOOK, 2)) {
            has_kabe = true;
        }
    }

    CreatureClass pc(creature);
    if (has_sw && (pr.realm1().equals(RealmType::NATURE) || pr.realm2().equals(RealmType::NATURE) || pc.equals(PlayerClassType::SORCERER))) {
        const auto &spell = PlayerRealm::get_spell_info(RealmType::NATURE, SPELL_SW, pr.position_of(RealmType::NATURE));
        if (spell.can_learn_at(creature.get_level())) {
            creature.set_no_flowed(true);
        }
    }

    if (has_kabe && (pr.realm1().equals(RealmType::CRAFT) || pr.realm2().equals(RealmType::CRAFT) || pc.equals(PlayerClassType::SORCERER))) {
        const auto &spell = PlayerRealm::get_spell_info(RealmType::CRAFT, SPELL_WALL, pr.position_of(RealmType::CRAFT));
        if (spell.can_learn_at(creature.get_level())) {
            creature.set_no_flowed(true);
        }
    }
}

BIT_FLAGS has_mighty_throw(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_MIGHTY_THROW);
}

BIT_FLAGS has_dec_mana(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_DEC_MANA);
}

BIT_FLAGS has_reflect(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_REFLECT);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::WRAITH_FORM) || creature.get_timed_effect(CreatureTimedEffect::MAGICDEF) || creature.get_timed_effect(CreatureTimedEffect::TIM_REFLECT)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

/*!
 * @brief 暗視 (視界内の暗いグリッドも見通せる) を持つかを判定する
 * @details 忍者の職業特性に加え、モンスター種族 (モンスターとしてプレイしている場合を含む) は
 *          原則として暗がりで目が利くものとして種族由来の暗視を持つ。
 *          モンスターは光源を持たずに暗いダンジョンで暮らしているため、
 *          モンスターとしてプレイした際に暗がりで何も見えないのは不自然であるため。
 *          さらに暗黒領域の時限の暗視 (TIM_NIGHT_SIGHT) でも持つ。
 *          吸血鬼の種族も種族由来の暗視を持つ。変身していない吸血鬼と、
 *          吸血鬼に変身している間だけで、吸血鬼がほかの姿に変身している間は持たない。
 */
BIT_FLAGS has_see_nocto(CreatureEntity &creature)
{
    BIT_FLAGS result = FLAG_CAUSE_NONE;
    if (CreatureClass(creature).equals(PlayerClassType::NINJA)) {
        result |= FLAG_CAUSE_CLASS;
    }

    if (creature.get_timed_effect(CreatureTimedEffect::TIM_NIGHT_SIGHT) > 0) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    if (creature.get_r_idx() != MonraceId::PLAYER) {
        result |= FLAG_CAUSE_RACE;
        return result;
    }

    const auto mimic_form = creature.get_mimic_form();
    const auto is_vampire_race = (mimic_form == MimicKindType::NONE) && (creature.get_prace() == PlayerRaceType::VAMPIRE);
    if (is_vampire_race || (mimic_form == MimicKindType::VAMPIRE)) {
        result |= FLAG_CAUSE_RACE;
    }

    return result;
}

BIT_FLAGS has_warning(CreatureEntity &creature)
{
    BIT_FLAGS result = 0L;
    ItemEntity *o_ptr;

    for (const auto i_idx : INVEN_WIELDING_SLOTS) {
        o_ptr = creature.inventory[i_idx].get();
        if (!o_ptr->is_valid()) {
            continue;
        }

        const auto flags = o_ptr->get_flags();

        if (flags.has(TR_WARNING)) {
            if (!o_ptr->is_inscribed() || !angband_strchr(o_ptr->inscription->data(), '$')) {
                set_bits(result, convert_inventory_slot_type_to_flag_cause(i_idx));
            }
        }
    }
    return result;
}

BIT_FLAGS has_anti_magic(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_NO_MAGIC);
}

BIT_FLAGS has_anti_tele(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_NO_TELE);
}

BIT_FLAGS has_sh_fire(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SH_FIRE);

    if (creature.get_mutations().has(PlayerMutationType::FIRE_BODY)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    if (SpellHex(creature).is_spelling_specific(HEX_DEMON_AURA) || creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::TIM_SH_FIRE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_sh_elec(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SH_ELEC);

    if (creature.get_mutations().has(PlayerMutationType::ELEC_TOUC)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    if (SpellHex(creature).is_spelling_specific(HEX_SHOCK_CLOAK) || creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_sh_cold(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SH_COLD);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || SpellHex(creature).is_spelling_specific(HEX_ICE_ARMOR)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_easy_spell(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_EASY_SPELL);
}

BIT_FLAGS has_hard_spell(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_HARD_SPELL);
}

BIT_FLAGS has_hold_exp(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_HOLD_EXP);

    if (creature.ppersonality == PERSONALITY_MUNCHKIN) {
        result |= FLAG_CAUSE_PERSONALITY;
    }

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_see_inv(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SEE_INVIS);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::TIM_INVIS)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_magic_mastery(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_MAGIC_MASTERY);
}

BIT_FLAGS has_free_act(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_FREE_ACT);

    if (creature.get_mutations().has(PlayerMutationType::MOTION)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::MAGICDEF)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_sustain_str(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SUST_STR);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_sustain_int(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SUST_INT);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_sustain_wis(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SUST_WIS);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_sustain_dex(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SUST_DEX);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_sustain_con(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SUST_CON);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_sustain_chr(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SUST_CHR);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

/*!
 * @brief 指定した能力値を維持している要因を返す
 * @param creature クリーチャーへの参照
 * @param stat 能力値の種類 (A_STR から A_CHR まで)
 * @return 維持している要因のフラグ。維持していなければ 0
 */
BIT_FLAGS has_sustain_stat(CreatureEntity &creature, int stat)
{
    return get_player_flags(creature, TR_SUST_STATUS_LIST[stat]);
}

BIT_FLAGS has_levitation(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_LEVITATION);

    if (creature.get_mutations().has(PlayerMutationType::WINGS)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::MAGICDEF)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    if (creature.get_timed_effect(CreatureTimedEffect::TIM_LEVITATION)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    // 乗馬中は実際に浮遊するかどうかは乗馬中のモンスターに依存する
    if (creature.get_riding() == 0) {
        return result;
    }

    const auto &monster = creature.get_floor()->get_monster(creature.get_riding());
    const auto &monrace = monster.get_monrace();
    return monrace.feature_flags.has(MonsterFeatureType::CAN_FLY) ? FLAG_CAUSE_RIDING : FLAG_CAUSE_NONE;
}

bool has_can_swim(CreatureEntity &creature)
{
    if (creature.get_riding() == 0) {
        return false;
    }

    if (!creature.is_player()) {
        return false;
    }

    const auto &monster = creature.get_floor()->get_monster(creature.get_riding());
    const auto &monrace = monster.get_monrace();
    return monrace.feature_flags.has_any_of({ MonsterFeatureType::CAN_SWIM, MonsterFeatureType::AQUATIC });
}

BIT_FLAGS has_slow_digest(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_SLOW_DIGEST);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_regenerate(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_REGEN);

    if (creature.get_mutations().has(PlayerMutationType::REGEN)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    if (SpellHex(creature).is_spelling_specific(HEX_DEMON_AURA) || creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::TIM_REGEN)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    if (creature.get_mutations().has(PlayerMutationType::FLESH_ROT)) {
        result = 0L;
    }

    return result;
}

void update_curses(CreatureEntity &creature)
{
    ItemEntity *o_ptr;
    creature.clear_curses();
    creature.clear_curses_special();

    if (creature.ppersonality == PERSONALITY_SEXY) {
        creature.add_curse(CurseTraitType::AGGRAVATE);
    }
    if (creature.ppersonality == PERSONALITY_MESUGAKI) {
        creature.add_curse(CurseTraitType::AGGRAVATE);
    }

    for (const auto i_idx : INVEN_WIELDING_SLOTS) {
        o_ptr = creature.inventory[i_idx].get();
        if (!o_ptr->is_valid()) {
            continue;
        }
        const auto flags = o_ptr->get_flags();
        if (flags.has(TR_AGGRAVATE)) {
            creature.add_curse(CurseTraitType::AGGRAVATE);
        }
        if (flags.has(TR_NASTY_AGGRAVATE)) {
            creature.add_curse(CurseTraitType::NASTY_AGGRAVATE);
        }
        if (flags.has(TR_DRAIN_EXP)) {
            creature.add_curse(CurseTraitType::DRAIN_EXP);
        }
        if (flags.has(TR_TY_CURSE)) {
            creature.add_curse(CurseTraitType::TY_CURSE);
        }
        if (flags.has(TR_ADD_L_CURSE)) {
            creature.add_curse(CurseTraitType::ADD_L_CURSE);
        }
        if (flags.has(TR_ADD_H_CURSE)) {
            creature.add_curse(CurseTraitType::ADD_H_CURSE);
        }
        if (flags.has(TR_DRAIN_HP)) {
            creature.add_curse(CurseTraitType::DRAIN_HP);
        }
        if (flags.has(TR_DRAIN_MANA)) {
            creature.add_curse(CurseTraitType::DRAIN_MANA);
        }
        if (flags.has(TR_CALL_ANIMAL)) {
            creature.add_curse(CurseTraitType::CALL_ANIMAL);
        }
        if (flags.has(TR_CALL_DEMON)) {
            creature.add_curse(CurseTraitType::CALL_DEMON);
        }
        if (flags.has(TR_CALL_DRAGON)) {
            creature.add_curse(CurseTraitType::CALL_DRAGON);
        }
        if (flags.has(TR_CALL_UNDEAD)) {
            creature.add_curse(CurseTraitType::CALL_UNDEAD);
        }
        if (flags.has(TR_COWARDICE)) {
            creature.add_curse(CurseTraitType::COWARDICE);
        }
        if (flags.has(TR_LOW_MELEE)) {
            creature.add_curse(CurseTraitType::LOW_MELEE);
        }
        if (flags.has(TR_LOW_AC)) {
            creature.add_curse(CurseTraitType::LOW_AC);
        }
        if (flags.has(TR_HARD_SPELL)) {
            creature.add_curse(CurseTraitType::HARD_SPELL);
        }
        if (flags.has(TR_FAST_DIGEST)) {
            creature.add_curse(CurseTraitType::FAST_DIGEST);
        }
        if (flags.has(TR_SLOW_REGEN)) {
            creature.add_curse(CurseTraitType::SLOW_REGEN);
        }
        if (flags.has(TR_BERS_RAGE)) {
            creature.add_curse(CurseTraitType::BERS_RAGE);
        }
        if (flags.has(TR_PERSISTENT_CURSE)) {
            creature.add_curse(CurseTraitType::PERSISTENT_CURSE);
        }
        if (flags.has(TR_VUL_CURSE)) {
            creature.add_curse(CurseTraitType::VUL_CURSE);
        }

        auto obj_curse_flags = o_ptr->curse_flags;
        obj_curse_flags.reset({ CurseTraitType::CURSED, CurseTraitType::HEAVY_CURSE, CurseTraitType::PERMA_CURSE });
        creature.add_curses(obj_curse_flags);
        if (o_ptr->is_specific_artifact(FixedArtifactId::CHAINSWORD)) {
            creature.add_curse_special(CurseSpecialTraitType::CHAINSWORD);
        }

        if (flags.has(TR_TELEPORT)) {
            if (o_ptr->is_cursed()) {
                creature.add_curse(CurseTraitType::TELEPORT);
            } else {
                /* {.} will stop random teleportation. */
                if (o_ptr->is_inscribed() && angband_strchr(o_ptr->inscription->data(), '.')) {
                } else {
                    creature.add_curse_special(CurseSpecialTraitType::TELEPORT_SELF);
                }
            }
        }
    }

    if (creature.get_cursed_flags().has(CurseTraitType::TELEPORT)) {
        creature.remove_curse_special(CurseSpecialTraitType::TELEPORT_SELF);
    }
}

BIT_FLAGS has_impact(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_IMPACT);
}

BIT_FLAGS has_earthquake(CreatureEntity &creature)
{
    return common_cause_flags(creature, TR_EARTHQUAKE);
}

void update_extra_blows(CreatureEntity &creature)
{
    ItemEntity *o_ptr;
    creature.set_extra_blows(0, 0);
    creature.set_extra_blows(1, 0);

    const melee_type melee_type = player_melee_type(creature);
    const bool two_handed = (melee_type == MELEE_TYPE_WEAPON_TWOHAND || melee_type == MELEE_TYPE_BAREHAND_TWO);

    for (const auto i_idx : INVEN_WIELDING_SLOTS) {
        o_ptr = creature.inventory[i_idx].get();
        if (!o_ptr->is_valid()) {
            continue;
        }

        const auto flags = o_ptr->get_flags();
        if (flags.has(TR_BLOWS)) {
            if ((i_idx == INVEN_MAIN_HAND || i_idx == INVEN_MAIN_RING) && !two_handed) {
                creature.add_extra_blows(0, o_ptr->pval);
            } else if ((i_idx == INVEN_SUB_HAND || i_idx == INVEN_SUB_RING) && !two_handed) {
                creature.add_extra_blows(1, o_ptr->pval);
            } else {
                creature.add_extra_blows(0, o_ptr->pval);
                creature.add_extra_blows(1, o_ptr->pval);
            }
        }
    }
}

BIT_FLAGS has_resist_acid(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_ACID);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    result |= has_immune_acid(creature);

    return result;
}

BIT_FLAGS has_vuln_acid(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_VUL_ACID);

    if (creature.get_mutations().has(PlayerMutationType::VULN_ELEM)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    return result;
}

BIT_FLAGS has_resist_elec(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_ELEC);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    result |= has_immune_elec(creature);

    return result;
}

BIT_FLAGS has_vuln_elec(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_VUL_ELEC);

    if (creature.get_mutations().has(PlayerMutationType::VULN_ELEM)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    return result;
}

BIT_FLAGS has_resist_fire(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_FIRE);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    result |= has_immune_fire(creature);

    return result;
}

BIT_FLAGS has_vuln_fire(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_VUL_FIRE);

    if (creature.get_mutations().has(PlayerMutationType::VULN_ELEM)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    return result;
}

BIT_FLAGS has_resist_cold(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_COLD);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    result |= has_immune_cold(creature);

    return result;
}

BIT_FLAGS has_vuln_cold(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_VUL_COLD);

    if (creature.get_mutations().has(PlayerMutationType::VULN_ELEM)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    return result;
}

BIT_FLAGS has_resist_pois(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_POIS);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_conf(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_CONF);

    if (creature.ppersonality == PERSONALITY_CHARGEMAN || creature.ppersonality == PERSONALITY_MUNCHKIN) {
        result |= FLAG_CAUSE_PERSONALITY;
    }

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::MAGICDEF)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_sound(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_SOUND);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_lite(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_LITE) | common_cause_flags(creature, TR_IM_LITE);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::TIM_RES_LITE) || creature.get_mimic_form() == MimicKindType::DEMIGOD) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_vuln_lite(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_VUL_LITE);

    if (creature.get_timed_effect(CreatureTimedEffect::WRAITH_FORM)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_dark(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_DARK) | common_cause_flags(creature, TR_IM_DARK);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::TIM_RES_DARK) || creature.get_timed_effect(CreatureTimedEffect::TIM_IMM_DARK)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_chaos(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_CHAOS);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_disen(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_DISEN);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_shard(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_SHARDS);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_nexus(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_NEXUS);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_blind(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_BLIND);

    if (creature.ppersonality == PERSONALITY_MUNCHKIN) {
        result |= FLAG_CAUSE_PERSONALITY;
    }

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::MAGICDEF)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_neth(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_NETHER);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::TIM_RES_NETHER)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_time(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_TIME);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::TIM_RES_TIME)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_resist_water(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_WATER);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

/*!
 * @brief 呪力耐性を所持しているかどうか
 * @param creature クリーチャーへの参照
 * @return 呪力耐性を所持していればTRUE、なければFALSE
 */
BIT_FLAGS has_resist_curse(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_CURSE);

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

/*!
 * @brief 呪力弱点を所持しているかどうか
 * @param creature クリーチャーへの参照
 * @return 呪力弱点を所持していればTRUE、なければFALSE
 */
BIT_FLAGS has_vuln_curse(CreatureEntity &creature)
{
    ItemEntity *o_ptr;
    BIT_FLAGS result = 0L;
    for (const auto i_idx : INVEN_WIELDING_SLOTS) {
        o_ptr = creature.inventory[i_idx].get();
        if (!o_ptr->is_valid()) {
            continue;
        }

        const auto flags = o_ptr->get_flags();

        if (flags.has(TR_VUL_CURSE) || o_ptr->curse_flags.has(CurseTraitType::VUL_CURSE)) {
            set_bits(result, convert_inventory_slot_type_to_flag_cause(i_idx));
        }
    }

    return result;
}

/*!
 * @brief 呪力弱点かつ重く呪われている装備の有無
 * @param creature クリーチャーへの参照
 * @return 呪力弱点かつ重く呪われている装備があればTRUE、なければFALSE
 */
BIT_FLAGS has_heavy_vuln_curse(CreatureEntity &creature)
{
    ItemEntity *o_ptr;
    BIT_FLAGS result = 0L;
    for (const auto i_idx : INVEN_WIELDING_SLOTS) {
        o_ptr = creature.inventory[i_idx].get();
        if (!o_ptr->is_valid()) {
            continue;
        }

        const auto flags = o_ptr->get_flags();

        if ((flags.has(TR_VUL_CURSE) || o_ptr->curse_flags.has(CurseTraitType::VUL_CURSE)) && o_ptr->curse_flags.has(CurseTraitType::HEAVY_CURSE)) {
            set_bits(result, convert_inventory_slot_type_to_flag_cause(i_idx));
        }
    }

    return result;
}

BIT_FLAGS has_resist_fear(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_RES_FEAR);

    if (creature.get_mutations().has(PlayerMutationType::FEARLESS)) {
        result |= FLAG_CAUSE_MUTATION;
    }

    if (creature.is_hero() || creature.is_shero() || creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE) || creature.get_timed_effect(CreatureTimedEffect::TIM_RES_FEAR)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_immune_acid(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_IM_ACID);

    if (creature.get_timed_effect(CreatureTimedEffect::ELE_IMMUNE)) {
        if (creature.has_special_defense(DEFENSE_ACID)) {
            result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
        }
    }

    return result;
}

BIT_FLAGS has_immune_elec(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_IM_ELEC);

    if (creature.get_timed_effect(CreatureTimedEffect::ELE_IMMUNE)) {
        if (creature.has_special_defense(DEFENSE_ELEC)) {
            result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
        }
    }

    return result;
}

BIT_FLAGS has_immune_fire(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_IM_FIRE);

    if (creature.get_timed_effect(CreatureTimedEffect::ELE_IMMUNE)) {
        if (creature.has_special_defense(DEFENSE_FIRE)) {
            result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
        }
    }

    return result;
}

BIT_FLAGS has_immune_cold(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_IM_COLD);

    if (creature.get_timed_effect(CreatureTimedEffect::ELE_IMMUNE)) {
        if (creature.has_special_defense(DEFENSE_COLD)) {
            result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
        }
    }

    return result;
}

BIT_FLAGS has_immune_dark(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_IM_DARK);

    if (creature.get_timed_effect(CreatureTimedEffect::WRAITH_FORM) || creature.get_timed_effect(CreatureTimedEffect::TIM_IMM_DARK)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    return result;
}

BIT_FLAGS has_immune_lite(CreatureEntity &creature)
{
    BIT_FLAGS result = common_cause_flags(creature, TR_IM_LITE);
    if (creature.get_mimic_form() == MimicKindType::DEMIGOD) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }
    return result;
}

melee_type player_melee_type(CreatureEntity &creature)
{
    if (has_two_handed_weapons(creature)) {
        return MELEE_TYPE_WEAPON_TWOHAND;
    }

    if (has_melee_weapon(creature, INVEN_MAIN_HAND)) {
        if (has_melee_weapon(creature, INVEN_SUB_HAND)) {
            return MELEE_TYPE_WEAPON_DOUBLE;
        }
        return MELEE_TYPE_WEAPON_MAIN;
    }

    if (has_melee_weapon(creature, INVEN_SUB_HAND)) {
        return MELEE_TYPE_WEAPON_SUB;
    }

    if (empty_hands(creature, false) == (EMPTY_HAND_MAIN | EMPTY_HAND_SUB)) {
        return MELEE_TYPE_BAREHAND_TWO;
    }

    if (empty_hands(creature, false) == EMPTY_HAND_MAIN) {
        return MELEE_TYPE_BAREHAND_MAIN;
    }

    if (empty_hands(creature, false) == EMPTY_HAND_SUB) {
        return MELEE_TYPE_BAREHAND_SUB;
    }

    return MELEE_TYPE_SHIELD_DOUBLE;
}

/*
 * @brief 利き手で攻撃可能かどうかを判定する
 *        利き手で攻撃可能とは、利き手に武器を持っているか、
 *        利き手が素手かつ左手も素手もしくは盾を装備している事を意味する。
 * @details Includes martial arts and hand combats as weapons.
 */
bool can_attack_with_main_hand(CreatureEntity &creature)
{
    if (has_melee_weapon(creature, INVEN_MAIN_HAND)) {
        return true;
    }

    if ((empty_hands(creature, true) & EMPTY_HAND_MAIN) && !can_attack_with_sub_hand(creature)) {
        return true;
    }

    return false;
}

/*
 * @brief 非利き手で攻撃可能かどうかを判定する
 *        非利き手で攻撃可能とは、非利き手に武器を持っている事に等しい
 * @details Exclude martial arts and hand combats from weapons.
 */
bool can_attack_with_sub_hand(CreatureEntity &creature)
{
    return has_melee_weapon(creature, INVEN_SUB_HAND);
}

/*
 * @brief 両手持ち状態かどうかを判定する
 */
bool has_two_handed_weapons(CreatureEntity &creature)
{
    if (can_two_hands_wielding(creature)) {
        if (can_attack_with_main_hand(creature) && (empty_hands(creature, false) == EMPTY_HAND_SUB) && creature.inventory[INVEN_MAIN_HAND]->allow_two_hands_wielding()) {
            return true;
        } else if (can_attack_with_sub_hand(creature) && (empty_hands(creature, false) == EMPTY_HAND_MAIN) && creature.inventory[INVEN_SUB_HAND]->allow_two_hands_wielding()) {
            return true;
        }
    }
    return false;
}

BIT_FLAGS has_lite(CreatureEntity &creature)
{
    BIT_FLAGS result = 0L;
    // ここで判定する発光のうち、忍者が得ないのはマンチキンの性格の分だけ
    if ((creature.ppersonality == PERSONALITY_MUNCHKIN) && !CreatureClass(creature).equals(PlayerClassType::NINJA)) {
        result |= FLAG_CAUSE_PERSONALITY;
    }

    if (CreatureRace(&creature).tr_flags().has(TR_LITE_1)) {
        result |= FLAG_CAUSE_RACE;
    }

    if (creature.get_timed_effect(CreatureTimedEffect::ULTIMATE_RESISTANCE)) {
        result |= FLAG_CAUSE_MAGIC_TIME_EFFECT;
    }

    result |= has_sh_fire(creature);

    return result;
}

/*
 * @brief 両手持ちボーナスがもらえないかどうかを判定する。 / Does *not * get two hand wielding bonus.
 * @details
 *  Only can get hit bonuses when wieids an enough light weapon which is lighter than 5 times of weight limit.
 *  If its weight is 10 times heavier or more than weight limit, gets hit penalty in calc_to_hit().
 */
bool has_disable_two_handed_bonus(CreatureEntity &creature, int i)
{
    if (has_melee_weapon(creature, INVEN_MAIN_HAND + i) && has_two_handed_weapons(creature)) {
        auto *o_ptr = creature.inventory[INVEN_MAIN_HAND + i].get();
        int limit = calc_weapon_weight_limit(creature);

        /* Enable when two hand wields an enough light weapon */
        if (limit >= o_ptr->weight / 5) {
            return false;
        }
    }

    /* Disable when empty hands, one hand wieldings and heavy weapons */
    return true;
}

/*!
 * @brief ふさわしくない武器を持っているかどうかを返す。
 * @todo 相応しい時にFALSEで相応しくない時にTRUEという負論理は良くない、後で修正する
 */
bool is_wielding_icky_weapon(CreatureEntity &creature, int i)
{
    const auto *o_ptr = creature.inventory[INVEN_MAIN_HAND + i].get();
    CreatureClass pc(creature);
    if (pc.equals(PlayerClassType::PRIEST)) {
        return o_ptr->is_unsuitable_weapon_for_priest(get_priest_blessing(creature));
    }

    const auto tval = o_ptr->bi_key.tval();
    const auto has_no_weapon = (tval == ItemKindType::NONE) || (tval == ItemKindType::SHIELD);

    if (pc.equals(PlayerClassType::SORCERER)) {
        auto is_suitable_weapon = o_ptr->bi_key == BaseitemKey(ItemKindType::HAFTED, SV_WIZSTAFF);
        is_suitable_weapon |= o_ptr->bi_key == BaseitemKey(ItemKindType::HAFTED, SV_NAMAKE_HAMMER);
        return !has_no_weapon && !is_suitable_weapon;
    }

    return has_not_monk_weapon(creature, i) || has_not_ninja_weapon(creature, i);
}

/*!
 * @brief 乗馬にふさわしくない武器を持って乗馬しているかどうかを返す.
 * @param creature クリーチャーへの参照
 * @param i 武器を持っている手。0ならば利き手、1ならば反対の手
 */
bool is_wielding_icky_riding_weapon(CreatureEntity &creature, int i)
{
    if (!creature.is_player()) {
        return false;
    }

    const auto *o_ptr = creature.inventory[INVEN_MAIN_HAND + i].get();
    const auto flags = o_ptr->get_flags();
    const auto tval = o_ptr->bi_key.tval();
    const auto has_no_weapon = (tval == ItemKindType::NONE) || (tval == ItemKindType::SHIELD);
    const auto is_suitable = o_ptr->is_lance() || flags.has(TR_RIDING);
    return (creature.get_riding() > 0) && !has_no_weapon && !is_suitable;
}

bool has_not_ninja_weapon(CreatureEntity &creature, int i)
{
    if (!has_melee_weapon(creature, INVEN_MAIN_HAND + i)) {
        return false;
    }

    const auto &item = *creature.inventory[INVEN_MAIN_HAND + i];
    const auto tval = item.bi_key.tval();
    const auto sval = *item.bi_key.sval();
    return CreatureClass(creature).equals(PlayerClassType::NINJA) &&
           !((creature.weapon_exp_max[tval][sval] > PlayerSkill::weapon_exp_at(PlayerSkillRank::BEGINNER)) &&
               (creature.inventory[INVEN_SUB_HAND - i]->bi_key.tval() != ItemKindType::SHIELD));
}

bool has_not_monk_weapon(CreatureEntity &creature, int i)
{
    if (!has_melee_weapon(creature, INVEN_MAIN_HAND + i)) {
        return false;
    }

    const auto &item = *creature.inventory[INVEN_MAIN_HAND + i];
    const auto tval = item.bi_key.tval();
    const auto sval = *item.bi_key.sval();
    CreatureClass pc(creature);
    return pc.is_martial_arts_pro() && (creature.weapon_exp_max[tval][sval] == PlayerSkill::weapon_exp_at(PlayerSkillRank::UNSKILLED));
}

bool has_good_luck(CreatureEntity &creature)
{
    return (creature.ppersonality == PERSONALITY_LUCKY) || (creature.get_mutations().has(PlayerMutationType::GOOD_LUCK));
}

bool has_pervert_attraction(CreatureEntity &creature)
{
    return (creature.ppersonality == PERSONALITY_MESUGAKI) || (creature.get_mutations().has(PlayerMutationType::ATT_PERVERT));
}

/**
 * @brief プレイヤーが怒りを買う呪いを持っているかどうかを返す。
 * @note 馬鹿馬鹿独自仕様
 */
BIT_FLAGS player_aggravate_state(CreatureEntity &creature)
{
    auto flags = 0L;
    if (creature.get_cursed_flags().has(CurseTraitType::NASTY_AGGRAVATE)) {
        flags |= NASTY_AGGRAVATE;
    }

    if (creature.get_cursed_flags().has(CurseTraitType::AGGRAVATE)) {
        if ((CreatureRace(&creature).equals(PlayerRaceType::S_FAIRY)) && (creature.ppersonality != PERSONALITY_SEXY)) {
            return flags | AGGRAVATE_S_FAIRY;
        }
        return flags | AGGRAVATE_NORMAL;
    }

    return flags;
}

bool has_aggravate(CreatureEntity &creature)
{
    return player_aggravate_state(creature) & AGGRAVATE_NORMAL;
}

bool has_aggravate_nasty(CreatureEntity &creature)
{
    return player_aggravate_state(creature) & NASTY_AGGRAVATE;
}
