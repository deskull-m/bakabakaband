#pragma once

#include "object-enchant/tr-types.h"
#include "system/angband.h"
#include <vector>

class CreatureEntity;
class ItemEntity;
class MonraceDefinition;
std::vector<tr_type> collect_soul_slay_candidates(const MonraceDefinition &monrace, const ItemEntity &weapon);
int synthesize_soul_into_weapon(CreatureEntity &creature, PRICE bcost);
