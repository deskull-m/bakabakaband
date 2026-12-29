/*!
 * @brief モンスターが移動した結果、床のアイテムに重なった時の処理と、モンスターがアイテムを落とす処理
 */

#include "monster-floor/monster-object.h"
#include "core/window-redrawer.h"
#include "flavor/flavor-describer.h"
#include "floor/floor-object.h"
#include "floor/geometry.h"
#include "inventory/inventory-object.h"
#include "inventory/inventory-slot-types.h"
#include "monster-race/race-flags-resistance.h"
#include "monster-race/race-resistance-mask.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "monster/monster-info.h"
#include "monster/monster-processor-util.h"
#include "monster/smart-learn-types.h"
#include "object-enchant/tr-types.h"
#include "object/object-info.h"
#include "object/object-mark-types.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/extended-slot.h"
#include "system/monrace/monrace-definition.h"
#include "util/bit-flags-calculator.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include <string_view>

/*!
 * @brief オブジェクトのフラグを更新する
 */
static void update_object_flags(const TrFlags &flags, EnumClassFlagGroup<MonsterKindType> &flg_monster_kind, EnumClassFlagGroup<MonsterResistanceType> &flgr)
{
    if (flags.has(TR_SLAY_DRAGON)) {
        flg_monster_kind.set(MonsterKindType::DRAGON);
    }
    if (flags.has(TR_KILL_DRAGON)) {
        flg_monster_kind.set(MonsterKindType::DRAGON);
    }
    if (flags.has(TR_SLAY_TROLL)) {
        flg_monster_kind.set(MonsterKindType::TROLL);
    }
    if (flags.has(TR_KILL_TROLL)) {
        flg_monster_kind.set(MonsterKindType::TROLL);
    }
    if (flags.has(TR_SLAY_GIANT)) {
        flg_monster_kind.set(MonsterKindType::GIANT);
    }
    if (flags.has(TR_KILL_GIANT)) {
        flg_monster_kind.set(MonsterKindType::GIANT);
    }
    if (flags.has(TR_SLAY_ORC)) {
        flg_monster_kind.set(MonsterKindType::ORC);
    }
    if (flags.has(TR_KILL_ORC)) {
        flg_monster_kind.set(MonsterKindType::ORC);
    }
    if (flags.has(TR_SLAY_DEMON)) {
        flg_monster_kind.set(MonsterKindType::DEMON);
    }
    if (flags.has(TR_KILL_DEMON)) {
        flg_monster_kind.set(MonsterKindType::DEMON);
    }
    if (flags.has(TR_SLAY_UNDEAD)) {
        flg_monster_kind.set(MonsterKindType::UNDEAD);
    }
    if (flags.has(TR_KILL_UNDEAD)) {
        flg_monster_kind.set(MonsterKindType::UNDEAD);
    }
    if (flags.has(TR_SLAY_ANIMAL)) {
        flg_monster_kind.set(MonsterKindType::ANIMAL);
        flg_monster_kind.set(MonsterKindType::WEREWOLF);
    }
    if (flags.has(TR_KILL_ANIMAL)) {
        flg_monster_kind.set(MonsterKindType::ANIMAL);
        flg_monster_kind.set(MonsterKindType::WEREWOLF);
    }
    if (flags.has(TR_SLAY_EVIL)) {
        flg_monster_kind.set(MonsterKindType::EVIL);
    }
    if (flags.has(TR_KILL_EVIL)) {
        flg_monster_kind.set(MonsterKindType::EVIL);
    }
    if (flags.has(TR_SLAY_GOOD)) {
        flg_monster_kind.set(MonsterKindType::GOOD);
    }
    if (flags.has(TR_KILL_GOOD)) {
        flg_monster_kind.set(MonsterKindType::GOOD);
    }
    if (flags.has(TR_SLAY_HUMAN)) {
        flg_monster_kind.set(MonsterKindType::HUMAN);
    }
    if (flags.has(TR_KILL_HUMAN)) {
        flg_monster_kind.set(MonsterKindType::HUMAN);
    }
    if (flags.has(TR_BRAND_ACID)) {
        flgr.set(MonsterResistanceType::IMMUNE_ACID);
    }
    if (flags.has(TR_BRAND_ELEC)) {
        flgr.set(MonsterResistanceType::IMMUNE_ELEC);
    }
    if (flags.has(TR_BRAND_FIRE)) {
        flgr.set(MonsterResistanceType::IMMUNE_FIRE);
    }
    if (flags.has(TR_BRAND_COLD)) {
        flgr.set(MonsterResistanceType::IMMUNE_COLD);
    }
    if (flags.has(TR_BRAND_POIS)) {
        flgr.set(MonsterResistanceType::IMMUNE_POISON);
    }
}

/*!
 * @brief モンスターがアイテムを拾うか壊す処理
 * @param creature クリーチャーへの参照
 * @param turn_flags_ptr ターン経過処理フラグへの参照ポインタ
 * @param m_idx モンスターID
 * @param o_ptr オブジェクトへの参照ポインタ
 * @param is_unpickable_object モンスターが拾えないアイテム (アーティファクト等)であればTRUE
 * @param ny 移動後の、モンスターのY座標
 * @param nx 移動後の、モンスターのX座標
 * @param m_name モンスター名
 * @param o_name アイテム名
 * @param this_o_idx モンスターが乗ったオブジェクトID
 */
