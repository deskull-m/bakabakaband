#pragma once

#include "system/angband.h"
#include <string>
#include <tl/optional.hpp>

enum class DungeonId;
class FloorType;
class Grid;

tl::optional<DungeonId> choose_portal_destination(DungeonId current_dungeon_id, int level);
void assign_portal_destinations(FloorType &floor);
tl::optional<DungeonId> get_portal_destination(const Grid &grid);
std::string describe_portal_destination(const Grid &grid, int level);
