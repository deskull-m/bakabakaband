#pragma once

#include "player/player-personality-types.h"
#include "player/player-sex.h"
#include <vector>

class CreatureEntity;
bool can_abandon_personality(player_personality_type personality);
bool can_acquire_personality(player_personality_type personality, player_sex psex);
std::vector<player_personality_type> collect_acquirable_personalities(player_personality_type current, player_sex psex);
void apply_personality_change(CreatureEntity &creature, player_personality_type new_personality);
bool change_personality(CreatureEntity &creature);
