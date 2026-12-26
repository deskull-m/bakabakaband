/*!
 * @file mind-dancer.h
 * @brief 踊り子の技 (足さばき・舞・決め技) の処理
 */

#pragma once

#include <tl/optional.hpp>

enum class MindDancerType : int;
class CreatureEntity;
bool cast_dancer_spell(CreatureEntity &creature, MindDancerType spell);
bool choose_dance(CreatureEntity &creature);

class MindDancer {
public:
    static tl::optional<int> get_spell_energy(MindDancerType spell);
};
