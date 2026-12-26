/*!
 * @file movement-execution.cpp
 * @brief プレイヤーの歩行処理実装
 */

#include "action/movement-execution.h"
#include "action/open-close-execution.h"
#include "artifact/fixed-art-types.h"
#include "cmd-action/cmd-attack.h"
#include "core/disturbance.h"
#include "core/stuff-handler.h"
#include "floor/floor-base-definitions.h"
#include "floor/geometry.h"
#include "floor/pattern-walk.h"
#include "game-option/input-options.h"
#include "grid/grid.h"
#include "inventory/inventory-slot-types.h"
#include "locale/english.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "monster-race/race-flags-resistance.h"
#include "monster-race/race-resistance-mask.h"
#include "monster/monster-describer.h"
#include "monster/monster-info.h"
#include "monster/monster-status-setter.h"
#include "monster/monster-status.h"
#include "mutation/mutation-flag-types.h"
#include "object/warning.h"
#include "player-base/player-class.h"
#include "player-base/player-dancer.h"
#include "player-info/dancer-data-type.h"
#include "player-status/player-energy.h"
#include "player/player-move.h"
#include "player/player-status-flags.h"
#include "player/player-status.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/floor/wilderness-grid.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/terrain/terrain-definition.h"
#include "tracking/lore-tracker.h"
#include "util/bit-flags-calculator.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "world/world.h"
#include <fmt/format.h>

/*!
 * Determine if a "boundary" grid is "floor mimic"
 * @param grid グリッドへの参照
 * @param terrain 地形特性への参照
 * @param terrain_mimic ミミック地形特性への参照
 * @return 移動不能であればTRUE
 * @todo 負論理なので反転させたい
 */
static bool boundary_floor(const Grid &grid, const TerrainType &terrain, const TerrainType &terrain_mimic)
{
    auto is_boundary_floor = grid.mimic > 0;
    is_boundary_floor &= terrain.is_permanent_wall();
    is_boundary_floor &= terrain_mimic.flags.has_any_of({ TerrainCharacteristics::MOVE, TerrainCharacteristics::CAN_FLY });
    is_boundary_floor &= terrain_mimic.flags.has(TerrainCharacteristics::PROJECTION);
    is_boundary_floor &= terrain_mimic.flags.has_not(TerrainCharacteristics::OPEN);
    return is_boundary_floor;
}

/*!
 * @brief 該当地形のトラップがプレイヤーにとって無効かどうかを判定して返す /
 * Move creature in the given direction, with the given "pickup" flag.
 * @param creature クリーチャーへの参照
 * @param dir 移動方向
 * @param do_pickup 罠解除を試みながらの移動ならばTRUE
 * @param break_trap トラップ粉砕処理を行うならばTRUE
 * @return 実際に移動が行われたならばTRUEを返す。
 * @note
 * This routine should (probably) always induce energy expenditure.\n
 * @details
 * Note that moving will *always* take a turn, and will *always* hit\n
 * any monster which might be in the destination grid.  Previously,\n
 * moving into walls was "free" and did NOT hit invisible monsters.\n
 */
