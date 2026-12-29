#include "inventory/player-inventory.h"
#include "autopick/autopick.h"
#include "core/asking-player.h"
#include "core/disturbance.h"
#include "core/stuff-handler.h"
#include "core/window-redrawer.h"
#include "dungeon/quest.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "floor/floor-object.h"
#include "floor/object-scanner.h"
#include "game-option/auto-destruction-options.h"
#include "game-option/birth-options.h"
#include "game-option/input-options.h"
#include "game-option/play-record-options.h"
#include "game-option/text-display-options.h"
#include "inventory/corpse-rummage.h"
#include "inventory/inventory-object.h"
#include "inventory/inventory-slot-types.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "market/loot-notoriety.h"
#include "object/item-tester-hooker.h"
#include "object/item-use-flags.h"
#include "object/object-info.h"
#include "object/object-mark-types.h"
#include "player/player-move.h"
#include "player/player-status.h"
#include "spell-kind/spells-perception.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "target/target-checker.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "world/world.h"
#ifdef JP
#include "artifact/fixed-art-types.h"
#include "flavor/flavor-util.h"
#endif
#include <algorithm>
#include <fmt/format.h>
#include <ranges>

/*!
 * @brief 規定の処理にできるアイテムがプレイヤーの利用可能範囲内にあるかどうかを返す /
 * Determine whether get_item() can get some item or not
 * @return アイテムを拾えるならばTRUEを返す。
 * @details assuming mode = (USE_EQUIP | USE_INVEN | USE_FLOOR).
 */
bool can_get_item(CreatureEntity &creature, const ItemTester &item_tester)
{
    for (const auto i_idx : INVEN_ALL_SLOTS) {
        if (item_tester.okay(creature.inventory[i_idx].get())) {
            return true;
        }
    }

    const auto &floor = *creature.get_floor();
    const auto floor_item_index = scan_floor_items(floor, creature.get_position(), { ScanFloorMode::ITEM_TESTER, ScanFloorMode::ONLY_MARKED }, item_tester);
    return !floor_item_index.empty();
}

/*!
 * @brief アイテムを拾うかどうかをプレイヤーに尋ねる
 *
 * @param item_name アイテム名
 * @return プレイヤーの応答が「拾う」ならtrue、「拾わない」ならfalseを返す
 * ただし、オプション設定のcarry_query_flagが「いいえ」の場合は問い合わせをせず拾うので、常にtrueを返す
 */
static bool query_pickup(std::string_view item_name)
{
    if (!carry_query_flag) {
        return true;
    }

    const auto prompt = fmt::format(_("{}を拾いますか? ", "Pick up {}? "), item_name);
    return input_check(prompt);
}

static void py_pickup_all_golds_on_floor(CreatureEntity &creature, const Grid &grid)
{
    for (auto it = grid.o_idx_list.begin(); it != grid.o_idx_list.end();) {
        const auto i_idx = *it++;
        auto &item = *creature.get_floor()->o_list[i_idx];
        if (item.bi_key.tval() != ItemKindType::GOLD) {
            continue;
        }

        const auto value = item.pval;
        const auto item_name = describe_flavor(creature, item, 0);
        creature.add_au(value);

        msg_print(_(" ${} の価値がある{}を見つけた。", "You have found {} gold pieces worth of {}."), value, item_name);
        sound(SoundKind::SELL);

        delete_object_idx(creature, i_idx);

        DeferredUpdateRequests::get_instance().request_gold_redrawing();
    }
}

static void py_pickup_single_item(CreatureEntity &creature, short i_idx, bool pickup)
{
    auto &item = *creature.get_floor()->o_list[i_idx];
    const auto item_name = describe_flavor(creature, item, 0);

    if (!pickup) {
        msg_print(_("{}がある。", "You see {}."), item_name);
        return;
    }

    if (!check_get_item(&item)) {
        msg_print(_("{}を持ち運ぶことはできない。", "You can't carry {}."), item_name);
        return;
    }

    if (!creature.can_store_item(item)) {
        msg_print(_("ザックには{}を入れる隙間がない。", "You have no room for {}."), item_name);
        return;
    }

    if (query_pickup(item_name)) {
        process_player_pickup_item(creature, i_idx);
    }
}

