/*!
 *  @brief プレイヤーの移動処理 / Movement commands
 *  Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke
 */

#include "player/player-move.h"
#include "action/travel-execution.h"
#include "core/disturbance.h"
#include "core/special-internal-keys.h"
#include "core/stuff-handler.h"
#include "core/window-redrawer.h"
#include "dungeon/dungeon-flag-types.h"
#include "dungeon/quest.h"
#include "effect/attribute-types.h"
#include "effect/effect-characteristics.h"
#include "effect/effect-processor.h"
#include "floor/floor-util.h"
#include "floor/geometry.h"
#include "game-option/disturbance-options.h"
#include "grid/grid.h"
#include "grid/trap.h"
#include "inventory/player-inventory.h"
#include "io/input-key-requester.h"
#include "mind/mind-ninja.h"
#include "monster/monster-update.h"
#include "perception/object-perception.h"
#include "player-base/player-class.h"
#include "player-base/player-dancer.h"
#include "player-base/player-race.h"
#include "player-status/player-energy.h"
#include "player/attack-defense-types.h"
#include "player/player-status-flags.h"
#include "player/player-status.h"
#include "realm/realm-song-numbers.h"
#include "spell-kind/spells-floor.h"
#include "spell-realm/spells-song.h"
#include "status/action-setter.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/quest-definition.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/terrain/terrain-definition.h"
#include "system/terrain/terrain-list.h"
#include "target/target-checker.h"
#include "util/bit-flags-calculator.h"
#include "util/enum-converter.h"
#include "view/display-messages.h"

/*!
 * @brief 地形やその上のアイテムの隠された要素を全て明かす /
 * Search for hidden things
 * @param creature クリーチャーへの参照
 * @param y 対象となるマスのY座標
 * @param x 対象となるマスのX座標
 */
static void discover_hidden_things(CreatureEntity &creature, const Pos2D &pos)
{
    auto &floor = *creature.get_floor();
    const auto &grid = floor.get_grid(pos);
    if (grid.mimic && floor.has_trap_at(pos)) {
        disclose_grid(creature, pos);
        msg_print(_("トラップを発見した。", "You have found a trap."));
        disturb(creature, false, true);
    }

    if (grid.is_hidden_door()) {
        msg_print(_("隠しドアを発見した。", "You have found a secret door."));
        disclose_grid(creature, pos);
        disturb(creature, false, false);
    }

    for (const auto this_o_idx : grid.o_idx_list) {
        auto &item = *floor.o_list[this_o_idx];
        if (item.bi_key.tval() != ItemKindType::CHEST) {
            continue;
        }

        if (item.pval <= 0 || chest_traps[item.pval].none()) {
            continue;
        }

        if (!item.is_known()) {
            msg_print(_("箱に仕掛けられたトラップを発見した！", "You have discovered a trap on the chest!"));
            item.mark_as_known();
            DeferredUpdateRequests::get_instance().request_floor_item_lists_redrawing();
            disturb(creature, false, false);
        }
    }
}

/*!
 * @brief プレイヤーの探索処理判定
 * @param creature クリーチャーへの参照
 */
void search(CreatureEntity &creature)
{
    PERCENTAGE chance = creature.get_skill_search();
    if (creature.is_blind() || no_lite(creature)) {
        chance = chance / 10;
    }

    if (creature.is_confused() || creature.is_hallucinated()) {
        chance = chance / 10;
    }

    for (const auto &d : Direction::directions()) {
        if (evaluate_percent(chance)) {
            discover_hidden_things(creature, creature.get_neighbor(d));
        }
    }
}

/*!
 * @brief 移動に伴うプレイヤーのステータス変化処理
 * @param creature クリーチャーへの参照
 * @param ny 移動先Y座標
 * @param nx 移動先X座標
 * @param mpe_mode 移動オプションフラグ
 * @return プレイヤーが死亡やフロア離脱を行わず、実際に移動が可能ならばTRUEを返す。
 */
