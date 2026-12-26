#include "monster-floor/monster-death-recorder.h"
#include "alliance/alliance.h"
#include "monster-race/race-kind-flags.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "util/enum-converter.h"

namespace {
int get_incident_count(const CreatureEntity &player, const std::string &incident_id)
{
    const auto it = player.incident_tree.find(incident_id);
    return it != player.incident_tree.end() ? it->second : 0;
}

std::string make_monrace_incident_id(const std::string &prefix, MonraceId monrace_id)
{
    return prefix + std::to_string(enum2i(monrace_id));
}
}

/*!
 * @brief プレイヤー以外の手で死んだモンスターを記録する
 * @param player 記録先のプレイヤー
 * @param monster 死んだモンスター (フロアから消す前に呼ぶこと)
 * @details
 * ユニークはプレイヤー以外には殺されない (地震等で消えても後で再び現れる) ので数えない。
 * モンスター闘技場の試合も数えない。クローンはプレイヤーが倒した時と同じく数える。
 *
 * 「見た数」の条件はプレイヤーの撃破数 (r_pkills) と同じで、影武者は影武者として数える。
 * 化け狸とカメレオンは、プレイヤーが倒した時と同じく正体の種族で数える。
 */
void record_monster_death_by_others(CreatureEntity &player, const CreatureEntity &monster)
{
    if (AngbandSystem::get_instance().is_phase_out()) {
        return;
    }

    const auto &monrace = monster.get_real_monrace();
    if (monrace.kind_flags.has(MonsterKindType::UNIQUE) && !monster.is_cloned()) {
        return;
    }

    const auto monrace_id = monster.get_real_monrace_id();
    player.plus_incident_tree(INCIDENT_DEATH_BY_OTHERS, 1);
    player.plus_incident_tree(make_monrace_incident_id(INCIDENT_DEATH_BY_OTHERS_MONRACE_PREFIX, monrace_id), 1);
    if (monrace.alliance_idx != AllianceType::NONE) {
        player.plus_incident_tree(INCIDENT_DEATH_BY_OTHERS_ALLIANCE_PREFIX + get_alliance_type_tag(monrace.alliance_idx), 1);
    }

    if (!monster.is_visible_on_map() || player.is_hallucinated()) {
        return;
    }

    const auto apparent_monrace_id = monster.is_kage() ? MonraceId::KAGE : monrace_id;
    player.plus_incident_tree(INCIDENT_DEATH_BY_OTHERS_WITNESSED, 1);
    player.plus_incident_tree(make_monrace_incident_id(INCIDENT_DEATH_BY_OTHERS_WITNESSED_MONRACE_PREFIX, apparent_monrace_id), 1);
}

//! @brief プレイヤー以外の手で死んだモンスターの累計を返す
int get_death_by_others_count(const CreatureEntity &player)
{
    return get_incident_count(player, INCIDENT_DEATH_BY_OTHERS);
}

//! @brief プレイヤー以外の手で死んだモンスターのうち、死ぬのを見た数を返す
int get_witnessed_death_by_others_count(const CreatureEntity &player)
{
    return get_incident_count(player, INCIDENT_DEATH_BY_OTHERS_WITNESSED);
}

//! @brief プレイヤー以外の手で死んだ、指定したアライアンスのモンスターの数を返す
int get_death_by_others_count_of_alliance(const CreatureEntity &player, AllianceType alliance_id)
{
    return get_incident_count(player, INCIDENT_DEATH_BY_OTHERS_ALLIANCE_PREFIX + get_alliance_type_tag(alliance_id));
}

//! @brief プレイヤー以外の手で死んだ、指定した種族のモンスターの数を返す
int get_death_by_others_count_of_monrace(const CreatureEntity &player, MonraceId monrace_id)
{
    return get_incident_count(player, make_monrace_incident_id(INCIDENT_DEATH_BY_OTHERS_MONRACE_PREFIX, monrace_id));
}

//! @brief プレイヤー以外の手で死んだ、指定した種族のモンスターのうち、死ぬのを見た数を返す
int get_witnessed_death_by_others_count_of_monrace(const CreatureEntity &player, MonraceId monrace_id)
{
    return get_incident_count(player, make_monrace_incident_id(INCIDENT_DEATH_BY_OTHERS_WITNESSED_MONRACE_PREFIX, monrace_id));
}
