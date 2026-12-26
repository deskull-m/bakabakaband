/*!
 * @file equipment-info.h
 * @brief 装備の状態 (武器の有無・両手持ち・防具の重さなど) の判定
 */

#pragma once

#include "system/angband.h"

class CreatureEntity;
bool has_melee_weapon(CreatureEntity &creature, int i);
BIT_FLAGS16 empty_hands(CreatureEntity &creature, bool riding_control);
bool can_two_hands_wielding(CreatureEntity &creature);
int calc_armor_weight(CreatureEntity &creature);
bool heavy_armor(CreatureEntity &creature);
