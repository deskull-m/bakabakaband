/*!
 * @file activation-execution.cpp
 * @brief アイテムの発動実行定義
 */

#include "action/activation-execution.h"
#include "action/action-limited.h"
#include "artifact/random-art-effects.h"
#include "core/window-redrawer.h"
#include "effect/attribute-types.h"
#include "effect/spells-effect-util.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "floor/geometry.h"
#include "game-option/disturbance-options.h"
#include "game-option/input-options.h"
#include "inventory/inventory-object.h"
#include "inventory/inventory-slot-types.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "monster-floor/monster-generator.h"
#include "monster-floor/place-monster-types.h"
#include "monster/monster-info.h"
#include "monster/monster-util.h"
#include "object-activation/activation-switcher.h"
#include "object-activation/activation-util.h"
#include "object-enchant/activation-info-table.h"
#include "object-enchant/object-ego.h"
#include "object-use/magic-device-chance.h"
#include "object/object-info.h"
#include "player-base/player-class.h"
#include "player-base/player-dancer.h"
#include "player-status/player-energy.h"
#include "racial/racial-android.h"
#include "specific-object/monster-ball.h"
#include "spell-kind/spells-launcher.h"
#include "spell-kind/spells-sight.h"
#include "spell-kind/spells-teleport.h"
#include "spell-realm/spells-hex.h"
#include "spell-realm/spells-song.h"
#include "sv-definition/sv-bow-types.h"
#include "sv-definition/sv-junk-types.h"
#include "sv-definition/sv-lite-types.h"
#include "sv-definition/sv-protector-types.h"
#include "sv-definition/sv-ring-types.h"
#include "system/artifact-type-definition.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-key.h"
#include "system/baseitem/baseitem-list.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/item-entity.h"
#include "target/target-getter.h"
#include "term/screen-processor.h"
#include "view/display-messages.h"
#include "world/world.h"

static bool check_activation_success(ae_type *ae_ptr)
{
    if (ae_ptr->success) {
        return true;
    }

    if (flush_failure) {
        flush();
    }

    msg_print(_("うまく始動させることができなかった。", "You failed to activate it properly."));
    sound(SoundKind::FAIL);
    return false;
}

static bool check_activation_conditions(CreatureEntity &creature, ae_type *ae_ptr)
{
    if (!check_activation_success(ae_ptr)) {
        return false;
    }

    if (ae_ptr->item->timeout) {
        msg_print(_("それは微かに音を立て、輝き、消えた...", "It whines, glows and fades..."));
        return false;
    }

    if (ae_ptr->item->is_fuel() && (ae_ptr->item->fuel == 0)) {
        msg_print(_("燃料がない。", "It has no fuel."));
        PlayerEnergy(creature).reset_player_turn();
        return false;
    }

    return true;
}

/*!
 * @brief アイテムの発動効果を処理する。
 * @param creature プレイヤーへの参照ポインタ
 * @param item 対象アイテムへの参照
 * @return 発動の効果が現れたら true
 */
static bool activate_artifact(CreatureEntity &creature, std::shared_ptr<ItemEntity> &item)
{
    const auto it_activation = item->find_activation_info();
    if (it_activation == activation_info.end()) {
        msg_print("Activation information is not found.");
        return false;
    }

    const auto item_name = describe_flavor(creature, *item, OD_NAME_ONLY | OD_OMIT_PREFIX | OD_BASE_NAME);
    const auto &[has_activated, item_activated] = switch_activation(creature, *item, it_activation->index, item_name);
    if (!has_activated) {
        return false;
    }

    if (item_activated) {
        item = item_activated;
    }

    if (it_activation->constant) {
        item->timeout = static_cast<short>(*it_activation->constant);
        if (it_activation->dice > 0) {
            item->timeout += static_cast<short>(randint1(it_activation->dice));
        }

        return true;
    }

    switch (it_activation->index) {
    case RandomArtActType::BR_FIRE:
        item->timeout = item->bi_key == BaseitemKey(ItemKindType::RING, SV_RING_FLAMES) ? 200 : 250;
        return true;
    case RandomArtActType::BR_COLD:
        item->timeout = item->bi_key == BaseitemKey(ItemKindType::RING, SV_RING_ICE) ? 200 : 250;
        return true;
    case RandomArtActType::TERROR:
        item->timeout = 3 * (creature.get_level() + 10);
        return true;
    case RandomArtActType::MURAMASA:
        return true;
    default:
        msg_print("Special timeout is not implemented: {}.", enum2i(it_activation->index));
        return true;
    }
}

