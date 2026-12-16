#include "monster-floor/monster-remover.h"
#include "core/stuff-handler.h"
#include "floor/floor-object.h"
#include "floor/floor-util.h"
#include "game-option/birth-options.h"
#include "grid/grid.h"
#include "monster-floor/monster-corpse-leaver.h"
#include "monster-race/race-brightness-mask.h"
#include "monster/monster-party.h"
#include "monster/monster-status-setter.h"
#include "system/artifact/artifact-record.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "target/target-checker.h"
#include "tracking/health-bar-tracker.h"
#include "world/world.h"

/*!
 * @brief モンスター配列からモンスターを消去する
 * @param m_idx 消去するモンスターのフロア内インデックス
 * @details モンスターを削除するとそのモンスターが拾っていたアイテムも同時に削除される.
 */
void delete_monster_idx(CreatureEntity &creature, short m_idx)
{
    auto &floor = *creature.get_floor();
    auto &monster = floor.get_monster(m_idx);
    auto &monrace = monster.get_monrace();
    const auto m_pos = monster.get_position();
    monster.get_real_monrace().decrement_current_numbers();
    if (monrace.misc_flags.has(MonsterMiscType::MULTIPLY)) {
        floor.num_repro--;
    }

    if (monster.is_asleep()) {
        (void)set_monster_csleep(floor, m_idx, 0);
    }
    if (monster.is_accelerated()) {
        (void)set_monster_fast(floor, m_idx, 0);
    }
    if (monster.is_decelerated()) {
        (void)set_monster_slow(floor, m_idx, 0);
    }
    if (monster.is_stunned()) {
        (void)set_monster_stunned(floor, m_idx, 0);
    }
    if (monster.is_confused()) {
        (void)set_monster_confused(floor, m_idx, 0);
    }
    if (monster.is_fearful()) {
        (void)set_monster_monfear(floor, m_idx, 0);
    }
    if (monster.is_invulnerable()) {
        (void)set_monster_invulner(floor, m_idx, 0, false);
    }

    const auto target_m_idx = Target::get_last_target().get_m_idx();
    if (m_idx == target_m_idx) {
        Target::clear_last_target();
    }

    if (HealthBarTracker::get_instance().is_tracking(m_idx)) {
        health_track(creature, 0);
    }

    creature.clear_pet_riding_targets_pointing_to(m_idx);
    // ふつうは落馬の処理 (process_fall_off_horse()) で先に降りているが、それを通らずに消える経路
    // (召喚主が倒れて消える・ペット爆破で逃げ帰るなど) ではここで降ろす。
    // 階を移るときは、乗り直すときのために両手持ちの設定などを残して先に降りている (check_riding_preservation())
    if (monster.is_riding()) { // creature.get_riding() == m_idx のままの方がいい？
        creature.dismount();

        // 乗っているモンスターの速度などで決まる能力と、乗馬中の表示・乗っているモンスターの体力の表示が変わる
        auto &dur = DeferredUpdateRequests::get_instance();
        dur.set_flag(StatusRecalculatingFlag::BONUS);
        dur.request_riding_status_redrawing();
    }

    floor.get_grid(m_pos).m_idx = 0;
    // [フェーズ A-4b] inventory[] はモンスターと共に廃棄される (floor.o_list への
    // 残置参照はないため明示的な delete_items は不要)

    // 召喚元のモンスターが消滅した時は、召喚されたモンスターのparent_m_idxが
    // 召喚されたモンスター自身のm_idxを指すようにする
    for (MONSTER_IDX child_m_idx = 1; child_m_idx < floor.m_max; child_m_idx++) {
        auto &child_monster = floor.get_monster(child_m_idx);
        if (child_monster.is_valid() && child_monster.get_parent_m_idx() == m_idx) {
            child_monster.set_parent_m_idx(child_m_idx);
        }
    }

    // パーティのリーダーが消滅する場合は残ったメンバーへリーダーを引き継がせる。
    // 放置すると空いた添字を新しいモンスターが再利用した際に無関係な個体を
    // リーダーと見なしてしまう。
    if (monster.belongs_to_party()) {
        succeed_party_leader(floor, m_idx);
    }

    monster.wipe();
    floor.m_cnt--;
    lite_spot(creature, m_pos);
    if (monrace.brightness_flags.has_any_of(ld_mask)) {
        DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::MONSTER_LITE);
    }
}

/*!
 * @brief プレイヤーのフロア離脱に伴う全モンスター配列の消去
 * @param creature クリーチャーへの参照
 * @details 視覚効果なしでdelete_monster() をフロア全体に対して呼び出す.
 * モンスターと死体が持っている未鑑定の固定アーティファクトは、床の品 (wipe_o_list()) と同じ条件で
 * 生成済みフラグを戻す。フロアを保存していれば、読み込み直したときに改めて生成済みにする
 * (floor-changer.cpp の new_floor_allocation())。
 */
void wipe_monsters_list(CreatureEntity &creature)
{
    auto &monraces = MonraceList::get_instance();
    auto &floor = *creature.get_floor();
    if (!AngbandWorld::get_instance().character_dungeon || preserve_mode) {
        for_each_item_held_by_monsters(floor, [](ItemEntity &item) {
            if (item.is_fixed_artifact() && !item.is_known()) {
                ArtifactRecords::get_instance().set_generated(item.fa_id, false);
            }
        });
    }

    for (auto i = floor.m_max - 1; i >= 1; i--) {
        auto &monster = floor.get_monster(static_cast<MONSTER_IDX>(i));
        if (!monster.is_valid()) {
            continue;
        }

        floor.get_grid(monster.get_position()).m_idx = 0;
        monster.wipe();
    }

    wipe_corpses(floor);

    monraces.reset_current_numbers();
    floor.m_max = 1;
    floor.m_cnt = 0;
    floor.reset_mproc_max();
    floor.num_repro = 0;
    Target::clear_last_target();
    creature.reset_pet_riding_targets();
    health_track(creature, 0);
}

/*!
 * @brief 指定位置に存在するモンスターを削除する
 * @param creature クリーチャーへの参照
 * @param pos 削除するモンスターの座標
 */
void delete_monster(CreatureEntity &creature, const Pos2D &pos)
{
    auto &floor = *creature.get_floor();
    if (!floor.contains(pos, FloorBoundary::OUTER_WALL_EXCLUSIVE)) {
        return;
    }

    const auto &grid = floor.get_grid(pos);
    if (grid.has_monster()) {
        delete_monster_idx(creature, grid.m_idx);
    }
}
