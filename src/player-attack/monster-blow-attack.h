#pragma once

#include "system/angband.h"
#include <string>
#include <vector>

class CreatureEntity;

/*!
 * @brief モンスタープレイで素手のときに使う種族の打撃 1 つぶんの表示情報
 */
struct MonsterBlowSummary {
    std::string method; //!< 打撃の方法 (「噛む」等)
    std::string damage; //!< ダメージの表記 (「2d8+3」等)
};

bool can_use_monster_blows_as_player(CreatureEntity &creature);
std::vector<MonsterBlowSummary> describe_monster_blows_as_player(CreatureEntity &creature);
void exe_monster_blows_as_player(CreatureEntity &creature, POSITION y, POSITION x, bool *fear, bool *mdeath);
