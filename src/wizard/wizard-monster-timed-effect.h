/*!
 * @file wizard-monster-timed-effect.h
 * @brief デバッグコマンドからモンスターへ時限効果を付ける
 */

#pragma once

#include "system/creature-timed-effect-types.h"
#include <string>
#include <string_view>

class CreatureEntity;

std::string_view monster_timed_effect_label(CreatureTimedEffect effect);
std::string format_monster_timed_effect_message(std::string_view monster_name, CreatureTimedEffect effect, int turns);
void grant_monster_timed_effect(CreatureEntity &creature, CreatureTimedEffect effect, bool clears);