bool move_player_effect(CreatureEntity &creature, POSITION ny, POSITION nx, BIT_FLAGS mpe_mode)
{
    const Pos2D pos_new(ny, nx);
    const Pos2D pos_old(creature.y, creature.x);
    auto &floor = *creature.get_floor();
    auto &grid_new = floor.get_grid(pos_new);
    auto &grid_old = floor.get_grid(pos_old);
    const auto &terrain_new = grid_new.get_terrain();
    const auto &terrain_old = grid_old.get_terrain();
    auto &dur = DeferredUpdateRequests::get_instance();
    if (!(mpe_mode & MPE_STAYING)) {
        const auto om_idx = grid_old.m_idx;
        const auto nm_idx = grid_new.m_idx;
        creature.y = pos_new.y;
        creature.x = pos_new.x;

        // 地形に刻まれた説明があれば表示
        if (!grid_new.description().empty()) {
            if (can_read_floor_message(creature, pos_new)) {
                msg_print(_("{}にメッセージが刻まれている: ", "You see a message on {}: "), terrain_new.name);
                msg_print(grid_new.description());
            } else if (creature.is_blind()) {
                msg_print(_("足元に何かが刻まれているようだが、目が見えず読めない。", "You feel something carved underfoot, but you cannot see to read it."));
            } else {
                msg_print(_("足元に何かが刻まれているようだが、暗くて読めない。", "Something is carved underfoot, but it is too dark to read."));
            }
        }

        if (!(mpe_mode & MPE_DONT_SWAP_MON)) {
            grid_new.m_idx = om_idx;
            grid_old.m_idx = nm_idx;
            if (om_idx > 0) {
                auto &monster = floor.get_monster(om_idx);
                monster.set_position(pos_new);
                update_monster(creature, om_idx, true);
            }

            if (nm_idx > 0) {
                auto &monster = floor.get_monster(nm_idx);
                monster.set_position(pos_old);
                update_monster(creature, nm_idx, true);
            }
        }

        lite_spot(creature, pos_old);
        lite_spot(creature, pos_new);
        floor.set_note_and_redraw_walls_lit_from_player_side(pos_old, pos_new);
        verify_panel(creature);
        if (mpe_mode & MPE_FORGET_FLOW) {
            forget_flow(floor);
            dur.set_flag(StatusRecalculatingFlag::UN_VIEW);
            dur.set_flag(MainWindowRedrawingFlag::MAP);
        }

        static constexpr auto flags_srf = {
            StatusRecalculatingFlag::VIEW,
            StatusRecalculatingFlag::LITE,
            StatusRecalculatingFlag::FLOW,
            StatusRecalculatingFlag::MONSTER_LITE,
            StatusRecalculatingFlag::DISTANCE,
        };
        dur.set_flags(flags_srf);
        static constexpr auto flags_swrf = {
            SubWindowRedrawingFlag::OVERHEAD,
            SubWindowRedrawingFlag::DUNGEON,
        };
        dur.set_flags(flags_swrf);
        if ((!creature.is_blind() && !no_lite(creature)) || !floor.has_trap_at(pos_new)) {
            grid_new.info &= ~(CAVE_UNSAFE);
        }

        if (floor.is_underground() && floor.get_dungeon_definition().flags.has(DungeonFeatureType::FORGET)) {
            wiz_dark(creature);
        }

        if (mpe_mode & MPE_HANDLE_STUFF) {
            handle_stuff(creature);
        }

        if (CreatureClass(creature).equals(PlayerClassType::NINJA)) {
            if (grid_new.info & (CAVE_GLOW)) {
                set_superstealth(creature, false);
            } else if (creature.get_cur_lite() <= 0) {
                set_superstealth(creature, true);
            }
        }

        using Tc = TerrainCharacteristics;
        if ((creature.get_action() == ACTION_HAYAGAKE) && (terrain_new.flags.has_not(Tc::PROJECTION) || (!creature.has_levitation() && terrain_new.flags.has(Tc::DEEP)))) {
            msg_print(_("ここでは素早く動けない。", "You cannot run in here."));
            set_action(creature, ACTION_NONE);
        }

        if (CreatureRace(&creature).equals(PlayerRaceType::MERFOLK)) {
            if (terrain_new.flags.has(Tc::WATER) ^ terrain_old.flags.has(Tc::WATER)) {
                dur.set_flag(StatusRecalculatingFlag::BONUS);
                update_creature(creature);
            }
        }

        if (terrain_new.flags.has(TerrainCharacteristics::SLOW) ^ terrain_old.flags.has(TerrainCharacteristics::SLOW)) {
            dur.set_flag(StatusRecalculatingFlag::BONUS);
            update_creature(creature);
        }

        if (terrain_new.flags.has(Tc::ANTI_MAGIC) && terrain_old.flags.has_not(Tc::ANTI_MAGIC)) {
            msg_print(_("足元に魔力が吸い取られていく。ここでは魔法を使えそうにない。", "The ground drains the magic around you. You cannot cast spells here."));
            // 踏み込んだ手番の歌の効果 (壁を壊す歌等) が出る前に止める
            stop_singing(creature);
        }

        if (terrain_new.flags.has(Tc::ANTI_MELEE) && terrain_old.flags.has_not(Tc::ANTI_MELEE)) {
            msg_print(_("手足から力が抜けていく。ここでは直接攻撃できそうにない。", "The strength drains from your limbs. You cannot attack in melee here."));
        }
    }

    const Pos2D pos(ny, nx);
    if (mpe_mode & MPE_ENERGY_USE) {
        if (music_singing(creature, MUSIC_WALL)) {
            (void)project(creature, 0, 0, creature.y, creature.x, (60 + creature.get_level()), AttributeType::DISINTEGRATE, PROJECT_KILL | PROJECT_ITEM);
            if (!creature.is_located_at(pos) || creature.is_dead() || creature.is_leaving()) {
                return false;
            }
        }

        if ((creature.get_skill_perception() >= 50) || (0 == randint0(50 - creature.get_skill_perception()))) {
            search(creature);
        }

        if (creature.get_action() == ACTION_SEARCH) {
            search(creature);
        }
    }

    if (!(mpe_mode & MPE_DONT_PICKUP)) {
        carry(creature, any_bits(mpe_mode, MPE_DO_PICKUP));
    }

    // 自動拾い/自動破壊により床上のアイテムリストが変化した可能性があるので表示を更新。
    // 走っている間やトラベル中は描き直すと重いので、止まったとき (stop_running()・Travel::stop()) に要求する
    if (!creature.get_running() && !Travel::get_instance().is_ongoing()) {
        dur.request_floor_item_lists_redrawing();
        window_stuff(creature);
    }

    PlayerEnergy energy(creature);
    if (terrain_new.flags.has(TerrainCharacteristics::STORE)) {
        disturb(creature, false, true);
        energy.reset_player_turn();
        command_new = SPECIAL_KEY_STORE;
    } else if (terrain_new.flags.has(TerrainCharacteristics::BLDG)) {
        disturb(creature, false, true);
        energy.reset_player_turn();
        command_new = SPECIAL_KEY_BUILDING;
    } else if (terrain_new.flags.has(TerrainCharacteristics::QUEST_ENTER)) {
        disturb(creature, false, true);
        energy.reset_player_turn();
        command_new = SPECIAL_KEY_QUEST;
    } else if (terrain_new.flags.has(TerrainCharacteristics::QUEST_EXIT)) {
        const auto &quests = QuestList::get_instance();
        if (quests.get_quest(floor.quest_number).type == QuestKindType::FIND_EXIT) {
            complete_quest(creature, floor.quest_number);

            // チュートリアルには報酬を受け取る建物が無いので、その場で完了とする
            if (floor.quest_number == QuestId::TUTORIAL) {
                QuestList::get_instance().get_quest(QuestId::TUTORIAL).status = QuestStatusType::FINISHED;
            }
        }
        leave_quest_check(creature);
        floor.quest_number = i2enum<QuestId>(grid_new.special);
        floor.dun_level = 0;
        if (!floor.is_in_quest()) {
            creature.set_timed_effect(CreatureTimedEffect::WORD_RECALL, 0);
        }
        creature.oldpx = 0;
        creature.oldpy = 0;
        creature.set_leaving(true);
    } else if (terrain_new.flags.has(TerrainCharacteristics::HIT_TRAP) && !(mpe_mode & MPE_STAYING)) {
        disturb(creature, false, true);
        if (grid_new.mimic || terrain_new.flags.has(TerrainCharacteristics::SECRET)) {
            msg_print(_("トラップだ！", "You found a trap!"));
            disclose_grid(creature, creature.get_position());
        }

        if (PlayerDancer(creature).try_leap_over_trap()) {
            msg_print(_("軽やかに罠を跳び越えた。", "You nimbly leap over the trap."));
        } else {
            hit_trap(creature, any_bits(mpe_mode, MPE_BREAK_TRAP));
            if (!creature.is_located_at(pos) || creature.is_dead() || creature.is_leaving()) {
                return false;
            }
        }
    }

    if (!(mpe_mode & MPE_STAYING) && (disturb_trap_detect || alert_trap_detect) && creature.is_dtrap() && !(grid_new.info & CAVE_IN_DETECT)) {
        creature.set_dtrap(false);
        if (!(grid_new.info & CAVE_UNSAFE)) {
            if (alert_trap_detect) {
                msg_print(_("* 注意:この先はトラップの感知範囲外です！ *", "*Leaving trap detect region!*"));
            }

            if (disturb_trap_detect) {
                disturb(creature, false, true);
            }
        }
    }

    return creature.is_located_at(pos) && !creature.is_dead() && !creature.is_leaving();
}

