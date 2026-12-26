#include "alliance/alliance-golan.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"

int AllianceGOLAN::calcImpressionPoint([[maybe_unused]] const CreatureEntity &creature) const
{
    int impression = 0;
    impression += calcIronmanHostilityPenalty();

    impression += Alliance::calcPlayerPower(creature, 15, 12);
    impression -= MonraceList::get_instance().get_monrace(MonraceId::GOLAN_COLONEL).get_witnessed_kills_this_game() * 1200;
    impression -= MonraceList::get_instance().get_monrace(MonraceId::GOLAN_MAD).get_witnessed_kills_this_game() * 100;
    impression -= MonraceList::get_instance().get_monrace(MonraceId::GOLAN_RED_BELET).get_witnessed_kills_this_game() * 60;
    impression -= MonraceList::get_instance().get_monrace(MonraceId::GOLAN_OFFICER).get_witnessed_kills_this_game() * 10;
    impression -= MonraceList::get_instance().get_monrace(MonraceId::GOLAN_SOLDIER).get_witnessed_kills_this_game() * 2;
    return impression;
}

/*!
 * @brief GOLANアライアンスの壊滅判定
 * @return 壊滅しているかどうか
 * @details 総帥『カーネル』が存在しない場合に壊滅する
 */
bool AllianceGOLAN::isAnnihilated()
{
    // 総帥『カーネル』が存在しない場合、GOLANは壊滅する
    return all_monraces_extinct({ MonraceId::GOLAN_COLONEL });
}