/*!
 * @brief 発動に成功した品が壊れるかを抽選し、壊れたら 1 個取り除く
 * @param creature クリーチャーへの参照
 * @param i_idx 発動した品の所持品ID
 * @param broken_rate 壊れる確率 [%]
 */
static void try_break_activated_item(CreatureEntity &creature, INVENTORY_IDX i_idx, int broken_rate)
{
    if (!evaluate_percent(broken_rate)) {
        return;
    }

    const auto item_name = describe_flavor(creature, *creature.inventory[i_idx], OD_OMIT_PREFIX | OD_NAME_ONLY);
    msg_print(_("{}は砕け散った！", "Your {} shatters!"), item_name);
    vary_item(creature, i_idx, -1);
    calc_android_exp(creature);
}

static bool activate_whistle(CreatureEntity &user, ae_type *ae_ptr)
{
    if (ae_ptr->item->bi_key.tval() != ItemKindType::WHISTLE) {
        return false;
    }

    if (music_singing_any(user)) {
        stop_singing(user);
    }

    if (SpellHex(user).is_spelling_any()) {
        (void)SpellHex(user).stop_all_spells();
    }

    const auto &floor = *user.get_floor();
    std::vector<short> pet_index;
    for (short pet_indice = floor.m_max - 1; pet_indice >= 1; pet_indice--) {
        const auto &monster = floor.get_monster(pet_indice);
        if (monster.is_pet() && (user.get_riding() != pet_indice)) {
            pet_index.push_back(pet_indice);
        }
    }

    std::stable_sort(pet_index.begin(), pet_index.end(), [&floor](auto x, auto y) { return floor.order_pet_whistle(x, y); });
    for (auto pet_indice : pet_index) {
        teleport_monster_to(user, pet_indice, user.y, user.x, 100, TELEPORT_PASSIVE);
    }

    ae_ptr->item->timeout = 100 + randint1(100);
    return true;
}

static bool scouter_probing(CreatureEntity &user, ae_type *ae_ptr)
{
    if (ae_ptr->item->bi_key.tval() != ItemKindType::HELM || ae_ptr->item->bi_key.sval() != SV_SCOUTER) {
        return false;
    }

    probing(user);
    return true;
}

static bool activate_firethrowing(CreatureEntity &creature, ae_type *ae_ptr)
{
    if (ae_ptr->item->bi_key.tval() != ItemKindType::BOW || ae_ptr->item->bi_key.sval() != SV_FLAMETHROWER) {
        return false;
    }

    const auto dir = get_aim_dir(creature);
    if (!dir) {
        return false;
    }

    msg_print(_("汚物は消毒だあ！", "The filth must be disinfected!"));
    fire_breath(creature, AttributeType::FIRE, dir, 20 + creature.get_level() * 5, 2);
    return true;
}

static bool activate_rosmarinus(CreatureEntity &creature, ae_type *ae_ptr)
{
    if (ae_ptr->item->bi_key.tval() != ItemKindType::BOW || ae_ptr->item->bi_key.sval() != SV_ROSMARINUS) {
        return false;
    }

    const auto dir = get_aim_dir(creature);
    if (!dir) {
        return false;
    }

    fire_breath(creature, AttributeType::MISSILE, dir, 20 + creature.get_level() * 5, 2);
    return true;
}

