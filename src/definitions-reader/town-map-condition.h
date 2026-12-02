#pragma once

#include <string_view>

class CreatureEntity;

bool is_town_map_condition_met(CreatureEntity &creature, std::string_view condition);
