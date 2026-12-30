#include "effect/effect-processor.h"
#include "core/stuff-handler.h"
#include "effect/effect-characteristics.h"
#include "effect/effect-feature.h"
#include "effect/effect-item.h"
#include "effect/effect-monster.h"
#include "effect/effect-player.h"
#include "effect/spells-effect-util.h"
#include "game-option/special-options.h"
#include "grid/grid.h"
#include "io/cursor.h"
#include "io/screen-util.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "monster/monster-info.h"
#include "monster/monster-util.h"
#include "player/player-status.h"
#include "spell/range-calc.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "target/projection-path-calculator.h"
#include "tracking/lore-tracker.h"
#include "util/bit-flags-calculator.h"
#include "view/display-messages.h"
#include "view/view-event.h"
#include <vector>

namespace {
Pos2D decide_source_position(CreatureEntity &creature, MONSTER_IDX src_idx, const Pos2D &pos_target, BIT_FLAGS flag)
{
    if (any_bits(flag, PROJECT_JUMP)) {
        return pos_target;
    }
    if (is_monster(src_idx)) {
        return creature.get_floor()->get_monster(src_idx).get_position();
    }
    return creature.get_position();
}
}

/*!
 * @brief 汎用的なビーム/ボルト/ボール系処理のルーチン Generic
 * "beam"/"bolt"/"ball" projection routine.
 * @param src_idx 魔法を発動したモンスター(0ならばプレイヤー) / Index of "source"
 * monster (zero for "creature")
 * @param rad 効果半径(ビーム/ボルト = 0 / ボール = 1以上) / Radius of explosion
 * (0 = beam/bolt, 1 to 9 = ball)
 * @param target_y 目標Y座標 / Target y location (or location to travel "towards")
 * @param target_x 目標X座標 / Target x location (or location to travel "towards")
 * @param dam 基本威力 / Base damage roll to apply to affected monsters (or
 * creature)
 * @param typ 効果属性 / Type of damage to apply to monsters (and objects)
 * @param flag 効果フラグ / Extra bit flags (see PROJECT_xxxx)
 * @param monspell 効果元のモンスター魔法ID
 * @todo 似たような処理が山ほど並んでいる、何とかならないものか
 * @todo 引数にそのまま再代入していてカオスすぎる。直すのは簡単ではない
 */
/*!
 * @brief project() の軌跡と効果範囲のうち、プレイヤーから見えるものを表示用のイベントとして知らせる
 */
static void notify_view_projection(CreatureEntity &creature, MONSTER_IDX src_idx, const Pos2D &pos_source, const Pos2D &pos_target, const ProjectionPath &path, int path_n,
    const std::vector<std::pair<int, Pos2D>> &positions, POSITION rad, AttributeType typ, BIT_FLAGS flag, bool breath)
{
    const auto &floor = *creature.get_floor();
    ViewEvent event;
    event.type = ViewEventType::PROJECTION;
    event.attribute = enum2i(typ);
    event.radius = rad;
    event.is_beam = any_bits(flag, PROJECT_BEAM);
    event.is_breath = breath;
    if (src_idx > 0) {
        event.actor = make_view_event_actor(floor.m_list[src_idx]);
    } else if (src_idx == 0) {
        event.actor = make_view_event_actor(creature);
    }
    // 罠など、クリーチャーでない発生源だけ発生点を見せる (見えないモンスターの位置は明かさない)
    if ((src_idx < 0) && !event.actor.has_pos && floor.has_los_at(pos_source)) {
        event.actor.pos = pos_source;
        event.actor.has_pos = true;
    }
    if (floor.has_los_at(pos_target)) {
        event.target.pos = pos_target;
        event.target.has_pos = true;
    }

    auto count = 0;
    for (const auto &pos : path) {
        if (count++ >= path_n) {
            break;
        }
        if (floor.has_los_at(pos)) {
            event.path.push_back(pos);
        }
    }
    for (const auto &[dist, pos] : positions) {
        if (floor.has_los_at(pos)) {
            event.area.emplace_back(dist, pos);
        }
    }

    if (event.path.empty() && event.area.empty()) {
        return;
    }

    notify_view_event(event);
}

