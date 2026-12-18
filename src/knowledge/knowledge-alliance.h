#pragma once

#include <iosfwd>

class CreatureEntity;
void write_alliance_impression_summary(CreatureEntity &creature, std::ostream &fff);
void do_cmd_knowledge_alliance(CreatureEntity &creature, bool detail);
