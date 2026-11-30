#pragma once

#include "autopick/autopick-methods-table.h"
#include "util/flag-group.h"
#include "util/point-2d.h"
#include <cstdint>
#include <tl/optional.hpp>

extern EnumClassFlagGroup<AutopickMethod> display_autopick;

class DisplaySymbolPair;
class CreatureEntity;
class FloorType;
bool is_revealed_wall(const FloorType &floor, const Pos2D &pos);
bool is_map_terrain_visible(const CreatureEntity &creature, const Pos2D &pos);
int decide_map_terrain_lighting(const CreatureEntity &creature, const Pos2D &pos);
DisplaySymbolPair map_info(CreatureEntity &creature, const Pos2D &pos);
tl::optional<uint8_t> get_monochrome_display_color(CreatureEntity &creature);
