/*!
 * @file monster-attack-lose.h
 * @brief 病気や能力低下を与えるモンスターの打撃の処理
 */

#pragma once

class MonsterAttackPlayer;
class CreatureEntity;
void calc_blow_disease(CreatureEntity &creature, MonsterAttackPlayer *monap_ptr);
void calc_blow_lose_stat(CreatureEntity &creature, MonsterAttackPlayer *monap_ptr, int stat);
void calc_blow_lose_all(CreatureEntity &creature, MonsterAttackPlayer *monap_ptr);
