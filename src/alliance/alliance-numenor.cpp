#include "alliance/alliance-numenor.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
int AllianceNumenor::calcImpressionPoint([[maybe_unused]] const CreatureEntity &creature) const
{
    int impression = 0;
    impression += calcIronmanHostilityPenalty();

    impression += Alliance::calcPlayerPower(creature, 10, 20);

    // ヌメノール・アライアンスに属するモンスターの撃破による印象値減少
    const auto &monrace_list = MonraceList::get_instance();

    // 黄金王『アル=ファラゾン』の撃破による大幅減点
    impression -= monrace_list.get_monrace(MonraceId::AR_PHARAZON).get_kills_this_game() * 700;

    // ヌメノール装甲歩兵の撃破による減点
    impression -= monrace_list.get_monrace(MonraceId::NUMENOR_INFANTRY).get_kills_this_game() * 10;

    return impression;
}

/*!
 * @brief ヌメノールのアライアンスが壊滅したかどうか判定する
 * @return 壊滅フラグ
 * @details 黄金王『アル=ファラゾン』が存在しない場合に壊滅する
 */
bool AllianceNumenor::isAnnihilated()
{
    // 黄金王『アル=ファラゾン』が存在しない場合、ヌメノールは壊滅する
    return all_monraces_extinct({ MonraceId::AR_PHARAZON });
}
