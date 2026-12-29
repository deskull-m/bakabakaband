#include "inventory/corpse-rummage.h"
#include "autopick/autopick-destroyer.h"
#include "autopick/autopick-finder.h"
#include "autopick/autopick-util.h"
#include "core/asking-player.h"
#include "core/disturbance.h"
#include "dungeon/quest.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "inventory/inventory-slot-types.h"
#include "locale/language-switcher.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "market/loot-notoriety.h"
#include "monster-floor/monster-corpse-leaver.h"
#include "object-enchant/item-feeling.h"
#include "object/object-mark-types.h"
#include "perception/simple-perception.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/floor/monster-corpse.h"
#include "system/item-entity.h"
#include "system/item/identification-flags.h"
#include "util/candidate-selector.h"
#include "view/display-messages.h"
#include <fmt/format.h>
#include <string>
#include <vector>

namespace {

/*!
 * @brief 死体の中の有効なアイテムが入っているスロットを集める
 * @details 装備枠 (INVEN_MAIN_HAND 以降) も対象にする。生前に装備していた品を
 *          剥ぎ取る操作であるため、パックと装備の区別はしない。
 */
std::vector<int> collect_item_slots(const MonsterCorpse &corpse)
{
    std::vector<int> slots;
    for (auto slot = 0; slot < INVEN_TOTAL; slot++) {
        const auto &item_ptr = corpse.body.inventory[slot];
        if (item_ptr && item_ptr->is_valid()) {
            slots.push_back(slot);
        }
    }

    return slots;
}

/*!
 * @brief 足元の死体を伝える文を作る
 * @details 漁って取り出せる品の数を添える。1 つも無ければ「めぼしいもののない」と添える。
 *          数はスタック単位で数える (漁る一覧の行数と一致する)。
 */
std::string describe_corpse_on_floor(const MonsterCorpse &corpse)
{
    const auto loot_count = collect_item_slots(corpse).size();
    if (loot_count == 0) {
        return fmt::format(_("めぼしいもののない{}がある。", "You see {} with nothing worth taking."), corpse.describe());
    }

#ifdef JP
    return fmt::format("{}つの戦利品を持っている{}がある。", loot_count, corpse.describe());
#else
    return fmt::format("You see {} with {} piece{} of loot.", corpse.describe(), loot_count, (loot_count == 1) ? "" : "s");
#endif
}

/*!
 * @brief 死体の持ち物のうち、感触を得られる品 (装備品等) を重度の擬似鑑定で簡易鑑定済みにする (Issue #9594)
 * @details 死体を漁る手間を減らすため、一覧に {高級品} {特別製} {呪われている} 等の感触を出し、
 *          欲しい品だけを選んで取り出せるようにする。職業や運に依らず常に正しい感触を付ける。
 *          鑑定済み・簡易鑑定済みの品はそのまま。取り出した品は感触を保ったままパックへ入る。
 */
void sense_corpse_belongings(MonsterCorpse &corpse)
{
    for (auto slot = 0; slot < INVEN_TOTAL; slot++) {
        auto &item_ptr = corpse.body.inventory[slot];
        if (!item_ptr || !item_ptr->is_valid() || !item_ptr->can_be_sensed()) {
            continue;
        }

        if (item_ptr->is_known() || item_ptr->ident.has(IdentificationFlag::SENSE)) {
            continue;
        }

        item_ptr->sense(pseudo_value_check_heavy(item_ptr.get()));
    }
}

/*!
 * @brief 死体から金銭を 1 品取り出して所持金に加える
 * @details 床の金銭を拾う処理 (py_pickup_all_golds_on_floor()) と同じく、ザックには入れず所持金へ換算する。
 *          金銭は所有権を刻印しない (monster-drop-generator.cpp) ので、略奪品の記録は行わない。
 *          死体の上に乗るだけで必ず取るので、死体を漁った記録 (悪行) も残さない。
 */
void take_gold_from_corpse(CreatureEntity &creature, ItemEntity &held)
{
    const auto value = held.pval;
    const auto item_name = describe_flavor(creature, held, 0);
    creature.add_au(value);
    held.wipe();
    msg_print(_(" ${} の価値がある{}を見つけた。", "You have found {} gold pieces worth of {}."), value, item_name);
    sound(SoundKind::SELL);
    DeferredUpdateRequests::get_instance().request_gold_redrawing();
}

/*!
 * @brief 死体の持つ金銭を全て取り出して所持金に加える
 */
void take_all_golds_from_corpse(CreatureEntity &creature, MonsterCorpse &corpse)
{
    for (const auto slot : collect_item_slots(corpse)) {
        auto &held = *corpse.body.inventory[slot];
        if (held.bi_key.tval() != ItemKindType::GOLD) {
            continue;
        }

        disturb(creature, false, false);
        take_gold_from_corpse(creature, held);
    }
}

/*!
 * @brief 死体から 1 品を取り出してプレイヤーの所持品へ移す
 * @return 取り出せたらtrue
 * @details 金銭は死体の上に乗った時点で take_all_golds_from_corpse() が取り出しているので、ここには来ない。
 */
bool take_item_from_corpse(CreatureEntity &creature, MonsterCorpse &corpse, int slot_in_corpse)
{
    auto &held = *corpse.body.inventory[slot_in_corpse];
    const auto taken = held.clone();
    const auto item_name = describe_flavor(creature, taken, 0);
    if (!creature.can_store_item(taken)) {
        msg_print(_("ザックには{}を入れる隙間がない。", "You have no room for {}."), item_name);
        return false;
    }

    const auto slot = creature.store_item(taken);
    held.wipe();
    // 「死体」が二重に出るのを避けるため品名だけを述べる
    // (品そのものが「〜の死体」になりうる)
    msg_print(_("{}を取り出した。", "You take {}."), item_name);

    // 他者の正当な所有物を手に入れたことを記録し、社会的問題を発生させる。
    // 床を経由しなくなったぶん process_player_pickup_item() が通らないので、
    // ここで同じ記録を行う (market/loot-notoriety.h 参照)。
    record_looted_rightful_property(creature, taken, taken.number);
    record_rummaged_corpse_item(creature, taken.number);
    check_find_art_quest_completion(creature, creature.inventory[slot].get());
    return true;
}

/*!
 * @brief 死体そのものを持ち去る候補を表す番兵 (所持品のスロット番号と重ならない値)
 */
constexpr auto TAKE_WHOLE_CORPSE = -1;

/*!
 * @brief 死体そのもの (死体・骨のアイテム) を持ち去ってプレイヤーの所持品へ移す
 * @return 持ち去ったら true (死体はフロアから無くなる)
 * @details 持ち物が残っていれば周りへ散らばらせてから持ち去る (食べる・壊すと同じ扱い)。
 *          持ち去った死体アイテムは種族しか覚えないので、中身は死体と一緒に運べない。
 */
bool take_whole_corpse(CreatureEntity &creature, short corpse_idx)
{
    auto &corpse = creature.get_floor()->get_corpse(corpse_idx);
    const auto remains = corpse.make_remains_item();
    const auto item_name = describe_flavor(creature, remains, 0);
    if (!creature.can_store_item(remains)) {
        msg_print(_("ザックには{}を入れる隙間がない。", "You have no room for {}."), item_name);
        return false;
    }

    const auto has_belongings = corpse.has_belongings();
    (void)creature.store_item(remains);
    remove_corpse(creature, corpse_idx, true);
    msg_print(_("{}を持ち去った。", "You take {}."), item_name);
    if (has_belongings) {
        msg_print(_("持ち物が辺りに散らばった。", "Its belongings scatter around."));
    }
    return true;
}

/*!
 * @brief 1 つの死体を漁る (中身が尽きるか ESC まで繰り返す)
 * @details 中身の一覧の末尾に「死体そのものを持ち去る」を並べる。中身が尽きた後は
 *          持ち去るかどうかだけを尋ねる。
 */
void rummage_one_corpse(CreatureEntity &creature, short corpse_idx)
{
    auto &floor = *creature.get_floor();

    // 死者の持ち物を剥ぐ行為そのものを悪行として記録する (market/loot-notoriety.h の
    // 系統 5)。品を取り出せたかに依らず、死体を開けた時点で 1 回だけ記録する。
    record_rummaging_corpse(creature, floor.get_corpse(corpse_idx).body.get_r_idx());
    sense_corpse_belongings(floor.get_corpse(corpse_idx));

    while (true) {
        auto &corpse = floor.get_corpse(corpse_idx);
        auto slots = collect_item_slots(corpse);
        if (slots.empty()) {
            const auto prompt = fmt::format(_("{}には何も残っていない。{}そのものを持ち去りますか？", "There is nothing left in {}. Take {} itself? "),
                corpse.describe(), corpse.describe());
            if (input_check(prompt)) {
                (void)take_whole_corpse(creature, corpse_idx);
            }

            return;
        }

        slots.push_back(TAKE_WHOLE_CORPSE);
        const auto prompt = fmt::format(_("{}から何を取りますか？ ", "Take what from {}? "), corpse.describe());
        CandidateSelector selector(prompt);
        const auto it = selector.select(slots, [&creature, &corpse](int slot) {
            if (slot == TAKE_WHOLE_CORPSE) {
                return fmt::format(_("({}そのものを持ち去る)", "(take {} itself)"), corpse.describe());
            }

            return describe_flavor(creature, *corpse.body.inventory[slot], 0);
        });
        if (it == slots.end()) {
            return;
        }

        if (*it == TAKE_WHOLE_CORPSE) {
            if (take_whole_corpse(creature, corpse_idx)) {
                return;
            }

            continue;
        }

        if (!take_item_from_corpse(creature, corpse, *it)) {
            return;
        }
    }
}
}

