#pragma once

#include "monster-race/race-ability-flags.h"
#include "system/angband.h"
#include "util/flag-group.h"
#include "util/point-2d.h"
#include <memory>
#include <string>
#include <vector>

class CreatureEntity;
class MonraceDefinition;
struct melee_spell_type {
    melee_spell_type(CreatureEntity &creature, MONSTER_IDX m_idx);

    POSITION y = 0;
    POSITION x = 0;
    MONSTER_IDX target_idx = 0;
    int dam = 0;
    std::vector<MonsterAbilityType> spells{};
    bool can_remember = false;
    EnumClassFlagGroup<MonsterAbilityType> ability_flags{};
    std::string m_name = "";

    MONSTER_IDX m_idx;
    MonsterAbilityType thrown_spell;

    CreatureEntity *m_ptr;
    const CreatureEntity *t_ptr;
    std::shared_ptr<MonraceDefinition> monrace;
    bool see_m;
    bool maneable;
    bool pet;
    bool is_magic_prevented; //!< ダンジョンか足元の地形に魔法を封じられているか

    Pos2D get_position();
};
