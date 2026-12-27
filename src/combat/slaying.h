#pragma once

#include "system/angband.h"

#include "combat/combat-options-type.h"
#include "effect/attribute-types.h"
#include "monster-race/race-kind-flags.h"
#include "object-enchant/tr-flags.h"

#include <tl/optional.hpp>

class ItemEntity;
class CreatureEntity;

//! スレイ・ブランドの倍率をどの攻撃のものにするか
enum class SlayingAttackType {
    MELEE, //!< 打撃と投擲
    SHOT, //!< 射撃 (弾・矢・ボルト)
};

MULTIPLY mult_slaying(CreatureEntity &creature, MULTIPLY mult, const TrFlags &flags, CreatureEntity &target, SlayingAttackType attack_type);
MULTIPLY mult_brand(CreatureEntity &creature, MULTIPLY mult, const TrFlags &flags, CreatureEntity &target, SlayingAttackType attack_type);
tl::optional<MULTIPLY> get_slay_multiplier(const TrFlags &flags, MonsterKindType kind, SlayingAttackType attack_type);
MULTIPLY get_brand_multiplier(SlayingAttackType attack_type);
MULTIPLY get_hurt_brand_multiplier(SlayingAttackType attack_type);
int calc_attack_damage_with_slay(CreatureEntity &creature, ItemEntity *o_ptr, int tdam, CreatureEntity &target, combat_options mode, bool thrown);
int calc_weapon_melee_damage(CreatureEntity &attacker, ItemEntity &weapon, CreatureEntity &target, int hand, int extra_damage_dice = 0);
int estimate_max_weapon_melee_damage(CreatureEntity &attacker, const ItemEntity &weapon, CreatureEntity &target);
int drain_life_to_attacker(CreatureEntity &attacker, const CreatureEntity &target, int amount);
int apply_weapon_vampiric_drain(CreatureEntity &attacker, const ItemEntity &weapon, const CreatureEntity &target, int weapon_damage);
tl::optional<int> poison_needle_blow_damage(const ItemEntity &weapon, const CreatureEntity &target);
bool does_weapon_cause_earthquake(const ItemEntity &weapon, int weapon_damage);
AttributeFlags melee_attribute(CreatureEntity &creature, ItemEntity *o_ptr, combat_options mode);