/*!
 * @brief 足元に遺された死体を漁る
 * @param pickup 拾う操作なら true。false のときは死体があることだけを伝える
 * @return 死体を漁ったら true。呼出側はその手番では床のアイテムを拾わない
 *         (持ち去った死体から散らばった品を、同じ操作のまま拾ってしまわないため)
 * @details 床のアイテムを拾う処理 (carry()) から呼ばれる。死体が複数積まれて
 *          いる場合はまずどの死体を漁るかを選ぶ。
 */
bool rummage_corpses_here(CreatureEntity &creature, bool pickup)
{
    auto &floor = *creature.get_floor();
    const auto p_pos = creature.get_position();
    const auto corpse_indices = collect_corpses_at(floor, p_pos);
    if (corpse_indices.empty()) {
        return false;
    }

    // 暗闇や盲目で見えていなくても、足元の死体には触れて気付く
    for (const auto corpse_idx : corpse_indices) {
        floor.get_corpse(corpse_idx).found = true;
    }

    if (!pickup) {
        for (const auto corpse_idx : corpse_indices) {
            msg_print(describe_corpse_on_floor(floor.get_corpse(corpse_idx)));
        }

        return false;
    }

    disturb(creature, false, false);
    if (corpse_indices.size() == 1) {
        const auto corpse_idx = corpse_indices.front();
        const auto prompt = fmt::format(_("{}を漁りますか？", "Search {}? "), floor.get_corpse(corpse_idx).describe());
        if (!input_check(prompt)) {
            return false;
        }

        rummage_one_corpse(creature, corpse_idx);
        return true;
    }

    CandidateSelector selector(_("どの死体を漁りますか？ ", "Search which corpse? "));
    const auto it = selector.select(corpse_indices, [&floor](short corpse_idx) {
        return floor.get_corpse(corpse_idx).describe();
    });
    if (it == corpse_indices.end()) {
        return false;
    }

    rummage_one_corpse(creature, *it);
    return true;
}

