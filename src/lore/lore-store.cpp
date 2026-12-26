/*!
 * @brief モンスターの思い出を記憶する処理
 */

#include "core/window-redrawer.h"
#include "monster/monster-info.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "tracking/lore-tracker.h"
#include <lore/lore-store.h>
#include <system/floor-type-definition.h>

template <class T>
static int count_lore_mflag_group(const EnumClassFlagGroup<T> &flags, const EnumClassFlagGroup<T> &r_flags)
{
    auto result_flags = flags;
    auto num = result_flags.reset(r_flags).count();
    return num;
}

/*!
 * @brief モンスターの調査による思い出補完処理 / Learn about a monster (by "probing" it)
 * @param creature クリーチャーへの参照
 * @param r_idx 補完されるモンスター種族ID
 * @return 明らかになった情報の度数
 * @details
 * Return the number of new flags learnt.  -Mogami-
 */
int lore_do_probe(CreatureEntity &creature, MonraceId r_idx)
{
    (void)creature;
    int n = 0;
    auto monrace = &MonraceList::get_instance().get_monrace(r_idx);
    if (monrace.get_woken_count() != MAX_UCHAR) {
        n++;
    }
    if (monrace.get_unnoticed_count() != MAX_UCHAR) {
        n++;
    }
    monrace.set_woken_count(MAX_UCHAR);
    monrace.set_unnoticed_count(MAX_UCHAR);

    // blows / r_blows は可変長 vector のため、実サイズで走査する。
    for (size_t i = 0; i < monrace.blows.size(); i++) {
        if (monrace.blows[i].effect != RaceBlowEffectType::NONE || monrace.blows[i].method != RaceBlowMethodType::NONE) {
            if (i >= monrace.get_seen_blows().size()) {
                monrace.get_seen_blows().resize(i + 1, 0);
            }
            if (monrace.get_seen_blows()[i] != MAX_UCHAR) {
                n++;
            }
            monrace.get_seen_blows()[i] = MAX_UCHAR;
        }
    }

    using Mdt = MonsterDropType;
    byte tmp_byte = (monrace.drop_flags.has(Mdt::DROP_4D2) ? 8 : 0);
    tmp_byte += (monrace.drop_flags.has(Mdt::DROP_3D2) ? 6 : 0);
    tmp_byte += (monrace.drop_flags.has(Mdt::DROP_2D2) ? 4 : 0);
    tmp_byte += (monrace.drop_flags.has(Mdt::DROP_1D2) ? 2 : 0);
    tmp_byte += (monrace.drop_flags.has(Mdt::DROP_90) ? 1 : 0);
    tmp_byte += (monrace.drop_flags.has(Mdt::DROP_60) ? 1 : 0);

    if (monrace.drop_flags.has_not(Mdt::ONLY_GOLD)) {
        if (monrace.get_most_items_dropped() != tmp_byte) {
            n++;
        }
        monrace.set_most_items_dropped(tmp_byte);
    }
    if (monrace.drop_flags.has_not(Mdt::ONLY_ITEM)) {
        if (monrace.get_most_gold_dropped() != tmp_byte) {
            n++;
        }
        monrace.set_most_gold_dropped(tmp_byte);
    }

    if (monrace.get_seen_spell_kinds_count() != MAX_UCHAR) {
        n++;
    }
    monrace.set_seen_spell_kinds_count(MAX_UCHAR);

    n += count_lore_mflag_group(monrace.resistance_flags, monrace.get_known_resistances());
    n += count_lore_mflag_group(monrace.ability_flags, monrace.get_known_abilities());
    n += count_lore_mflag_group(monrace.behavior_flags, monrace.get_known_habits());
    n += count_lore_mflag_group(monrace.drop_flags, monrace.get_known_drops());
    n += count_lore_mflag_group(monrace.feature_flags, monrace.get_known_movements());
    n += count_lore_mflag_group(monrace.special_flags, monrace.get_known_special_traits());
    n += count_lore_mflag_group(monrace.misc_flags, monrace.get_known_other_traits());

    monrace.get_known_resistances() = monrace.resistance_flags;
    monrace.get_known_abilities() = monrace.ability_flags;
    monrace.get_known_habits() = monrace.behavior_flags;
    monrace.get_known_drops() = monrace.drop_flags;
    monrace.get_known_movements() = monrace.feature_flags;
    monrace.get_known_special_traits() = monrace.special_flags;
    monrace.get_known_other_traits() = monrace.misc_flags;

    if (!monrace.knows_evolution()) {
        n++;
    }

    monrace.notice_evolution();
    if (LoreTracker::get_instance().is_tracking(r_idx)) {
        DeferredUpdateRequests::get_instance().set_flag(SubWindowRedrawingFlag::MONSTER_LORE);
    }

    return n;
}

/*!
 * @brief モンスターの撃破に伴うドロップ情報の記憶処理 / Take note that the given monster just dropped some treasure
 * @param creature クリーチャーへの参照
 * @param m_idx モンスター情報のID
 * @param num_item 手に入れたアイテム数
 * @param num_gold 手に入れた財宝の単位数
 */
void lore_treasure(CreatureEntity &creature, MONSTER_IDX m_idx, ITEM_NUMBER num_item, ITEM_NUMBER num_gold)
{
    auto &monster = creature.get_floor()->get_monster(m_idx);
    auto &monrace = monster.get_monrace();
    if (!monster.is_original_ap()) {
        return;
    }

    monrace.raise_most_items_dropped(num_item);
    monrace.raise_most_gold_dropped(num_gold);

    if (monrace.drop_flags.has(MonsterDropType::DROP_GOOD)) {
        monrace.get_known_drops().set(MonsterDropType::DROP_GOOD);
    }

    if (monrace.drop_flags.has(MonsterDropType::DROP_GREAT)) {
        monrace.get_known_drops().set(MonsterDropType::DROP_GREAT);
    }

    if (monrace.drop_flags.has(MonsterDropType::DROP_NASTY)) {
        monrace.get_known_drops().set(MonsterDropType::DROP_NASTY);
    }

    if (LoreTracker::get_instance().is_tracking(monster.get_r_idx())) {
        DeferredUpdateRequests::get_instance().set_flag(SubWindowRedrawingFlag::MONSTER_LORE);
    }
}
