#include "monster/monster-compaction.h"
#include "core/stuff-handler.h"
#include "game-option/play-record-options.h"
#include "io/write-diary.h"
#include "monster-floor/monster-remover.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "monster/monster-info.h"
#include "monster/monster-timed-effects.h"
#include "system/creature-entity.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "target/target-checker.h"
#include "tracking/health-bar-tracker.h"
#include "view/display-messages.h"
#include <utility>

/*!
 * @brief モンスター情報を配列内移動する / Move an object from index i1 to index i2 in the object list
 * @param creature クリーチャーへの参照
 * @param i1 配列移動元添字
 * @param i2 配列移動先添字
 */
static void compact_monsters_aux(CreatureEntity &creature, MONSTER_IDX i1, MONSTER_IDX i2)
{
    if (i1 == i2) {
        return;
    }

    auto &floor = *creature.get_floor();
    const auto &monster = floor.get_monster(i1);

    const auto y = monster.y;
    const auto x = monster.x;
    auto &grid = floor.grid_array[y][x];
    grid.m_idx = i2;

    // [フェーズ A-4b] 所持アイテムは inventory[] (CreatureEntity 共通) に統合済み。
    // monster は floor.m_list[i1→i2] の代入時に inventory[] を含めて移動するため、
    // floor.o_list 経由の held_m_idx 更新は不要

    const auto target_m_idx = Target::get_last_target().get_m_idx();
    if (target_m_idx == i1) {
        Target::set_last_target(Target::create_monster_target(creature, i2));
    }

    creature.remap_pet_riding_targets(i1, i2);

    if (monster.is_riding()) { // creature.get_riding() == i1 のままの方がいい？
        creature.set_riding(i2);
    }

    if (HealthBarTracker::get_instance().is_tracking(i1)) {
        health_track(creature, i2);
    }

    // 召喚主への参照を新しい添字へ張り替える。ペット以外 (友好的・敵対的) の個体も召喚主になる。
    for (auto i = 1; i < floor.m_max; i++) {
        auto &child_monster = floor.get_monster(static_cast<MONSTER_IDX>(i));
        if (child_monster.get_parent_m_idx() == i1) {
            child_monster.set_parent_m_idx(i2);
        }
    }

    // パーティのリーダー参照を新しい添字へ張り替える。リーダー自身も自分の m_idx を
    // 持っているため、この 1 ループでリーダー・メンバー双方が追従する。
    if (monster.belongs_to_party()) {
        for (auto i = 1; i < floor.m_max; i++) {
            auto &party_monster = floor.get_monster(static_cast<MONSTER_IDX>(i));
            if (party_monster.get_party_leader_m_idx() == i1) {
                party_monster.set_party_leader_m_idx(i2);
            }
        }
    }

    floor.m_list[i2] = std::move(floor.m_list[i1]);
    floor.m_list[i1].wipe();

    for (const auto mte : MONSTER_TIMED_EFFECT_LIST) {
        const auto index = floor.get_mproc_index(i1, mte);
        if (index >= 0) {
            floor.mproc_list[mte][*index] = i2;
        }
    }
}

/*!
 * @brief モンスター情報配列を圧縮する / Compact and Reorder the monster list
 * @param creature クリーチャーへの参照
 * @param size 圧縮後のモンスター件数目標
 * @details
 * This function can be very dangerous, use with caution!
 *
 * When actually "compacting" monsters, we base the saving throw
 * on a combination of monster level, distance from player, and
 * current "desperation".
 *
 * After "compacting" (if needed), we "reorder" the monsters into a more
 * compact order, and we reset the allocation info, and the "live" array.
 */
void compact_monsters(CreatureEntity &creature, int size)
{
    if (size) {
        msg_print(_("モンスター情報を圧縮しています...", "Compacting monsters..."));
    }

    /* Compact at least 'size' objects */
    auto &floor = *creature.get_floor();
    const auto p_pos = creature.get_position();
    for (int num = 0, cnt = 1; num < size; cnt++) {
        int cur_lev = 5 * cnt;
        int cur_dis = 5 * (20 - cnt);
        // [提案 14b]
        const auto candidates = creature.collect_creatures([&](const CreatureEntity &mon) {
            if (mon.get_monrace().level > cur_lev) {
                return false;
            }
            if (mon.is_riding()) {
                return false;
            }
            if ((cur_dis > 0) && (Grid::calc_distance(p_pos, mon.get_position()) < cur_dis)) {
                return false;
            }
            return true;
        });
        for (auto i : candidates) {
            const auto &monster = floor.get_monster(i);
            const auto &monrace = monster.get_monrace();
            int chance = 90;
            if (monrace.misc_flags.has(MonsterMiscType::QUESTOR) && (cnt < 1000)) {
                chance = 100;
            }

            if (monrace.kind_flags.has(MonsterKindType::UNIQUE)) {
                chance = 100;
            }

            if (evaluate_percent(chance)) {
                continue;
            }

            if (record_named_pet && monster.is_named_pet()) {
                const auto m_name = monster_desc(creature, monster, MD_INDEF_VISIBLE);
                exe_write_diary(floor, DiaryKind::NAMED_PET, RECORD_NAMED_PET_COMPACT, m_name);
            }

            delete_monster_idx(creature, i);
            num++;
        }
    }

    /* Excise dead monsters (backwards!) */
    for (MONSTER_IDX i = floor.m_max - 1; i >= 1; i--) {
        const auto &monster = floor.get_monster(i);
        if (monster.is_valid()) {
            continue;
        }

        compact_monsters_aux(creature, floor.m_max - 1, i);
        floor.m_max--;
    }
}
