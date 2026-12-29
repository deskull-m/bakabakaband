/*!
 * @brief スピード等のステータスに影響のある魔法の処理
 */

#include "spell/spells-status.h"
#include "avatar/avatar.h"
#include "cmd-action/cmd-spell.h"
#include "cmd-item/cmd-magiceat.h"
#include "core/stuff-handler.h"
#include "core/window-redrawer.h"
#include "effect/attribute-types.h"
#include "effect/effect-characteristics.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "floor/floor-object.h"
#include "floor/geometry.h"
#include "hpmp/hp-mp-processor.h"
#include "inventory/inventory-object.h"
#include "inventory/inventory-slot-types.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "mind/mind-force-trainer.h"
#include "monster/monster-describer.h"
#include "monster/monster-status.h"
#include "player-base/player-class.h"
#include "player-info/class-info.h"
#include "player-info/magic-eater-data-type.h"
#include "player-status/player-energy.h"
#include "player/attack-defense-types.h"
#include "spell-kind/spells-launcher.h"
#include "spell-kind/spells-teleport.h"
#include "spell-kind/spells-world.h"
#include "status/action-setter.h"
#include "status/bad-status-setter.h"
#include "status/base-status.h"
#include "status/body-improvement.h"
#include "status/buff-setter.h"
#include "status/experience.h"
#include "status/shape-changer.h"
#include "status/sight-setter.h"
#include "system/baseitem/baseitem-definition.h"
#include "system/baseitem/baseitem-list.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/player-type-definition.h"
#include "target/projection-path-calculator.h"
#include "target/target-getter.h"
#include "target/target-setter.h"
#include "target/target-types.h"
#include "util/bit-flags-calculator.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include <fmt/format.h>

/*!
 * @brief モンスター回復処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @param dam 威力
 * @return 作用が実際にあった場合TRUEを返す
 */
bool heal_monster(CreatureEntity &creature, const Direction &dir, int dam)
{
    BIT_FLAGS flg = PROJECT_STOP | PROJECT_KILL | PROJECT_REFLECTABLE;
    return project_hook(creature, AttributeType::OLD_HEAL, dir, dam, flg);
}

/*!
 * @brief 対象を 1 体選び、モンスターの魔力を消去する
 * @param creature クリーチャーへの参照
 * @return 対象の選択を取り消したらfalse、それ以外はtrue
 * @details 選んだマスにモンスターがいないとき、視線か射線が通らないときは、何も起こらずtrueを返す
 */
bool dispel_target_monster(CreatureEntity &creature)
{
    const auto pos = target_set(creature, TARGET_KILL).get_position();
    if (!pos) {
        return false;
    }

    const auto &floor = *creature.get_floor();
    const auto &grid = floor.get_grid(*pos);
    const auto p_pos = creature.get_position();
    if (!grid.has_monster() || !grid.has_los() || !projectable(floor, p_pos, *pos)) {
        return true;
    }

    dispel_monster_status(creature, grid.m_idx);
    return true;
}

/*!
 * @brief モンスター加速処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @param power 効力
 * @return 作用が実際にあった場合TRUEを返す
 */
bool speed_monster(CreatureEntity &creature, const Direction &dir, int power)
{
    BIT_FLAGS flg = PROJECT_STOP | PROJECT_KILL | PROJECT_REFLECTABLE;
    return project_hook(creature, AttributeType::OLD_SPEED, dir, power, flg);
}

/*!
 * @brief モンスター減速処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @param power 効力
 * @return 作用が実際にあった場合TRUEを返す
 */
bool slow_monster(CreatureEntity &creature, const Direction &dir, int power)
{
    BIT_FLAGS flg = PROJECT_STOP | PROJECT_KILL | PROJECT_REFLECTABLE;
    return project_hook(creature, AttributeType::OLD_SLOW, dir, power, flg);
}

/*!
 * @brief モンスター催眠処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @param power 効力
 * @return 作用が実際にあった場合TRUEを返す
 */