void exe_movement(CreatureEntity &creature, const Direction &dir, bool do_pickup, bool break_trap)
{
    const auto pos = creature.get_neighbor(dir);
    auto &floor = *creature.get_floor();
    auto &grid = floor.get_grid(pos);
    bool p_can_enter = player_can_enter(creature, grid.feat, CEM_P_CAN_ENTER_PATTERN);
    const auto &world = AngbandWorld::get_instance();
    if (!floor.is_underground() && !world.is_wild_mode() && ((pos.x == 0) || (pos.x == MAX_WID - 1) || (pos.y == 0) || (pos.y == MAX_HGT - 1))) {
        if (grid.mimic && player_can_enter(creature, grid.mimic, 0)) {
            auto &wilderness = WildernessGrids::get_instance();
            if ((pos.y == 0) && (pos.x == 0)) {
                wilderness.move_player_to(Direction(7));
                creature.oldpy = floor.height - 2;
                creature.oldpx = floor.width - 2;
                creature.set_ambush_flag(false);
            } else if ((pos.y == 0) && (pos.x == MAX_WID - 1)) {
                wilderness.move_player_to(Direction(9));
                creature.oldpy = floor.height - 2;
                creature.oldpx = 1;
                creature.set_ambush_flag(false);
            } else if ((pos.y == MAX_HGT - 1) && (pos.x == 0)) {
                wilderness.move_player_to(Direction(1));
                creature.oldpy = 1;
                creature.oldpx = floor.width - 2;
                creature.set_ambush_flag(false);
            } else if ((pos.y == MAX_HGT - 1) && (pos.x == MAX_WID - 1)) {
                wilderness.move_player_to(Direction(3));
                creature.oldpy = 1;
                creature.oldpx = 1;
                creature.set_ambush_flag(false);
            } else if (pos.y == 0) {
                wilderness.move_player_to(Direction(8));
                creature.oldpy = floor.height - 2;
                creature.oldpx = pos.x;
                creature.set_ambush_flag(false);
            } else if (pos.y == MAX_HGT - 1) {
                wilderness.move_player_to(Direction(2));
                creature.oldpy = 1;
                creature.oldpx = pos.x;
                creature.set_ambush_flag(false);
            } else if (pos.x == 0) {
                wilderness.move_player_to(Direction(4));
                creature.oldpx = floor.width - 2;
                creature.oldpy = pos.y;
                creature.set_ambush_flag(false);
            } else if (pos.x == MAX_WID - 1) {
                wilderness.move_player_to(Direction(6));
                creature.oldpx = 1;
                creature.oldpy = pos.y;
                creature.set_ambush_flag(false);
            }

            creature.set_leaving(true);
            PlayerEnergy(creature).set_player_turn_energy(100);
            return;
        }

        p_can_enter = false;
    }

    const auto &monster = floor.get_monster(grid.m_idx);

    auto &terrain = grid.get_terrain();
    auto p_can_kill_walls = creature.has_kill_wall();
    p_can_kill_walls &= terrain.flags.has(TerrainCharacteristics::CAN_DISINTEGRATE);
    p_can_kill_walls &= !p_can_enter || terrain.flags.has_not(TerrainCharacteristics::LOS);
    p_can_kill_walls &= terrain.flags.has_not(TerrainCharacteristics::PERMANENT);
    std::string m_name;
    bool can_move = true;
    bool do_past = false;
    if (grid.has_monster() && (monster.is_visible_on_map() || p_can_enter || p_can_kill_walls)) {
        const auto &monrace = monster.get_monrace();
        const auto is_stunned = creature.is_stunned();
        auto can_cast = !creature.is_confused();
        const auto is_hallucinated = creature.is_hallucinated();
        can_cast &= !is_hallucinated;
        can_cast &= monster.is_visible_on_map();
        can_cast &= !is_stunned;
        can_cast &= creature.get_mutations().has_not(PlayerMutationType::BERS_RAGE) || !creature.is_shero();
        if (!monster.is_hostile() && can_cast && pattern_seq(creature, pos) && (p_can_enter || p_can_kill_walls)) {
            (void)set_monster_csleep(*creature.get_floor(), grid.m_idx, 0);
            m_name = monster_desc(creature, monster, 0);
            if (monster.is_visible_on_map()) {
                if (!is_hallucinated) {
                    LoreTracker::get_instance().set_trackee(monster.get_ap_r_idx());
                }

                health_track(creature, grid.m_idx);
            }

            if ((creature.is_wielding(FixedArtifactId::STORMBRINGER) && (randint1(1000) > 666)) || CreatureClass(creature).equals(PlayerClassType::BERSERKER)) {
                do_cmd_attack(creature, pos.y, pos.x, HISSATSU_NONE);
                can_move = false;
            } else if (monster_can_cross_terrain(creature, floor.get_grid(creature.get_position()).feat, monrace, 0)) {
                do_past = true;
            } else {
                msg_print(_("{}が邪魔だ！", "{} is in your way!"), str_upcase_first(m_name));
                PlayerEnergy(creature).reset_player_turn();
                can_move = false;
            }
        } else {
            do_cmd_attack(creature, pos.y, pos.x, HISSATSU_NONE);
            can_move = false;
        }
    }

    const auto &riding_monster = floor.get_monster(creature.get_riding());
    const auto &riding_monrace = riding_monster.get_monrace();
    PlayerEnergy energy(creature);
    if (can_move && creature.get_riding()) {
        if (riding_monrace.behavior_flags.has(MonsterBehaviorType::NEVER_MOVE)) {
            msg_print(_("動けない！", "Can't move!"));
            energy.reset_player_turn();
            can_move = false;
            disturb(creature, false, true);
        } else if (riding_monster.is_fearful()) {
            const auto steed_name = monster_desc(creature, riding_monster, 0);
            msg_print(_("{}が恐怖していて制御できない。", "{} is too scared to control."), str_upcase_first(steed_name));
            can_move = false;
            disturb(creature, false, true);
        } else if (creature.is_riding_ryoute()) {
            can_move = false;
            disturb(creature, false, true);
        } else if (terrain.flags.has(TerrainCharacteristics::CAN_FLY) && (riding_monrace.feature_flags.has(MonsterFeatureType::CAN_FLY))) {
            /* Allow moving */
        } else if (terrain.flags.has(TerrainCharacteristics::CAN_SWIM) && (riding_monrace.feature_flags.has(MonsterFeatureType::CAN_SWIM))) {
            /* Allow moving */
        } else if (terrain.flags.has(TerrainCharacteristics::WATER) && riding_monrace.feature_flags.has_not(MonsterFeatureType::AQUATIC) && (terrain.flags.has(TerrainCharacteristics::DEEP) || riding_monrace.aura_flags.has(MonsterAuraType::FIRE))) {
            msg_print(_("{}の上に行けない。", "Can't swim."), grid.get_terrain(TerrainKind::MIMIC).name);
            energy.reset_player_turn();
            can_move = false;
            disturb(creature, false, true);
        } else if (terrain.flags.has_not(TerrainCharacteristics::WATER) && riding_monrace.feature_flags.has(MonsterFeatureType::AQUATIC)) {
            constexpr auto fmt = _("{}から上がれない。", "Can't land from {}.");
            const auto p_pos = creature.get_position();
            msg_print(fmt, floor.get_grid(p_pos).get_terrain(TerrainKind::MIMIC).name);
            energy.reset_player_turn();
            can_move = false;
            disturb(creature, false, true);
        } else if (terrain.flags.has(TerrainCharacteristics::LAVA) && riding_monrace.resistance_flags.has_none_of(RFR_EFF_IM_FIRE_MASK)) {
            msg_print(_("{}の上に行けない。", "Too hot to go through."), grid.get_terrain(TerrainKind::MIMIC).name);
            energy.reset_player_turn();
            can_move = false;
            disturb(creature, false, true);
        }

        if (can_move && riding_monster.is_stunned() && one_in_(2)) {
            const auto steed_name = monster_desc(creature, riding_monster, 0);
            msg_print(_("{}が朦朧としていてうまく動けない！", "You cannot control stunned {}!"), steed_name);
            can_move = false;
            disturb(creature, false, true);
        }
    }

    if (!can_move) {
    } else if (terrain.flags.has_not(TerrainCharacteristics::MOVE) && terrain.flags.has(TerrainCharacteristics::CAN_FLY) && !creature.has_levitation()) {
        msg_print(_("空を飛ばないと{}の上には行けない。", "You need to fly to go through the {}."), grid.get_terrain(TerrainKind::MIMIC).name);
        energy.reset_player_turn();
        can_move = false;
        // 拒否された移動で、走る・繰り返し歩き・トラベルが続かないようにする。
        disturb(creature, false, true);
    } else if (terrain.flags.has(TerrainCharacteristics::TREE) && !p_can_kill_walls) {
        const auto riding_wild_wood = creature.get_riding() && riding_monrace.wilderness_flags.has(MonsterWildernessType::WILD_WOOD);
        if (!CreatureClass(creature).equals(PlayerClassType::RANGER) && !creature.has_levitation() && !riding_wild_wood) {
            energy.mul_player_turn_energy(2);
        }
    } else if ((do_pickup != easy_disarm) && terrain.flags.has(TerrainCharacteristics::DISARM) && !grid.mimic) {
        if (!trap_can_be_ignored(creature, grid.feat)) {
            (void)exe_disarm(creature, pos.y, pos.x, dir);
            return;
        }
    } else if (!p_can_enter && !p_can_kill_walls) {
        const auto &terrain_mimic = grid.get_terrain(TerrainKind::MIMIC);
        const auto &name = terrain_mimic.name;
        can_move = false;
        if (!grid.is_mark() && !player_can_see_bold(creature, pos.y, pos.x)) {
            if (boundary_floor(grid, terrain, terrain_mimic)) {
                msg_print(_("それ以上先には進めないようだ。", "You feel you cannot go any more."));
            } else {
#ifdef JP
                msg_print("{}が行く手をはばんでいるようだ。", name);
#else
                msg_print("You feel {} {} blocking your way.", is_a_vowel(name[0]) ? "an" : "a", name);
#endif
                grid.info |= (CAVE_MARK);
                lite_spot(creature, pos);
            }
        } else {
            const auto is_confused = creature.is_confused();
            const auto is_stunned = creature.is_stunned();
            const auto is_hallucinated = creature.is_hallucinated();
            if (boundary_floor(grid, terrain, terrain_mimic)) {
                msg_print(_("それ以上先には進めない。", "You cannot go any more."));
                if (!(is_confused || is_stunned || is_hallucinated)) {
                    energy.reset_player_turn();
                }
            } else {
                if (easy_open && floor.has_closed_door_at(pos, true) && easy_open_door(creature, pos)) {
                    return;
                }

#ifdef JP
                msg_print("{}が行く手をはばんでいる。", name);
#else
                msg_print("There is {} {} blocking your way.", is_a_vowel(name[0]) ? "an" : "a", name);
#endif
                if (!(is_confused || is_stunned || is_hallucinated)) {
                    energy.reset_player_turn();
                }
            }
        }

        disturb(creature, false, true);
        if (!boundary_floor(grid, terrain, terrain_mimic)) {
            sound(SoundKind::HITWALL);
        }
    }

    if (can_move && !pattern_seq(creature, pos)) {
        const auto is_confused = creature.is_confused();
        const auto is_stunned = creature.is_stunned();
        const auto is_hallucinated = creature.is_hallucinated();
        if (!(is_confused || is_stunned || is_hallucinated)) {
            energy.reset_player_turn();
        }

        disturb(creature, false, true);
        can_move = false;
    }

    if (!can_move) {
        return;
    }

    if (creature.has_warning_flag() && (!process_warning(creature, pos))) {
        energy.set_player_turn_energy(25);
        return;
    }

    if (do_past) {
        msg_print(_("{}を押し退けた。", "You push past {}."), m_name);
    }

    if (world.is_wild_mode()) {
        const auto vec = dir.vec();
        if (vec.y > 0) {
            creature.oldpy = 1;
        }
        if (vec.y < 0) {
            creature.oldpy = MAX_HGT - 2;
        }
        if (vec.y == 0) {
            creature.oldpy = MAX_HGT / 2;
        }
        if (vec.x > 0) {
            creature.oldpx = 1;
        }
        if (vec.x < 0) {
            creature.oldpx = MAX_WID - 2;
        }
        if (vec.x == 0) {
            creature.oldpx = MAX_WID / 2;
        }
    }

    if (p_can_kill_walls) {
        cave_alter_feat(creature, pos.y, pos.x, TerrainCharacteristics::CAN_DISINTEGRATE);
        DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::FLOW);
    }

    uint32_t mpe_mode = MPE_ENERGY_USE;
    // 剣の舞は移動先で見えている敵を斬るので、移動先の視界を先に反映する
    if (PlayerDancer(creature).get_dance() == DancerDanceType::BLADE) {
        mpe_mode |= MPE_HANDLE_STUFF;
    }

    if (do_pickup != always_pickup) {
        mpe_mode |= MPE_DO_PICKUP;
    }

    if (break_trap) {
        mpe_mode |= MPE_BREAK_TRAP;
    }

    creature.plus_incident_tree("WALK", 1);

    static constexpr const char *dir_names[10] = {
        nullptr, "SW", "S", "SE", "W", "C", "E", "NW", "N", "NE"
    };

    const auto dir_id = dir.dir();
    if (dir_id >= 1 && dir_id <= 9 && dir_names[dir_id] != nullptr) {
        const auto walk_dir = fmt::format("WALK/{}", dir_names[dir_id]);
        creature.plus_incident_tree(walk_dir.data(), 1);
    }

    const auto pos_from = creature.get_position();
    // 店や建物の入口に入ったときは手番を使わない (move_player_effect() が行動力を 0 に戻す) ので、拍も溜めない
    // 眠りの罠などで麻痺したときは、拍が 0 に戻された直後なので溜め直さない
    if (move_player_effect(creature, pos.y, pos.x, mpe_mode) && (creature.get_energy_use() > 0) && !creature.is_paralyzed()) {
        PlayerDancer(creature).on_move(pos_from, creature.get_position());
    }
}
