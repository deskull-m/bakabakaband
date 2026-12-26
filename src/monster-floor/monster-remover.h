#pragma once

#include "system/creature-entity.h"
#include "util/point-2d.h"

class ItemEntity;

/*!
 * @brief モンスターをフロアから消すとき、その時点の所持品をどう扱うか
 */
enum class MonsterBelongings {
    LOST, //!< モンスターと共に失われる
    KEPT, //!< 呼出側が別の場所へ移している、または所在を別途解決済み
};

void release_lost_fixed_artifact(const ItemEntity &item);
void release_held_fixed_artifacts(const CreatureEntity &holder);
void delete_monster_idx(CreatureEntity &creature, short m_idx, MonsterBelongings belongings = MonsterBelongings::LOST);
void wipe_monsters_list(CreatureEntity &creature);
void delete_monster(CreatureEntity &creature, const Pos2D &pos);