static void py_pickup_multiple_items(CreatureEntity &creature, bool pickup)
{
    const auto &floor = *creature.get_floor();
    const auto &grid = floor.get_grid(creature.get_position());

    if (!pickup) {
        const auto count_of_items = grid.o_idx_list.size();
        msg_print(_("{} 個のアイテムの山がある。", "You see a pile of {} items."), count_of_items);
        return;
    }

    const auto tester = FuncItemTester([&creature](const ItemEntity *o) { return creature.can_store_item(*o); });
    const auto can_pickup = [&](auto i_idx) { return tester.okay(floor.o_list.at(i_idx).get()); };
    const auto count_of_pickable_items = std::ranges::count_if(grid.o_idx_list, can_pickup);
    if (count_of_pickable_items == 0) {
        msg_print(_("ザックには床にあるどのアイテムも入らない。", "You have no room for any of the objects on the floor."));
        return;
    }

    for (auto pick_count = 0; pick_count < count_of_pickable_items; ++pick_count) {
        constexpr auto q = _("どれを拾いますか？", "Get which item? ");
        constexpr auto s = _("もうザックには床にあるどのアイテムも入らない。", "You no longer have any room for the objects on the floor.");
        const auto &[item, i_idx] = choose_item(creature, q, s, USE_FLOOR, tester);
        if (!item) {
            break;
        }
        process_player_pickup_item(creature, -i_idx);

        // 拾ったときの鑑定で自動破壊の印が付いたアイテムを、次を選ぶ前に壊してザックの空きを作る。
        update_inventory_arrangement(creature);
    }
}

/*!
 * @brief 床上のアイテムを拾うメイン処理
 * @param pickup FALSEなら金銭の自動拾いのみを行う/ FALSE then only gold will be picked up
 * @details
 * This is called by py_pickup() when easy_floor is TRUE.
 */
static void py_pickup_floor(CreatureEntity &creature, bool pickup)
{
    const auto &o_list = creature.get_floor()->o_list;
    const auto exclude_marked_as_skip = std::ranges::views::filter([&](auto i_idx) { return o_list.at(i_idx)->marked.has_not(OmType::SUPRESS_MESSAGE); });
    const auto &grid = creature.get_floor()->get_grid(creature.get_position());

    const auto i_idx_list = grid.o_idx_list | exclude_marked_as_skip | std::ranges::to<std::vector>();
    const auto count_of_items = i_idx_list.size();

    for (const auto i_idx : grid.o_idx_list) {
        o_list.at(i_idx)->marked.reset(OmType::SUPRESS_MESSAGE);
    }

    switch (count_of_items) {
    case 0:
        return;
    case 1:
        py_pickup_single_item(creature, i_idx_list.front(), pickup);
        return;
    default:
        py_pickup_multiple_items(creature, pickup);
        return;
    }
}

/*!
 * @brief プレイヤーがアイテムを拾った際のメッセージを表示する
 *
 * アイテムを拾った際に「２つのケーキを持っている」(英語版では "You have two cakes.") と
 * アイテムを拾った後の合計のみの表示がオリジナルだが、違和感があるという指摘をうけたので、
 * 日本語版ではゲームオプションの plain_pickup が「いいえ」の場合、「2つのケーキを拾った」もしくは
 * 「2つ拾って、3つのケーキを持っている」(もともと同じアイテムを持っていてスタックした場合)
 * というふうに表示する。
 *
 * @param creature クリーチャーへの参照
 * @param picked_item 拾ったアイテムの参照
 * @param picked_slot_item 拾ったアイテムを格納したスロットの参照
 * @param slot 拾ったアイテムを格納したスロットのID
 */
static void print_pickup_message(CreatureEntity &creature, [[maybe_unused]] const ItemEntity &picked_item, const ItemEntity &picked_slot_item, short slot)
{
    const auto item_name = describe_flavor(creature, picked_slot_item, 0);
    const auto item_name_with_label = fmt::format(_("{}({})", "{} ({})"), item_name, index_to_label(slot));

#ifdef JP
    if (picked_slot_item.is_specific_artifact(FixedArtifactId::CRIMSON) && (creature.ppersonality == PERSONALITY_COMBAT)) {
        msg_print("こうして、{}は『クリムゾン』を手に入れた。", creature.name.data());
        msg_print("しかし今、『混沌のサーペント』の放ったモンスターが、");
        msg_print("{}に襲いかかる．．．", creature.name.data());
        return;
    }

    if (plain_pickup) {
        msg_print("{}を持っている。", item_name_with_label);
        return;
    }

    if (picked_slot_item.number > picked_item.number) {
        const auto picked_count_str = describe_count_with_counter_suffix(picked_item);
        msg_print("{}拾って、{}を持っている。", picked_count_str, item_name_with_label);
        return;
    }

    msg_print("{}を拾った。", item_name_with_label);
#else
    msg_print("You have {}.", item_name_with_label);
#endif
}

