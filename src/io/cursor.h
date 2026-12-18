#pragma once

#include "system/angband.h"
#include "util/point-2d.h"
#include <vector>

class CreatureEntity;
void move_cursor_relative(int row, int col);
void erase_path(CreatureEntity &creature, std::vector<Pos2D> &path_grids);
void print_path(CreatureEntity &creature, const Pos2D &pos, std::vector<Pos2D> &path_grids);
bool change_panel(CreatureEntity &creature, POSITION dy, POSITION dx);
void panel_bounds_center(void);
