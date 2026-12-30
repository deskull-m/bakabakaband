#pragma once

#include "system/angband.h"

class CreatureEntity;
class ItemEntity;
int calc_devour_nutrition(const ItemEntity &item);
int calc_devour_exp(PRICE value, int level);
int calc_devour_exp(const ItemEntity &item, int level);
void do_cmd_eat_food(CreatureEntity &creature);
void exe_eat_food(CreatureEntity &creature, INVENTORY_IDX i_idx);
