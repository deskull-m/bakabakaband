#include "alliance/alliance-ashina-clan.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"

int AllianceAshinaClan::calcImpressionPoint(const CreatureEntity &creature) const
{
    int impression = 0;
    impression += Alliance::calcPlayerPower(creature, 5, 20);
    impression += calcIronmanHostilityPenalty();

    // 芦名一門のモンスター撃破による印象値低下
    const auto &monrace_list = MonraceList::get_instance();

    // ユニークモンスターの撃破による印象値減少（レベル×10）
    if (monrace_list.get_monrace(MonraceId::GENICHIRO_ASHINA).get_witnessed_kills_this_game() > 0) {
        impression -= 290; // 巴流『葦名弦一郎』を殺害 (レベル29 × 10)
    }
    if (monrace_list.get_monrace(MonraceId::NAOMORI_KAWARADA).get_witnessed_kills_this_game() > 0) {
        impression -= 230; // 侍大将『川原田直盛』を殺害 (レベル23 × 10)
    }
    if (monrace_list.get_monrace(MonraceId::SHIGENORI_YAMAUCHI).get_witnessed_kills_this_game() > 0) {
        impression -= 190; // 組頭『山内重則』を殺害 (レベル19 × 10)
    }

    // 一般モンスターの撃破による印象値減少（複数撃破可能なため撃破数に応じて減点）
    impression -= monrace_list.get_monrace(MonraceId::ASHINA_ASHIGARU).get_witnessed_kills_this_game() * 8; // 葦名の足軽 (レベル8 × 1)
    impression -= monrace_list.get_monrace(MonraceId::ASHINA_RYU_DISCIPLE).get_witnessed_kills_this_game() * 17; // 葦名流門弟 (レベル17 × 1)
    impression -= monrace_list.get_monrace(MonraceId::TARO_SOLDIER).get_witnessed_kills_this_game() * 26; // 太郎兵 (レベル26 × 1)
    impression -= monrace_list.get_monrace(MonraceId::CHAINED_OGRE_ASHINA).get_witnessed_kills_this_game() * 31; // 葦名の赤鬼 (レベル31 × 1)

    // 芦名一門全体の撃破数による追加ペナルティ
    const std::string alliance_kill_key = "KILL/ALLIANCE/ASHINA-CLAN";
    if (creature.incident_tree.count(alliance_kill_key)) {
        impression -= creature.incident_tree.at(alliance_kill_key) * 12; // 1体につき-12
    }

    return impression;
}