/*!
 * @brief プレイヤーがアイテムを拾う処理
 * @param creature クリーチャーへの参照
 * @param o_idx 取得したオブジェクトの参照ID
 */
void process_player_pickup_item(CreatureEntity &creature, OBJECT_IDX o_idx)
{
    // delete_object_idx()で配列から削除した後にも使用するためshared_ptrをコピーする
    const std::shared_ptr<ItemEntity> picked_item_ptr = creature.get_floor()->o_list[o_idx];

    const auto slot = creature.store_item(*picked_item_ptr);
    delete_object_idx(creature, o_idx);

    auto &picked_slot_item = *creature.inventory[slot];
    if (creature.ppersonality == PERSONALITY_MUNCHKIN) {
        const auto old_known = identify_item(creature, &picked_slot_item);
        autopick_alter_item(creature, slot, destroy_identify && !old_known);
        if (picked_slot_item.marked.has(OmType::AUTODESTROY)) {
            return;
        }
    }

    print_pickup_message(creature, *picked_item_ptr, picked_slot_item, slot);

    // 他者の正当な所有物を手に入れたことを記録し、社会的問題を発生させる。
    // 撃破して略奪した品はこの刻印が付いたまま床へ落ちるため、拾った時点が
    // 「略奪の成立」になる。効果の内訳は market/loot-notoriety.h を参照。
    record_looted_rightful_property(creature, *picked_item_ptr, picked_item_ptr->number);

    record_item_name = describe_flavor(creature, *picked_item_ptr, OD_NAME_ONLY);
    record_turn = AngbandWorld::get_instance().game_turn;
    check_find_art_quest_completion(creature, &picked_slot_item);
}

/*!
 * @brief プレイヤーがオブジェクト上に乗った際の表示処理 / Player "wants" to pick up an object or gold.
 * @param creature クリーチャーへの参照
 * @param pickup 自動拾い処理を行うならばTRUEとする
 */
void carry(CreatureEntity &creature, bool pickup)
{
    verify_panel(creature);
    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(StatusRecalculatingFlag::MONSTER_STATUSES);
    dur.set_flag(SubWindowRedrawingFlag::OVERHEAD);
    handle_stuff(creature);
    const auto &grid = creature.get_floor()->grid_array[creature.y][creature.x];
    autopick_pickup_items(creature, grid);

    // 足元の死体の中身も自動拾いの設定に従って取り出す (自動で略奪する)
    autopick_rummage_corpses_here(creature);

    // 自動拾いや拾ったときの鑑定で自動破壊の印が付いたアイテムを、拾う候補を数える前に壊す。
    // carry() は移動のコマンドからだけ呼ばれ、所持品の番号を持たない。
    update_inventory_arrangement(creature);

    if (!grid.o_idx_list.empty()) {
        disturb(creature, false, false);
    }

    py_pickup_all_golds_on_floor(creature, grid);

    // 足元に遺された死体を漁る。床のアイテムとは別経路なので easy_floor の
    // 分岐より前に置き、どちらの設定でも同じ操作で漁れるようにする。
    // 漁った手番では床のアイテムを拾わない (持ち去った死体から足元へ散らばった品を
    // そのまま拾ってしまわないため)。漁るのを断った場合は従来どおり拾う。
    if (rummage_corpses_here(creature, pickup)) {
        return;
    }

    if (easy_floor) {
        py_pickup_floor(creature, pickup);
        return;
    }

    for (auto it = grid.o_idx_list.begin(); it != grid.o_idx_list.end();) {
        const auto this_o_idx = *it++;
        auto &item = *creature.get_floor()->o_list[this_o_idx];
        const auto item_name = describe_flavor(creature, item, 0);

        if (item.marked.has(OmType::SUPRESS_MESSAGE)) {
            item.marked.reset(OmType::SUPRESS_MESSAGE);
            continue;
        }

        if (!pickup) {
            msg_print(_("{}がある。", "You see {}."), item_name);
            continue;
        }

        if (!check_get_item(&item)) {
            msg_print(_("{}を持ち運ぶことはできない。", "You can't carry {}."), item_name);
            continue;
        }

        if (!creature.can_store_item(item)) {
            msg_print(_("ザックには{}を入れる隙間がない。", "You have no room for {}."), item_name);
            continue;
        }

        py_pickup_single_item(creature, this_o_idx, pickup);

        // 拾ったときの鑑定で自動破壊の印が付いたアイテムを、次を調べる前に壊してザックの空きを作る。
        // 床のアイテムの印はループの前に処理済みなので、ここで床の一覧の要素が消えることはない。
        update_inventory_arrangement(creature);
    }
}