ProjectResult project(CreatureEntity &creature, const MONSTER_IDX src_idx, POSITION rad, const POSITION target_y, const POSITION target_x, const int dam,
    const AttributeType typ, BIT_FLAGS flag, tl::optional<CapturedMonsterType *> cap_mon_ptr)
{
    monster_target_y = creature.y;
    monster_target_x = creature.x;

    ProjectResult res;
    const Pos2D pos_target(target_y, target_x);
    const auto pos_source = decide_source_position(creature, src_idx, pos_target, flag);

    if (flag & (PROJECT_THRU)) {
        if (pos_source == pos_target) {
            flag &= ~(PROJECT_THRU);
        }
    }

    auto breath = false;
    auto old_hide = false;
    if (flag & (PROJECT_BREATH)) {
        breath = true;
        if (flag & PROJECT_HIDE) {
            old_hide = true;
        }
        flag |= PROJECT_HIDE;
    }

    std::vector<Pos2D> project_positions;
    if (flag & (PROJECT_BEAM)) {
        project_positions.push_back(pos_source);
    }

    switch (typ) {
    case AttributeType::LITE:
    case AttributeType::LITE_WEAK:
        if (breath || (flag & PROJECT_BEAM)) {
            flag |= (PROJECT_LOS);
        }
        break;
    case AttributeType::DISINTEGRATE:
        flag |= (PROJECT_GRID);
        if (breath || (flag & PROJECT_BEAM)) {
            flag |= (PROJECT_DISI);
        }
        break;
    default:
        break;
    }

    /* Calculate the projection path */
    const auto &system = AngbandSystem::get_instance();
    const auto range = project_length != 0 ? project_length : AngbandSystem::get_instance().get_max_range();
    auto &floor = *creature.get_floor();
    ProjectionPath path_g(floor, range, creature.get_position(), pos_source, pos_target, flag);
    handle_stuff(creature);

    auto k = 0;
    Pos2D pos_path = pos_source;
    auto visual = false;
    auto see_s_msg = true;
    const auto is_blind = creature.is_blind();
    for (const auto &pos : path_g) {
        if (flag & PROJECT_DISI) {
            if (floor.can_block_disintegration_at(pos) && (rad > 0)) {
                break;
            }
        } else if (flag & PROJECT_LOS) {
            if (!floor.has_los_terrain_at(pos) && (rad > 0)) {
                break;
            }
        } else {
            if (!floor.has_terrain_characteristics(pos, TerrainCharacteristics::PROJECTION) && (rad > 0)) {
                break;
            }
        }
        if (flag & (PROJECT_BEAM)) {
            project_positions.push_back(pos);
        }

        if (delay_factor > 0) {
            if (!is_blind && !(flag & (PROJECT_HIDE | PROJECT_FAST))) {
                if (panel_contains(pos) && floor.has_los_at(pos)) {
                    print_bolt_pict(creature, pos_path, pos, typ);
                    move_cursor_relative(pos.y, pos.x);
                    term_fresh();
                    term_request(TerminalRequest::DELAY, delay_factor);
                    lite_spot(creature, pos);
                    term_fresh();
                    if (flag & (PROJECT_BEAM)) {
                        print_bolt_pict(creature, pos, pos, typ);
                    }

                    visual = true;
                } else if (visual) {
                    term_request(TerminalRequest::DELAY, delay_factor);
                }
            }
        }

        pos_path = pos;
        k++;
    }

    auto path_n = k;
    const auto pos_impact = pos_path;
    if (breath && !path_n) {
        breath = false;
        if (!old_hide) {
            flag &= ~(PROJECT_HIDE);
        }
    }

    // 中心からの距離と位置のペア
    std::vector<std::pair<int, Pos2D>> positions;
    for (const auto &pos : project_positions) {
        // ビームの軌道上はすべての座標が効果の中心なので距離は0固定
        positions.emplace_back(0, pos);
    }
    project_length = 0;

    /* If we found a "target", explode there */
    if (path_n <= system.get_max_range()) {
        if ((flag & (PROJECT_BEAM)) && !positions.empty()) {
            positions.pop_back();
        }

        if (breath) {
            flag &= ~(PROJECT_HIDE);
            auto breath_positions = breath_shape(creature, path_g, path_n, rad, pos_source, pos_impact, typ);
            positions.insert(positions.end(), std::make_move_iterator(breath_positions.begin()), std::make_move_iterator(breath_positions.end()));
        } else {
            auto ball_positions = ball_shape(creature, pos_impact, rad, typ);
            positions.insert(positions.end(), std::make_move_iterator(ball_positions.begin()), std::make_move_iterator(ball_positions.end()));
        }
    }

    if (positions.empty()) {
        return res;
    }

    // 3D 表示などの演出のため、プレイヤーから見える軌跡と効果範囲を知らせる (端末版の描画と同じく、盲目や PROJECT_HIDE では知らせない)
    // ブレスは上で PROJECT_HIDE を外しているので、呼出元が隠すよう指定したか (old_hide) も見る
    if (is_view_event_sink_active() && !is_blind && !(flag & (PROJECT_HIDE)) && !old_hide) {
        notify_view_projection(creature, src_idx, pos_source, pos_target, path_g, path_n, positions, rad, typ, flag, breath);
    }

    if (!is_blind && !(flag & (PROJECT_HIDE)) && (delay_factor > 0)) {
        auto drawn = false;
        auto pos_total = 0;
        for (auto dist_step = 0; std::cmp_less(pos_total, positions.size()); ++dist_step) {
            auto can_see_disi = breath && any_bits(flag, PROJECT_DISI) && floor.has_los_at(pos_source);
            can_see_disi |= !breath && any_bits(flag, PROJECT_DISI) && floor.has_los_at(pos_impact);
            for (const auto &[dist, pos] : positions) {
                if (dist != dist_step) {
                    continue;
                }
                if (panel_contains(pos) && (can_see_disi || floor.has_los_at(pos))) {
                    drawn = true;
                    print_bolt_pict(creature, pos, pos, typ);
                }
                pos_total++;
            }

            move_cursor_relative(pos_impact.y, pos_impact.x);
            term_fresh();
            if (visual || drawn) {
                term_request(TerminalRequest::DELAY, delay_factor);
            }
        }

        if (drawn) {
            for (const auto &[_, pos] : positions) {
                if (panel_contains(pos) && floor.has_los_at(pos)) {
                    lite_spot(creature, pos);
                }
            }

            move_cursor_relative(pos_impact.y, pos_impact.x);
            term_fresh();
        }
    }

    update_creature(creature);

    const auto p_pos = creature.get_position();
    if (flag & PROJECT_KILL) {
        see_s_msg = is_monster(src_idx) ? is_seen(creature, floor.get_monster(src_idx))
                                        : (is_player(src_idx) ? true : (player_can_see_bold(creature, pos_source.y, pos_source.x) && projectable(floor, p_pos, pos_source)));
    }

    if (flag & (PROJECT_GRID)) {
        for (const auto &[dist, pos] : positions) {
            const auto effective_dist = breath ? dist_to_line(pos, pos_source, pos_impact) : dist;
            if (affect_feature(creature, src_idx, effective_dist, pos.y, pos.x, dam, typ)) {
                res.notice = true;
            }
        }
    }

    update_creature(creature);
    if (flag & (PROJECT_ITEM)) {
        for (const auto &[dist, pos] : positions) {
            const auto effective_dist = breath ? dist_to_line(pos, pos_source, pos_impact) : dist;
            if (affect_item(creature, src_idx, effective_dist, pos.y, pos.x, dam, typ)) {
                res.notice = true;
            }
        }
    }

    FallOffHorseEffect fall_off_horse_effect(creature);
    if (flag & (PROJECT_KILL)) {
        project_m_n = 0;
        project_m_x = 0;
        project_m_y = 0;
        auto &tracker = LoreTracker::get_instance();
        for (const auto &[dist, pos] : positions) {
            const auto &grid = floor.get_grid(pos);
            if (positions.size() <= 1) {
                const auto &monster = floor.get_monster(grid.m_idx);
                const auto &monrace = monster.get_monrace();
                if ((flag & PROJECT_REFLECTABLE) && grid.m_idx && (monrace.misc_flags.has(MonsterMiscType::REFLECTING) || monster.has_race_granted_reflection()) && (!monster.is_riding() || !(flag & PROJECT_PLAYER)) && (!src_idx || path_n > 1) && !one_in_(10)) {

                    Pos2D pos_reflection(0, 0);
                    auto max_attempts = 10;
                    do {
                        pos_reflection.y = pos_source.y - 1 + randint1(3);
                        pos_reflection.x = pos_source.x - 1 + randint1(3);
                        max_attempts--;
                    } while (max_attempts && floor.contains(pos_reflection, FloorBoundary::OUTER_WALL_INCLUSIVE) && !projectable(floor, pos, pos_reflection));

                    if (max_attempts < 1) {
                        pos_reflection = pos_source;
                    }

                    if (is_seen(creature, monster)) {
                        const auto m_name = monster.is_visible_on_map() ? monster_desc(creature, monster, 0) : std::string(_("それ", "It"));
                        sound(SoundKind::REFLECT);
                        const auto reflect_message = monrace.get_message(m_name, MonsterMessageType::MESSAGE_REFLECT);
                        if (reflect_message) {
                            msg_print(*reflect_message);
                        }
                    } else if (!is_monster(src_idx)) {
                        sound(SoundKind::REFLECT);
                    }

                    if (is_original_ap_and_seen(creature, monster)) {
                        // 思い出 (既知の特性) への記録は定義の改変なので、可変の定義を取り直す
                        MonraceList::get_instance().get_monrace(monster.get_r_idx()).get_known_other_traits().set(MonsterMiscType::REFLECTING);
                    }

                    if (creature.is_located_at(pos) || one_in_(2)) {
                        flag &= ~(PROJECT_PLAYER);
                    } else {
                        flag |= PROJECT_PLAYER;
                    }

                    project(creature, grid.m_idx, 0, pos_reflection.y, pos_reflection.x, dam, typ, flag);
                    continue;
                }
            }

            /* Find the closest point in the blast */
            auto effective_dist = breath ? dist_to_line(pos, pos_source, pos_impact) : dist;

            if (creature.get_riding() && creature.is_located_at(pos)) {
                if (flag & PROJECT_PLAYER) {
                    if (flag & (PROJECT_BEAM | PROJECT_REFLECTABLE | PROJECT_AIMED)) {
                        /*
                         * A beam or bolt is well aimed
                         * at the PLAYER!
                         * So don't affects the mount.
                         */
                        continue;
                    } else {
                        /*
                         * The spell is not well aimed,
                         * So partly affect the mount too.
                         */
                        effective_dist++;
                    }
                }

                /*
                 * This grid is the original target.
                 * Or aimed on your horse.
                 */
                else if (pos == pos_target || (flag & PROJECT_AIMED)) {
                    /* Hit the mount with full damage */
                }

                /*
                 * Otherwise this grid is not the
                 * original target, it means that line
                 * of fire is obstructed by this
                 * monster.
                 */
                /*
                 * A beam or bolt will hit either
                 * creature or mount.  Choose randomly.
                 */
                else if (flag & (PROJECT_BEAM | PROJECT_REFLECTABLE)) {
                    if (one_in_(2)) {
                        /* Hit the mount with full damage */
                    } else {
                        flag |= PROJECT_PLAYER;
                        continue;
                    }
                }

                /*
                 * The spell is not well aimed, so
                 * partly affect both creature and
                 * mount.
                 */
                else {
                    effective_dist++;
                }
            }

            const auto monster_result = affect_monster(creature, src_idx, effective_dist, pos.y, pos.x, dam, typ, flag, see_s_msg, cap_mon_ptr, &fall_off_horse_effect);
            if (monster_result.obvious) {
                res.notice = true;
            }

            res.monster_lost_hp += monster_result.lost_hp;
        }
        /* Player affected one monster (without "jumping") */
        if (!src_idx && (project_m_n == 1) && none_bits(flag, PROJECT_JUMP)) {
            const Pos2D pos_project(project_m_y, project_m_x);
            const auto &grid = floor.get_grid(pos_project);
            if (grid.has_monster()) {
                auto &monster = floor.get_monster(grid.m_idx);
                if (monster.is_visible_on_map()) {
                    if (!creature.is_hallucinated()) {
                        tracker.set_trackee(monster.get_ap_r_idx());
                    }

                    health_track(creature, grid.m_idx);
                }
            }
        }
    }

    if (flag & (PROJECT_KILL)) {
        for (const auto &[dist, pos] : positions) {
            if (!creature.is_located_at(pos)) {
                continue;
            }

            /* Find the closest point in the blast */
            auto effective_dist = breath ? dist_to_line(pos, pos_source, pos_impact) : dist;

            if (creature.get_riding()) {
                if (flag & PROJECT_PLAYER) {
                    /* Hit the creature with full damage */
                }

                /*
                 * Hack -- When this grid was not the
                 * original target, a beam or bolt
                 * would hit either creature or mount,
                 * and should be choosen randomly.
                 *
                 * But already choosen to hit the
                 * mount at this point.
                 *
                 * Or aimed on your horse.
                 */
                else if (flag & (PROJECT_BEAM | PROJECT_REFLECTABLE | PROJECT_AIMED)) {
                    /*
                     * A beam or bolt is well aimed
                     * at the mount!
                     * So don't affects the creature.
                     */
                    continue;
                } else {
                    /*
                     * The spell is not well aimed,
                     * So partly affect the creature too.
                     */
                    effective_dist++;
                }
            }

            std::string who_name;
            if (is_monster(src_idx)) {
                who_name = monster_desc(creature, floor.get_monster(src_idx), MD_WRONGDOER_NAME);
            }

            if (affect_player(src_idx, creature, who_name.data(), effective_dist, pos.y, pos.x, dam, typ, flag, fall_off_horse_effect, project)) {
                res.notice = true;
                res.affected_player = true;
            }
        }
    }

    fall_off_horse_effect.apply();

    return res;
}