bool sleep_monster(CreatureEntity &creature, const Direction &dir, int power)
{
    BIT_FLAGS flg = PROJECT_STOP | PROJECT_KILL | PROJECT_REFLECTABLE;
    return project_hook(creature, AttributeType::OLD_SLEEP, dir, power, flg);
}

/*!
 * @brief モンスター拘束(STASIS)処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @return 作用が実際にあった場合TRUEを返す
 * @details 威力はプレイヤーレベル*2に固定
 */
bool stasis_monster(CreatureEntity &creature, const Direction &dir)
{
    return fire_ball_hide(creature, AttributeType::STASIS, dir, creature.get_level() * 2, 0);
}

/*!
 * @brief 邪悪なモンスター拘束(STASIS)処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @return 作用が実際にあった場合TRUEを返す
 * @details 威力はプレイヤーレベル*2に固定
 */
bool stasis_evil(CreatureEntity &creature, const Direction &dir)
{
    return fire_ball_hide(creature, AttributeType::STASIS_EVIL, dir, creature.get_level() * 2, 0);
}

/*!
 * @brief モンスター混乱処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @param plev プレイヤーレベル(=効力)
 * @return 作用が実際にあった場合TRUEを返す
 */
bool confuse_monster(CreatureEntity &creature, const Direction &dir, PLAYER_LEVEL plev)
{
    BIT_FLAGS flg = PROJECT_STOP | PROJECT_KILL | PROJECT_REFLECTABLE;
    return project_hook(creature, AttributeType::OLD_CONF, dir, plev, flg);
}

/*!
 * @brief モンスター朦朧処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @param plev プレイヤーレベル(=効力)
 * @return 作用が実際にあった場合TRUEを返す
 */
bool stun_monster(CreatureEntity &creature, const Direction &dir, PLAYER_LEVEL plev)
{
    BIT_FLAGS flg = PROJECT_STOP | PROJECT_KILL | PROJECT_REFLECTABLE;
    return project_hook(creature, AttributeType::STUN, dir, plev, flg);
}

/*!
 * @brief チェンジモンスター処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @param power 効力
 * @return 作用が実際にあった場合TRUEを返す
 */
bool poly_monster(CreatureEntity &creature, const Direction &dir, int power)
{
    BIT_FLAGS flg = PROJECT_STOP | PROJECT_KILL | PROJECT_REFLECTABLE;
    bool tester = (project_hook(creature, AttributeType::OLD_POLY, dir, power, flg));
    if (tester) {
        chg_virtue(creature, Virtue::CHANCE, 1);
    }
    return tester;
}

/*!
 * @brief クローンモンスター処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @return 作用が実際にあった場合TRUEを返す
 */
bool clone_monster(CreatureEntity &creature, const Direction &dir)
{
    BIT_FLAGS flg = PROJECT_STOP | PROJECT_KILL | PROJECT_REFLECTABLE;
    return project_hook(creature, AttributeType::OLD_CLONE, dir, 0, flg);
}

/*!
 * @brief モンスター恐慌処理
 * @param creature クリーチャーへの参照
 * @param dir 方向(5ならばグローバル変数 target_col/target_row の座標を目標にする)
 * @param plev プレイヤーレベル(=効力)
 * @return 作用が実際にあった場合TRUEを返す
 */
bool fear_monster(CreatureEntity &creature, const Direction &dir, PLAYER_LEVEL plev)
{
    BIT_FLAGS flg = PROJECT_STOP | PROJECT_KILL | PROJECT_REFLECTABLE;
    return project_hook(creature, AttributeType::TURN_ALL, dir, plev, flg);
}

bool time_walk(CreatureEntity &creature)
{
    if (!creature.is_player()) {
        return false;
    }

    if (creature.is_timewalking()) {
        msg_print(_("既に時は止まっている。", "Time is already stopped."));
        return false;
    }

    creature.set_timewalking(true);
    msg_print(_("「時よ！」", "You yell 'Time!'"));
    //	msg_print(_("「『ザ・ワールド』！時は止まった！」", "You yell 'The World! Time has stopped!'"));
    msg_erase();

    creature.sub_energy_need(1000 + (100 + creature.get_current_mp() - 50) * TURNS_PER_TICK / 10);
    DeferredUpdateRequests::get_instance().request_monster_update_and_map_redrawing();
    handle_stuff(creature);
    return true;
}