static void monster_pickup_object(CreatureEntity &creature, turn_flags *turn_flags_ptr, const MONSTER_IDX m_idx, ItemEntity *o_ptr, const bool is_unpickable_object,
    const POSITION ny, const POSITION nx, std::string_view m_name, std::string_view o_name, const OBJECT_IDX this_o_idx)
{
    auto &floor = *creature.get_floor();
    auto &monster = floor.get_monster(m_idx);
    const auto &monrace = monster.get_monrace();
    if (is_unpickable_object) {
        if (turn_flags_ptr->do_take && monrace.behavior_flags.has(MonsterBehaviorType::STUPID)) {
            turn_flags_ptr->did_take_item = true;
            if (monster.is_visible_on_map() && player_can_see_bold(creature, ny, nx)) {
                msg_print(_("{}は{}を拾おうとしたが、だめだった。", "{} tries to pick up {}, but fails."), str_upcase_first(m_name), o_name);
            }
        }

        return;
    }

    if (turn_flags_ptr->do_take) {
        turn_flags_ptr->did_take_item = true;
        if (player_can_see_bold(creature, ny, nx)) {
            msg_print(_("{}が{}を拾った。", "{} picks up {}."), str_upcase_first(m_name), o_name);
        }

        // [フェーズ A-5] inventory[] に格納し、floor.o_list 側のエントリは
        // delete_object_idx で破棄する (旧 hold_o_idx_list / held_m_idx 経路は廃止)
        auto picked = o_ptr->clone();
        picked.marked.clear().set(OmType::TOUCHED);
        picked.iy = picked.ix = 0;
        picked.held_m_idx = 0;
        delete_object_idx(creature, this_o_idx);

        // [フェーズ B-1 / C-2] 装備可能なら自動装備、不可ならパック
        // 固定装備だけを装備する種族は、拾った品を装備しない
        const auto acquired_slot = monster.get_monrace().equips_only_fixed_items ? monster.store_item(picked) : monster.acquire_item(picked);
        if ((acquired_slot >= INVEN_MAIN_HAND) && (acquired_slot < INVEN_TOTAL) && player_can_see_bold(creature, ny, nx)) {
            const auto eq_name = describe_flavor(creature, *monster.inventory[acquired_slot], 0);
            msg_print(_("{}は{}を装備した。", "{} wields {}."), str_upcase_first(m_name), eq_name);
        }
        // [Phase 2.5] 拡張装備スロットへの装備メッセージ
        if (acquired_slot >= INVEN_EXTENDED_BASE && player_can_see_bold(creature, ny, nx)) {
            const auto ext_idx = static_cast<size_t>(acquired_slot - INVEN_EXTENDED_BASE);
            if (ext_idx < monster.get_extended_inventory_size() && monster.get_extended_item(ext_idx)) {
                const auto eq_name = describe_flavor(creature, *monster.get_extended_item(ext_idx), 0);
                const auto slot_name = get_extended_slot_name(monster.get_extended_slot_type(ext_idx));
                msg_print(_("{}は{}に{}を装着した。", "{} attaches {} to its {}."),
                    str_upcase_first(m_name),
#ifdef JP
                    slot_name.empty() ? "拡張部位" : std::string(slot_name).c_str(),
                    eq_name.data()
#else
                    eq_name.data(),
                    slot_name.empty() ? "extended slot" : std::string(slot_name).c_str()
#endif
                );
            }
        }

        DeferredUpdateRequests::get_instance().set_flag(SubWindowRedrawingFlag::FOUND_ITEMS);
        return;
    }

    if (monster.is_pet()) {
        return;
    }

    turn_flags_ptr->did_kill_item = true;
    if (floor.has_los_at({ ny, nx })) {
        msg_print(_("{}が{}を破壊した。", "{} destroys {}."), str_upcase_first(m_name), o_name);
    }

    delete_object_idx(creature, this_o_idx);
}

/*!
 * @brief モンスターの移動に伴うオブジェクト処理 (アイテム破壊等)
 * @param creature クリーチャーへの参照
 * @param turn_flags_ptr ターン経過処理フラグへの参照ポインタ
 * @param m_idx モンスターID
 * @param ny 移動後の、モンスターのY座標
 * @param nx 移動後の、モンスターのX座標
 */
void update_object_by_monster_movement(CreatureEntity &creature, turn_flags *turn_flags_ptr, MONSTER_IDX m_idx, POSITION ny, POSITION nx)
{
    const auto &monster = creature.get_floor()->get_monster(m_idx);
    const auto &monrace = monster.get_monrace();
    const auto &grid = creature.get_floor()->grid_array[ny][nx];
    turn_flags_ptr->do_take = monrace.behavior_flags.has(MonsterBehaviorType::TAKE_ITEM);
    for (auto it = grid.o_idx_list.begin(); it != grid.o_idx_list.end();) {
        EnumClassFlagGroup<MonsterKindType> flg_monster_kind;
        EnumClassFlagGroup<MonsterResistanceType> flgr;
        OBJECT_IDX this_o_idx = *it++;
        auto &item = *creature.get_floor()->o_list[this_o_idx];
        if (turn_flags_ptr->do_take) {
            const auto tval = item.bi_key.tval();
            if (tval == ItemKindType::GOLD || (tval == ItemKindType::MONSTER_REMAINS) || (tval == ItemKindType::STATUE)) {
                continue;
            }
        }

        const auto flags = item.get_flags();
        const auto item_name = describe_flavor(creature, item, 0);
        const auto m_name = monster_desc(creature, monster, MD_INDEF_HIDDEN);
        update_object_flags(flags, flg_monster_kind, flgr);

        auto is_unpickable_object = item.is_fixed_or_random_artifact();
        is_unpickable_object |= monrace.kind_flags.has_any_of(flg_monster_kind);
        is_unpickable_object |= !monrace.resistance_flags.has_all_of(flgr) && monrace.resistance_flags.has_not(MonsterResistanceType::RESIST_ALL);
        monster_pickup_object(creature, turn_flags_ptr, m_idx, &item, is_unpickable_object, ny, nx, m_name, item_name, this_o_idx);
    }
}
