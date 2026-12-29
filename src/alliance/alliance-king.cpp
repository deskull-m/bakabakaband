#include "alliance/alliance-king.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
int AllianceKING::calcImpressionPoint([[maybe_unused]] const CreatureEntity &creature) const
{
    int impression = 0;
    impression += calcIronmanHostilityPenalty();

    impression += Alliance::calcPlayerPower(creature, 15, 15);

    // KINGアライアンスのモンスター撃破による印象値低下
    impression -= MonraceList::get_instance().get_monrace(MonraceId::KING_SOLDIER).get_kills_this_game() * 5;
    impression -= MonraceList::get_instance().get_monrace(MonraceId::KING_SPADE).get_kills_this_game() * 50;
    impression -= MonraceList::get_instance().get_monrace(MonraceId::KING_DIA).get_kills_this_game() * 50;
    impression -= MonraceList::get_instance().get_monrace(MonraceId::KING_CLUB).get_kills_this_game() * 50;
    impression -= MonraceList::get_instance().get_monrace(MonraceId::MR_HEART).get_kills_this_game() * 100;

    // KING『シン』が撃破されている場合の大幅減点
    if (MonraceList::get_instance().get_monrace(MonraceId::KING_SHIN).get_kills_this_game() > 0) {
        impression -= 300;
    }

    return impression;
}

bool AllianceKING::isAnnihilated()
{
    return all_monraces_extinct({ MonraceId::KING_SHIN });
}