/*!
 * @brief プレイヤーのヒットダイスを振る / Role Hitpoints
 * @param creature クリーチャーへの参照
 * @param options スペル共通オプション
 */
void roll_hitdice(CreatureEntity &creature, spell_operation options)
{
    if (!creature.is_player()) {
        return;
    }

    // hp_table[] のロールはプレイヤー・モンスター共通の処理に集約。
    creature.roll_hp_table();

    creature.remove_knowledge(KNOW_HPRATE);

    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(StatusRecalculatingFlag::HP);
    dur.set_flag(MainWindowRedrawingFlag::HP);
    dur.set_flag(SubWindowRedrawingFlag::PLAYER);
    if (!(options & SPOP_NO_UPDATE)) {
        handle_stuff(creature);
    }

    if (!(options & SPOP_DISPLAY_MES)) {
        return;
    }

    if (options & SPOP_DEBUG) {
        msg_print(_("現在の体力ランクは {}/100 です。", "Your life rate is {}/100 now."), creature.calc_life_rating());
        creature.add_knowledge(KNOW_HPRATE);
        return;
    }

    msg_print(_("体力ランクが変わった。", "Life rate has changed."));
}

bool life_stream(CreatureEntity &creature, bool message, bool virtue_change)
{
    if (virtue_change) {
        chg_virtue(creature, Virtue::VITALITY, 1);
        chg_virtue(creature, Virtue::UNLIFE, -5);
    }

    if (message) {
        creature.notify_self(_("体中に生命力が満ちあふれてきた！", "You feel life flow through your body!"), _("{}の体に生命力が満ちあふれた！", "{} is filled with life force!"));
    }

    restore_level(creature);

    // [提案D2] 以降の治療系は setter/do_res_stat 側でメッセージがプレイヤー限定に
    // なるため、モンスターにも安全。ガード撤去。
    BadStatusSetter bss(creature);
    (void)bss.set_poison(0);
    (void)bss.set_blindness(0);
    (void)bss.set_confusion(0);
    (void)bss.hallucination(0);
    (void)bss.set_stun(0);
    (void)bss.set_cut(0);
    (void)bss.set_paralysis(0);
    (void)restore_all_status(creature);
    (void)set_berserk(creature, 0, true);
    handle_stuff(creature);
    hp_player(creature, 5000);

    return true;
}

bool heroism(CreatureEntity &creature, int base)
{
    // [提案D2] メッセージは setter 内の notify_self seam でプレイヤーのみ表示される。
    // モンスターにも安全に適用できるため is_player ガードを撤去。
    auto ident = false;
    if (BadStatusSetter(creature).set_fear(0)) {
        ident = true;
    }

    if (set_hero(creature, creature.get_timed_effect(CreatureTimedEffect::HERO) + randint1(base) + base, false)) {
        ident = true;
    }

    if (hp_player(creature, 10)) {
        ident = true;
    }

    return ident;
}

bool berserk(CreatureEntity &creature, int base)
{
    // [提案D2] is_player ガード撤去 (メッセージは notify_self seam でプレイヤーのみ)。
    auto ident = false;
    if (BadStatusSetter(creature).set_fear(0)) {
        ident = true;
    }

    if (set_berserk(creature, creature.get_timed_effect(CreatureTimedEffect::BERSERK) + randint1(base) + base, false)) {
        ident = true;
    }

    if (hp_player(creature, 30)) {
        ident = true;
    }

    return ident;
}

bool cure_light_wounds(CreatureEntity &creature, int pow)
{
    // [提案D2] is_player ガード撤去 (メッセージは notify_self seam でプレイヤーのみ)。
    auto ident = false;
    if (hp_player(creature, pow)) {
        ident = true;
    }

    BadStatusSetter bss(creature);
    if (bss.set_blindness(0)) {
        ident = true;
    }

    if (bss.mod_cut(-10)) {
        ident = true;
    }

    if (set_berserk(creature, 0, true)) {
        ident = true;
    }

    return ident;
}