/*!
 * @brief 自動破壊の対象になった死体の持ち物をその場で破壊する
 * @param creature 漁るクリーチャーへの参照
 * @param item 死体の持ち物への参照
 * @param autopick_idx 当てはまった自動拾いの規則の番号 (無ければ負)
 * @details 判定は床の品と同じ auto_destroy_item() で行う。床・ザックの品は印を付けて後で
 * まとめて壊す (autopick_delayed_alter()) が、そこは死体の中を見ないので、ここで壊す。
 */
static void destroy_corpse_item_by_autopick(CreatureEntity &creature, ItemEntity &item, int autopick_idx)
{
    auto_destroy_item(creature, &item, autopick_idx);
    if (item.marked.has_not(OmType::AUTODESTROY)) {
        return;
    }

    const auto item_name = describe_flavor(creature, item, 0);
    item.wipe();
    msg_print(_("{}を自動破壊します。", "Auto-destroying {}."), item_name);
}

/*!
 * @brief 足元に遺された死体の中身を自動拾いの設定に従って取り出す
 * @details 床のアイテムの自動拾い (autopick_pickup_items()) と同じく、移動のたびに carry() から呼ばれる。
 *          金銭は床の金銭と同じく、設定に依らず常に取り出して所持金に加える。
 *          それ以外は自動拾い (AUTOPICK) の対象になる品だけを確認なしで取り出す。確認付きの自動拾い
 *          (QUERY_AUTOPICK) は対象外で、死体を漁って扱う。
 *          自動拾いの規則で装備品の感触 ({高級品} 等) を見られるよう、照合の前に死体の持ち物を
 *          簡易鑑定する (死体を開けたときと同じ処理)。
 *          品を 1 つでも取り出した死体は、手で漁ったときと同じく漁った記録 (悪行) を残す。
 */
void autopick_rummage_corpses_here(CreatureEntity &creature)
{
    auto &floor = *creature.get_floor();
    for (const auto corpse_idx : collect_corpses_at(floor, creature.get_position())) {
        auto &corpse = floor.get_corpse(corpse_idx);
        take_all_golds_from_corpse(creature, corpse);
        sense_corpse_belongings(corpse);
        auto recorded = false;
        for (const auto slot : collect_item_slots(corpse)) {
            auto &item = *corpse.body.inventory[slot];
            const auto idx = find_autopick_list(creature, &item);
            if ((idx < 0) || autopick_list[idx].action.has_not(AutopickMethod::AUTOPICK)) {
                // 床の自動拾いと同じく、拾わない品は自動破壊の対象かを調べる
                if ((idx < 0) || autopick_list[idx].action.has_not(AutopickMethod::QUERY_AUTOPICK)) {
                    destroy_corpse_item_by_autopick(creature, item, idx);
                }

                continue;
            }

            // 床の自動拾いと同じく、規則の銘を刻んでから取り出す
            if (auto_inscribe_item(item, idx)) {
                DeferredUpdateRequests::get_instance().request_inscription_change_updates();
            }

            disturb(creature, false, false);

            // ザックに入らない品があっても、後の品は既存の束へまとめられることがあるので続ける
            if (!take_item_from_corpse(creature, corpse, slot)) {
                continue;
            }

            // 漁った記録は実際に品を取り出せたときだけ、死体ごとに 1 回残す
            if (!recorded) {
                record_rummaging_corpse(creature, corpse.body.get_r_idx());
                recorded = true;
            }
        }
    }
}
