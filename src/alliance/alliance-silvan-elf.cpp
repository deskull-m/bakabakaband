#include "alliance/alliance-silvan-elf.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
int AllianceSilvanElf::calcImpressionPoint(const CreatureEntity &creature) const
{
    int impression = 0;
    impression += calcIronmanHostilityPenalty();

    impression += Alliance::calcPlayerPower(creature, 12, 25);

    // トールキンの善玉陣営: 善のアライメントほどそこそこプラス、悪の場合は大きめにマイナス
    impression += (creature.alignment > 0) ? creature.alignment : creature.alignment * 3;

    // シルヴァンエルフの指導者を殺害した場合の大幅減点
    const auto &monrace_list = MonraceList::get_instance();
    if (monrace_list.get_monrace(MonraceId::THRANDUIL).get_witnessed_kills_this_game() > 0) {
        impression -= 2000; // 森エルフの王『スランドゥイル』を殺害
    }
    if (monrace_list.get_monrace(MonraceId::LEGOLAS).get_witnessed_kills_this_game() > 0) {
        impression -= 1500; // 緑葉の『レゴラス』を殺害
    }

    return impression;
}

void AllianceSilvanElf::panishment(CreatureEntity &creature)
{
    auto impression = calcImpressionPoint(creature);
    if (isAnnihilated() || impression > -40) {
        return;
    }
}

bool AllianceSilvanElf::isAnnihilated()
{
    // 森エルフの王『スランドゥイル』と緑葉の『レゴラス』が両方とも存在しない場合、シルヴァンエルフは壊滅する
    return all_monraces_extinct({ MonraceId::THRANDUIL, MonraceId::LEGOLAS });
}