bool cure_serious_wounds(CreatureEntity &creature, int pow)
{
    // [提案D2] is_player ガード撤去 (メッセージは notify_self seam でプレイヤーのみ)。
    auto ident = false;
    if (hp_player(creature, pow)) {
        ident = true;
    }

    BadStatusSetter bss(creature);
    if (bss.set_blindness(0)) {
        ident = true;
    }

    if (bss.set_confusion(0)) {
        ident = true;
    }

    if (bss.set_cut((creature.get_remaining_cut() / 2) - 50)) {
        ident = true;
    }

    if (set_berserk(creature, 0, true)) {
        ident = true;
    }

    return ident;
}

bool cure_critical_wounds(CreatureEntity &creature, int pow)
{
    // [提案D2] is_player ガード撤去 (メッセージは notify_self seam でプレイヤーのみ)。
    auto ident = false;
    if (hp_player(creature, pow)) {
        ident = true;
    }

    BadStatusSetter bss(creature);
    if (bss.set_blindness(0)) {
        ident = true;
    }

    if (bss.set_confusion(0)) {
        ident = true;
    }

    if (bss.set_poison(0)) {
        ident = true;
    }

    if (bss.set_stun(0)) {
        ident = true;
    }

    if (bss.set_cut(0)) {
        ident = true;
    }

    if (set_berserk(creature, 0, true)) {
        ident = true;
    }

    return ident;
}

bool true_healing(CreatureEntity &creature, int pow)
{
    // [提案D2] is_player ガード撤去 (メッセージは notify_self seam でプレイヤーのみ)。
    auto ident = false;
    if (hp_player(creature, pow)) {
        ident = true;
    }

    BadStatusSetter bss(creature);
    if (bss.set_blindness(0)) {
        ident = true;
    }

    if (bss.set_confusion(0)) {
        ident = true;
    }

    if (bss.set_poison(0)) {
        ident = true;
    }

    if (bss.set_stun(0)) {
        ident = true;
    }

    if (bss.set_cut(0)) {
        ident = true;
    }

    if (bss.hallucination(0)) {
        ident = true;
    }

    return ident;
}

bool restore_mana(CreatureEntity &creature, bool magic_eater)
{
    if (!creature.is_player()) {
        return false;
    }

    auto &dur = DeferredUpdateRequests::get_instance();
    if (CreatureClass(creature).equals(PlayerClassType::MAGIC_EATER) && magic_eater) {
        // 魔力復活による、魔道具術師の取り込んだ魔法の回復量
        // 取り込み数が10回未満: 3 回分回復
        // 取り込み数が10回以上: 取り込み回数/3 回分回復
        auto magic_eater_data = CreatureClass(creature).get_specific_data<MagicEaterDataList>();
        for (auto tval : { ItemKindType::STAFF, ItemKindType::WAND }) {
            for (auto &item : magic_eater_data->get_item_group(tval)) {
                item.charge += (item.count < 10) ? EATER_CHARGE * 3 : item.count * EATER_CHARGE / 3;
                item.charge = std::min(item.charge, item.count * EATER_CHARGE);
            }
        }

        auto sval = 0;
        const auto &baseitems = BaseitemList::get_instance();
        for (auto &item : magic_eater_data->get_item_group(ItemKindType::ROD)) {
            const auto &baseitem = baseitems.lookup_baseitem({ ItemKindType::ROD, sval });
            item.charge -= ((item.count < 10) ? EATER_ROD_CHARGE * 3 : item.count * EATER_ROD_CHARGE / 3) * baseitem.pval;
            item.charge = std::max(item.charge, 0);
            ++sval;
        }

        msg_print(_("頭がハッキリとした。", "You feel your head clear."));
        dur.set_flag(SubWindowRedrawingFlag::PLAYER);
        return true;
    }

    if (creature.get_current_mp() >= creature.get_max_mp()) {
        return false;
    }

    creature.set_current_mp(creature.get_max_mp());
    creature.current_mp_frac = 0;
    msg_print(_("頭がハッキリとした。", "You feel your head clear."));
    dur.set_flag(MainWindowRedrawingFlag::MP);
    return true;
}