/*!
 * @brief 該当地形のトラップがプレイヤーにとって無効かどうかを判定して返す
 * @param creature クリーチャーへの参照
 * @param feat 地形ID
 * @return トラップが自動的に無効ならばTRUEを返す
 */
bool trap_can_be_ignored(CreatureEntity &creature, FEAT_IDX feat)
{
    const auto &terrain = TerrainList::get_instance().get_terrain(feat);
    if (terrain.flags.has_not(TerrainCharacteristics::TRAP)) {
        return true;
    }

    switch (terrain.trap_type) {
    case TrapType::TRAPDOOR:
    case TrapType::PIT:
    case TrapType::SPIKED_PIT:
    case TrapType::POISON_PIT:
        if (creature.has_levitation()) {
            return true;
        }
        break;
    case TrapType::TELEPORT:
        if (creature.has_anti_tele()) {
            return true;
        }
        break;
    case TrapType::FIRE:
        if (creature.has_immune_fire()) {
            return true;
        }
        break;
    case TrapType::ACID:
        if (creature.has_immune_acid()) {
            return true;
        }
        break;
    case TrapType::BLIND:
        if (creature.has_resist_blind()) {
            return true;
        }
        break;
    case TrapType::CONFUSE:
        if (creature.has_resist_conf()) {
            return true;
        }
        break;
    case TrapType::POISON:
        if (creature.has_resist_pois()) {
            return true;
        }
        break;
    case TrapType::SLEEP:
        if (creature.has_free_act()) {
            return true;
        }
        break;
    default:
        break;
    }

    return false;
}