static bool activate_stungun(CreatureEntity &creature, ae_type *ae_ptr)
{
    if (ae_ptr->item->bi_key.tval() != ItemKindType::JUNK || ae_ptr->item->bi_key.sval() != SV_STUNGUN) {
        return false;
    }

    project_length = 1;
    const auto dir = get_aim_dir(creature);
    if (!dir) {
        return false;
    }

    msg_print(_("『バチィ』", "'bzzt'"));
    fire_ball(creature, AttributeType::STUNGUN, dir, creature.get_level(), 0);
    project_length = 0;
    return true;
}

static bool activate_raygun(CreatureEntity &creature, ae_type *ae_ptr)
{
    if (ae_ptr->item->bi_key.tval() != ItemKindType::BOW || ae_ptr->item->bi_key.sval() != SV_RAYGUN) {
        return false;
    }

    const auto dir = get_aim_dir(creature);
    if (!dir) {
        return false;
    }

    msg_print(_("『ビィーム！』", "'ZAP! ZAP!'"));
    fire_bolt(creature, AttributeType::MISSILE, dir, 10 + creature.get_level() * 2);
    return true;
}

/*!
 * @brief 装備を発動するコマンドのサブルーチン
 * @param creature クリーチャーへの参照
 * @param i_idx 発動するオブジェクトの所持品ID
 */
void exe_activate(CreatureEntity &creature, INVENTORY_IDX i_idx)
{
    bool activated = false;
    if (i_idx <= INVEN_PACK && BaseitemList::get_instance().get_baseitem(creature.inventory[i_idx]->bi_id).flags.has_not(TR_INVEN_ACTIVATE)) {
        msg_print(_("このアイテムは装備しないと始動できない。", "That object must be activated by equipment."));
        return;
    }

    ae_type ae(creature, i_idx);
    auto *ae_ptr = &ae;

    if (ae_ptr->item->ego_idx == EgoType::SHATTERED || ae_ptr->item->ego_idx == EgoType::BLASTED) {
        msg_print(_("このアイテムはもう壊れていて始動できない。", "That broken object can't be activated."));
        return;
    }

    PlayerEnergy(creature).set_player_turn_energy(100);
    ae_ptr->decide_activation_level();
    if (cmd_limit_time_walk(creature)) {
        PlayerDancer(creature).reset_beat();
        return;
    }

    ae_ptr->success = try_zap_rod_or_activate(creature, ae_ptr->lev);
    // 燃料が無いときなど、手番を使わずに抜けたときは拍を失わない
    if (creature.get_energy_use() > 0) {
        PlayerDancer(creature).reset_beat();
    }

    if (!check_activation_conditions(creature, ae_ptr)) {
        return;
    }

    const auto broken_rate = ae_ptr->item->get_activation_broken_rate();
    msg_print(_("始動させた...", "You activate it..."));
    sound(SoundKind::ZAP);
    if (ae.item->has_activation()) {
        if (activate_artifact(creature, ae.item)) {
            try_break_activated_item(creature, i_idx, broken_rate);
        }

        DeferredUpdateRequests::get_instance().request_carried_item_lists_redrawing();
        return;
    }

    if (activate_whistle(creature, ae_ptr)) {
        activated = true;
    } else if (scouter_probing(creature, ae_ptr)) {
        activated = true;
    } else if (exe_monster_capture(creature, *ae_ptr->item)) {
        activated = true;
    } else if (activate_firethrowing(creature, ae_ptr)) {
        activated = true;
    } else if (activate_rosmarinus(creature, ae_ptr)) {
        activated = true;
    } else if (activate_stungun(creature, ae_ptr)) {
        activated = true;
    } else if (activate_raygun(creature, ae_ptr)) {
        activated = true;
    }

    if (!activated) {
        msg_print(_("おっと、このアイテムは始動できない。", "Oops.  That object cannot be activated."));
        return;
    }

    try_break_activated_item(creature, i_idx, broken_rate);
}