bool restore_all_status(CreatureEntity &creature)
{
    // [提案D2] メッセージは do_res_stat 側でプレイヤーのみ表示されるためガード撤去。
    bool ident = false;
    if (do_res_stat(creature, A_STR)) {
        ident = true;
    }
    if (do_res_stat(creature, A_INT)) {
        ident = true;
    }
    if (do_res_stat(creature, A_WIS)) {
        ident = true;
    }
    if (do_res_stat(creature, A_DEX)) {
        ident = true;
    }
    if (do_res_stat(creature, A_CON)) {
        ident = true;
    }
    if (do_res_stat(creature, A_CHR)) {
        ident = true;
    }
    return ident;
}

bool fishing(CreatureEntity &creature)
{
    if (!creature.is_player()) {
        return false;
    }

    const auto dir = get_direction(creature);
    if (!dir) {
        return false;
    }

    const auto pos = creature.get_neighbor(dir);
    creature.set_fishing_dir(dir.dir());
    const auto &floor = *creature.get_floor();
    if (!floor.has_terrain_characteristics(pos, TerrainCharacteristics::WATER)) {
        msg_print(_("そこは水辺ではない。", "You can't fish here."));
        return false;
    }

    const auto &grid = floor.get_grid(pos);
    if (grid.has_monster()) {
        const auto m_name = monster_desc(creature, floor.get_monster(grid.m_idx), 0);
        msg_print(_("{}が邪魔だ！", "{} is standing in your way."), str_upcase_first(m_name));
        PlayerEnergy(creature).reset_player_turn();
        return false;
    }

    set_action(creature, ACTION_FISH);
    DeferredUpdateRequests::get_instance().set_flag(MainWindowRedrawingFlag::ACTION);
    return true;
}

/*!
 * @brief 装備を脱ぎ捨てて小宇宙を燃やす
 * @param creature クリーチャーへの参照
 * @param item_casting 脱ぐ装備品への参照
 * @return 脱いだら脱いだ後のアイテムへの shared_ptr、脱がなかったら nullptr
 * @details 脱いで落とした装備に timeout を設定するために装備品のアドレスを返す。
 */
std::shared_ptr<ItemEntity> cosmic_cast_off(CreatureEntity &creature, const ItemEntity &item_casting)
{
    if (!creature.is_player()) {
        return nullptr;
    }

    /* Cast off activated item */
    INVENTORY_IDX slot;
    for (slot = INVEN_MAIN_HAND; slot <= INVEN_FEET; slot++) {
        if (&item_casting == creature.inventory[slot].get()) {
            break;
        }
    }

    if (slot > INVEN_FEET) {
        return nullptr;
    }

    auto item = item_casting.clone();
    inven_item_increase(creature, slot, -item.number);
    inven_item_optimize(creature, slot);

    const auto old_o_idx = drop_near(creature, item, creature.get_position());
    const auto item_name = describe_flavor(creature, item, OD_NAME_ONLY);
    msg_print(_("{}を脱ぎ捨てた。", "You cast off {}."), item_name);
    sound(SoundKind::TAKE_OFF);

    /* Get effects */
    msg_print(_("「燃え上がれ俺の小宇宙！」", "You say, 'Burn up my cosmo!"));
    TIME_EFFECT t = 20 + randint1(20);
    BadStatusSetter bss(creature);
    (void)bss.mod_blindness(t);
    (void)bss.set_fear(0);
    (void)set_tim_esp(creature, creature.get_timed_effect(CreatureTimedEffect::TIM_ESP) + t, false);
    (void)set_tim_regen(creature, creature.get_timed_effect(CreatureTimedEffect::TIM_REGEN) + t, false);
    (void)set_hero(creature, creature.get_timed_effect(CreatureTimedEffect::HERO) + t, false);
    (void)set_blessed(creature, creature.get_timed_effect(CreatureTimedEffect::BLESSED) + t, false);
    (void)mod_acceleration(creature, t, false);
    (void)set_berserk(creature, creature.get_timed_effect(CreatureTimedEffect::BERSERK) + t, false);
    if (CreatureClass(creature).equals(PlayerClassType::FORCETRAINER)) {
        set_current_ki(creature, true, creature.get_level() * 5 + 190);
        msg_print(_("気が爆発寸前になった。", "Your force absorbs the explosion."));
    }

    return old_o_idx > 0 ? creature.get_floor()->o_list[old_o_idx] : nullptr;
}

