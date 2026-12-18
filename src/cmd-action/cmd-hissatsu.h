#pragma once

#include <span>
#include <tl/optional.hpp>

class CreatureEntity;
void do_cmd_hissatsu(CreatureEntity &creature);
void do_cmd_gain_hissatsu(CreatureEntity &creature);
tl::optional<int> hissatsu_spell_id_of_choice(std::span<const int> selections, bool is_menu, int choice);
