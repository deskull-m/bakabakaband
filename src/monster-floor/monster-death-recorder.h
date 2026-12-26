/*!
 * @file monster-death-recorder.h
 * @brief プレイヤー以外の手で死んだモンスターの記録
 * @details
 * プレイヤーが直接倒した数は MonraceDefinition の r_akills / r_pkills と
 * インシデント "KILL" 以下が数える。こちらはモンスター同士の争いや自滅で死んだ数を、
 * それらとは混ぜずに CreatureEntity::incident_tree へ数える (Issue #3380)。
 * インシデントは既にセーブデータの対象なので、セーブデータの形式は変わらない。
 */

#pragma once

#include <string>

enum class AllianceType : int;
enum class MonraceId : short;
class CreatureEntity;

//!< プレイヤー以外の手で死んだモンスターの累計
constexpr auto INCIDENT_DEATH_BY_OTHERS = "DEATH_BY_OTHERS";
//!< 同・プレイヤーが死ぬのを見た数
constexpr auto INCIDENT_DEATH_BY_OTHERS_WITNESSED = "DEATH_BY_OTHERS/WITNESSED";
//!< 同・アライアンス別 (見ていない分も含む)。後続はアライアンスのタグ
constexpr auto INCIDENT_DEATH_BY_OTHERS_ALLIANCE_PREFIX = "DEATH_BY_OTHERS/ALLIANCE/";
//!< 同・種族別 (見ていない分も含む)。後続は MonraceId の数値
constexpr auto INCIDENT_DEATH_BY_OTHERS_MONRACE_PREFIX = "DEATH_BY_OTHERS/MONRACE/";
//!< 同・種族別にプレイヤーが死ぬのを見た数。後続は MonraceId の数値
constexpr auto INCIDENT_DEATH_BY_OTHERS_WITNESSED_MONRACE_PREFIX = "DEATH_BY_OTHERS/WITNESSED/MONRACE/";

void record_monster_death_by_others(CreatureEntity &player, const CreatureEntity &monster);

int get_death_by_others_count(const CreatureEntity &player);
int get_witnessed_death_by_others_count(const CreatureEntity &player);
int get_death_by_others_count_of_alliance(const CreatureEntity &player, AllianceType alliance_id);
int get_death_by_others_count_of_monrace(const CreatureEntity &player, MonraceId monrace_id);
int get_witnessed_death_by_others_count_of_monrace(const CreatureEntity &player, MonraceId monrace_id);