/*!
 * @brief 因果混乱処理 / Apply Nexus
 * @param attacker 因果混乱を与えたモンスターの情報参照
 * @param creature 因果混乱を受けるクリーチャーへの参照
 * @details
 * [提案D3] テレポートを統一プリミティブ (teleport_creature / teleport_creature_to)
 * 経由にし、メッセージを notify_self seam (提案D2) に載せ替えたことで is_player
 * ガードを撤去した。プレイヤー経路のメッセージ・乱数消費・移動処理は完全に不変。
 * 現状の呼出元 (effect-player-resist-hurt.cpp) は常にプレイヤーを渡すため挙動は変わらない。
 */
void apply_nexus(const CreatureEntity &attacker, CreatureEntity &creature)
{
    switch (randint1(7)) {
    case 1:
    case 2:
    case 3: {
        teleport_creature(creature, 200, TELEPORT_PASSIVE);
        break;
    }

    case 4:
    case 5: {
        teleport_creature_to(creature, attacker.get_position(), TELEPORT_PASSIVE);
        break;
    }

    case 6: {
        if (evaluate_percent(creature.get_skill_save())) {
            creature.notify_self(_("しかし効力を跳ね返した！", "You resist the effects!"), _("{}は効力を跳ね返した！", "{} resists the effects!"));
            break;
        }

        // teleport_level() の第 1 引数は視点となるプレイヤー、第 2 引数が対象 (0 ならプレイヤー自身)。
        teleport_level(PlayerType::get_instance(), creature.is_player() ? 0 : creature.get_self_m_idx());
        break;
    }

    case 7: {
        if (evaluate_percent(creature.get_skill_save())) {
            creature.notify_self(_("しかし効力を跳ね返した！", "You resist the effects!"), _("{}は効力を跳ね返した！", "{} resists the effects!"));
            break;
        }

        creature.notify_self(_("体がねじれ始めた...", "Your body starts to scramble..."), _("{}の体がねじれ始めた...", "{}'s body starts to scramble..."));
        status_shuffle(creature);
        break;
    }
    }
}

/*!
 * @brief プレイヤーのステータスシャッフル処理
 * @param creature クリーチャーへの参照
 */
void status_shuffle(CreatureEntity &creature)
{
    // [提案D2] メッセージ無しの純粋な能力値入替のためモンスターにも安全。ガード撤去。
    /* Pick a pair of stats */
    int i = randint0(A_MAX);
    int j;

    //!< @todo ここのループは一体何をしている？
    for (j = i; j == i; j = randint0(A_MAX)) { /* loop */
        ;
    }

    const auto max1 = creature.get_stat_max(i);
    const auto cur1 = creature.get_stat_cur(i);
    const auto max2 = creature.get_stat_max(j);
    const auto cur2 = creature.get_stat_cur(j);

    creature.set_stat_max(i, max2);
    creature.set_stat_cur(i, cur2);
    creature.set_stat_max(j, max1);
    creature.set_stat_cur(j, cur1);

    for (int k = 0; k < A_MAX; k++) {
        if (creature.get_stat_max(k) > creature.get_stat_max_max(k)) {
            creature.set_stat_max(k, creature.get_stat_max_max(k));
        }
        if (creature.get_stat_cur(k) > creature.get_stat_max_max(k)) {
            creature.set_stat_cur(k, creature.get_stat_max_max(k));
        }
    }

    DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::BONUS);
}
