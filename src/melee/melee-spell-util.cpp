#include "melee/melee-spell-util.h"
#include "dungeon/dungeon-flag-types.h"
#include "floor/geometry.h"
#include "monster/monster-info.h"
#include "system/creature-entity.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/quest-definition.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/floor/floor-info.h"
#include "system/monrace/monrace-definition.h"

melee_spell_type::melee_spell_type(CreatureEntity &creature, MONSTER_IDX m_idx)
    : m_idx(m_idx)
    , thrown_spell(MonsterAbilityType::MAX)
{
    auto &floor = *creature.get_floor();
    this->m_ptr = &floor.get_monster(m_idx);
    this->t_ptr = nullptr;
    this->monrace = this->m_ptr->get_monrace_shared();
    this->see_m = is_seen(creature, *this->m_ptr);
    this->maneable = floor.has_los_at(this->m_ptr->get_position());
    this->pet = this->m_ptr->is_pet();
    const auto &dungeon = floor.get_dungeon_definition();
    const auto is_in_dungeon = floor.is_underground();
    const auto is_in_random_quest = floor.is_in_quest() && !QuestType::is_fixed(floor.quest_number);
    this->is_magic_prevented = dungeon.flags.has(DungeonFeatureType::NO_MAGIC) && is_in_dungeon && !is_in_random_quest;
    this->is_magic_prevented |= floor.has_terrain_characteristics(this->m_ptr->get_position(), TerrainCharacteristics::ANTI_MAGIC);
}

Pos2D melee_spell_type::get_position()
{
    return { this->y, this->x };
}
