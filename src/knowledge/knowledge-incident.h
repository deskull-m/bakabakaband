#pragma once

#include <iosfwd>

class CreatureEntity;
void write_incident_report(CreatureEntity &creature, std::ostream &fff);
void do_cmd_knowledge_incident(CreatureEntity &creature);
