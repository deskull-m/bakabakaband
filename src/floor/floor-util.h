#pragma once

#include "util/point-2d.h"
#include <cstdint>
#include <functional>
#include <string>

class FloorType;
extern FloorType floor_info;

class CreatureEntity;
class ItemEntity;
void update_smell(FloorType &floor, const Pos2D &p_pos);
void forget_flow(FloorType &floor);
void wipe_o_list(FloorType &floor);
void for_each_item_held_by_monsters(FloorType &floor, const std::function<void(ItemEntity &)> &func);
Pos2D scatter(const FloorType &floor, const Pos2D &pos, int d, uint32_t mode);
std::string map_name(CreatureEntity &creature);
