#include "monster/monster-status-setter.h"
#include "avatar/avatar.h"
#include "cmd-visual/cmd-draw.h"
#include "core/speed-table.h"
#include "core/stuff-handler.h"
#include "core/window-redrawer.h"
#include "dungeon/quest-completion-checker.h"
#include "monster-floor/monster-move.h"
#include "monster-race/monster-kind-mask.h"
#include "monster-race/race-brightness-mask.h"
#include "monster/monster-describer.h"
#include "monster/monster-party.h"
#include "monster/monster-processor.h"
#include "monster/monster-util.h"
#include "monster/smart-learn-types.h"
#include "player/player-status-flags.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/monrace/monrace-definition.h"
#include "target/projection-path-calculator.h"
#include "tracking/health-bar-tracker.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "world/world.h"
#include <queue>
#include <string>
#include <unordered_set>
#include <vector>

/*!
 * @brief モンスターをペットにする
 * @param creature クリーチャーへの参照
 * @param m_ptr モンスター情報構造体の参照ポインタ
 */
void set_pet(CreatureEntity &creature, CreatureEntity &target)
{
    QuestCompletionChecker(creature, target).complete();
    target.set_constant_flag(MonsterConstantFlagType::PET);
    target.set_alliance_idx(AllianceType::NONE);

    // ペットになった個体は元のパーティから抜ける。集団AI (覚醒伝播・士気崩壊・
    // リーダー追従) は敵対する一団としての振舞いなので、味方に付いた個体を
    // 残すと敵の集団がプレイヤーのペットを起こしに来る等の不整合が生じる。
    // フロア間で連れ歩ける (party_mon[]) ため、別フロアで m_idx が衝突する
    // 懸念も併せて解消される。
    if (target.belongs_to_party()) {
        leave_party_and_succeed_leader(*creature.get_floor(), target);
    }
    if (target.get_monrace().kind_flags.has_none_of(alignment_mask)) {
        target.set_sub_align(SUB_ALIGN_NEUTRAL);
    }
}

/*!
 * @brief 敵対化した親モンスターの被召喚者 (parent_m_idx で親にリンクされた子) を集める (Issue #353)
 * @param floor 対象フロア
 * @param leader_m_idx 敵対化した親モンスターの m_idx
 * @return 連鎖敵対化の対象となる被召喚者の m_idx 一覧 (親→子→孫の順で重複なし)
 * @details 親にリンクされた、まだ敵対していない (ペット or 友好的な) 個体を幅優先で辿り、
 * その部分木全体を返す純粋関数 (副作用なし)。護衛 (escort) は生成時に parent_m_idx を
 * 持たない (Issue #6699) ため本経路では集まらず、同アライアンスの個体は set_hostile() 内の
 * アライアンス伝播で別途処理される。既に敵対している個体では辿りを止め、visited で既訪問を
 * 管理するので親子リンクに循環があっても停止する。フラグを変える前に部分木を確定させるため、
 * 呼出側が結果を敵対化していく順序に依存しない。
 */
std::vector<MONSTER_IDX> collect_summoned_followers(const FloorType &floor, MONSTER_IDX leader_m_idx)
{
    std::vector<MONSTER_IDX> followers;
    if (leader_m_idx <= 0) {
        return followers;
    }

    const auto monster_count = static_cast<int>(floor.m_list.size());
    std::queue<MONSTER_IDX> frontier;
    frontier.push(leader_m_idx);
    std::unordered_set<MONSTER_IDX> visited = { leader_m_idx };
    while (!frontier.empty()) {
        const auto parent_m_idx = frontier.front();
        frontier.pop();
        for (auto m_idx = 1; m_idx < monster_count; ++m_idx) {
            const auto &child = floor.m_list[m_idx];
            if (child.get_parent_m_idx() != parent_m_idx) {
                continue;
            }
            if (visited.contains(static_cast<MONSTER_IDX>(m_idx))) {
                continue;
            }
            // 既に敵対している子では伝播を止める (その先の子も辿らない)。
            if (!child.is_pet() && !child.is_friendly()) {
                continue;
            }
            visited.insert(static_cast<MONSTER_IDX>(m_idx));
            followers.push_back(static_cast<MONSTER_IDX>(m_idx));
            frontier.push(static_cast<MONSTER_IDX>(m_idx));
        }
    }

    return followers;
}

/*!
 * @brief モンスターを怒らせる
 * Anger the monster
 * @param m_ptr モンスター情報構造体の参照ポインタ
 */
void anger_monster(CreatureEntity &creature, CreatureEntity &target)
{
    if (AngbandSystem::get_instance().is_phase_out() || !target.is_friendly()) {
        return;
    }

    const auto m_name = monster_desc(creature, target, 0);
    msg_print(_("{}は怒った！", "{} gets angry!"), str_upcase_first(m_name));

    // 友好的だった親が敵対化するので、その被召喚者も連鎖的に敵対化させる (Issue #353)。
    // set_hostile() は同アライアンスの個体のフラグもまとめて消すので、親を敵対化する前に部分木を確定させる。
    auto &floor = *target.get_floor();
    const auto followers = collect_summoned_followers(floor, target.get_self_m_idx());
    target.set_hostile();
    for (const auto follower_m_idx : followers) {
        auto &follower = floor.m_list[follower_m_idx];
        if (follower.is_visible_on_map()) {
            const auto follower_name = monster_desc(creature, follower, 0);
            msg_print(_("{}も怒った！", "{} also gets angry!"), str_upcase_first(follower_name));
        }
        follower.set_hostile();
    }

    chg_virtue(creature, Virtue::INDIVIDUALISM, 1);
    chg_virtue(creature, Virtue::HONOUR, -1);
    chg_virtue(creature, Virtue::JUSTICE, -1);
    chg_virtue(creature, Virtue::COMPASSION, -1);
}

/*!
 * @brief モンスターの睡眠状態値をセットする。0で起きる
 * @param floor フロアへの参照
 * @param m_idx モンスター参照ID
 * @param v セットする値
 * @return 別途更新処理が必要な場合TRUEを返す
 */
bool set_monster_csleep(FloorType &floor, MONSTER_IDX m_idx, int v)
{
    if (!floor.set_monster_timed_effect(m_idx, CreatureTimedEffect::SLEEP_OR_PARALYSIS, v, 10000)) {
        return false;
    }

    auto &monster = floor.get_monster(m_idx);
    auto &dur = DeferredUpdateRequests::get_instance();
    if (monster.is_visible_on_map()) {
        HealthBarTracker::get_instance().set_flags_if_shown(m_idx, monster);
    }

    if (monster.get_monrace().brightness_flags.has_any_of(has_ld_mask)) {
        dur.set_flag(StatusRecalculatingFlag::MONSTER_LITE);
    }

    return true;
}

/*!
 * @brief モンスターの加速状態値をセット
 * @param floor フロアへの参照
 * @param m_idx モンスター参照ID
 * @param v セットする値
 * @return 別途更新処理が必要な場合TRUEを返す
 */
bool set_monster_fast(FloorType &floor, MONSTER_IDX m_idx, int v)
{
    if (!floor.set_monster_timed_effect(m_idx, CreatureTimedEffect::ACCELERATION, v, 200)) {
        return false;
    }

    if (floor.get_monster(m_idx).is_riding()) {
        DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::BONUS);
    }

    return true;
}

/*
 * @brief モンスターの原則状態値をセット
 * @param floor フロアへの参照
 * @param m_idx モンスター参照ID
 * @param v セットする値
 * @return 別途更新処理が必要な場合TRUEを返す
 */
bool set_monster_slow(FloorType &floor, MONSTER_IDX m_idx, int v)
{
    if (!floor.set_monster_timed_effect(m_idx, CreatureTimedEffect::DECELERATION, v, 200)) {
        return false;
    }

    if (floor.get_monster(m_idx).is_riding()) {
        DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::BONUS);
    }

    return true;
}

/*!
 * @brief モンスターの朦朧状態値をセット
 * @param floor フロアへの参照
 * @param m_idx モンスター参照ID
 * @param v セットする値
 * @return 別途更新処理が必要な場合TRUEを返す
 */
bool set_monster_stunned(FloorType &floor, MONSTER_IDX m_idx, int v)
{
    return floor.set_monster_timed_effect(m_idx, CreatureTimedEffect::STUN, v, 200);
}

/*!
 * @brief モンスターの混乱状態値をセット
 * @param floor フロアへの参照
 * @param m_idx モンスター参照ID
 * @param v セットする値
 * @return 別途更新処理が必要な場合TRUEを返す
 */
bool set_monster_confused(FloorType &floor, MONSTER_IDX m_idx, int v)
{
    return floor.set_monster_timed_effect(m_idx, CreatureTimedEffect::CONFUSION, v, 200);
}

/*!
 * @brief モンスターの恐慌状態値をセット
 * @param floor フロアへの参照
 * @param m_idx モンスター参照ID
 * @param v セットする値
 * @return 別途更新処理が必要な場合TRUEを返す
 */
bool set_monster_monfear(FloorType &floor, MONSTER_IDX m_idx, int v)
{
    auto &monster = floor.get_monster(m_idx);

    // 狂乱状態のモンスターは恐怖しない
    if (monster.is_frenzied() && v > 0) {
        return false;
    }

    if (!floor.set_monster_timed_effect(m_idx, CreatureTimedEffect::FEAR, v, 200)) {
        return false;
    }

    if (monster.is_visible_on_map()) {
        HealthBarTracker::get_instance().set_flags_if_shown(m_idx, monster);
    }

    return true;
}

/*!
 * @brief モンスターの無敵状態値をセット
 * @param floor フロアへの参照
 * @param m_idx モンスター参照ID
 * @param v セットする値
 * @param energy_need TRUEならば無敵解除時に行動ターン消費を行う
 * @return 別途更新処理が必要な場合TRUEを返す
 */
bool set_monster_invulner(FloorType &floor, MONSTER_IDX m_idx, int v, bool energy_need)
{
    auto &monster = floor.get_monster(m_idx);
    const auto notice = floor.set_monster_timed_effect(m_idx, CreatureTimedEffect::INVULNERABILITY, v, 200);

    // 無敵が解除された (notice かつ v<=0) 場合、行動ターン消費のオプション処理。
    if (notice && (v <= 0) && energy_need && !AngbandWorld::get_instance().is_wild_mode()) {
        monster.add_energy_need(ENERGY_NEED());
    }

    if (!notice) {
        return false;
    }

    if (monster.is_visible_on_map()) {
        HealthBarTracker::get_instance().set_flags_if_shown(m_idx, monster);
    }

    return true;
}

/*!
 * @brief モンスターの時間停止処理
 * @param creature クリーチャーへの参照
 * @param m_idx 時間停止を行う敵のモンスターID
 * @param num 時間停止を行った敵が行動できる回数
 * @param vs_player TRUEならば時間停止開始処理を行う
 * @return 時間停止が行われている状態ならばTRUEを返す
 * @details monster_desc() は視認外のモンスターについて「何か」と返してくるので、この関数ではLOSや透明視等を判定する必要はない
 */
bool set_monster_timewalk(CreatureEntity &creature, MONSTER_IDX m_idx, int num, bool vs_player)
{
    auto &floor = *creature.get_floor();
    auto &monster = floor.get_monster(m_idx);
    auto &world = AngbandWorld::get_instance();
    const auto &monrace = monster.get_real_monrace();
    if (world.timewalk_m_idx) {
        return false;
    }

    if (vs_player) {
        const auto m_name = monster_desc(creature, monster, 0);
        const auto time_message = monrace.get_message(m_name, MonsterMessageType::MESSAGE_TIMESTOP);
        if (time_message) {
            msg_print(*time_message);
        }
        msg_erase();
    }

    if (creature.has_resist_time()) {
        msg_print(_("しかし、あなたは時を止める力を打ち消した！", "But, you have countered power of time stop!"));
        return false;
    }

    world.timewalk_m_idx = m_idx;
    if (vs_player) {
        do_cmd_redraw(creature);
    }

    while (num--) {
        if (!monster.is_valid()) {
            break;
        }

        process_monster(creature, world.timewalk_m_idx);
        monster.reset_target();
        handle_stuff_with_inventory_arrangement(creature);
        if (vs_player) {
            term_request(TerminalRequest::DELAY, 500);
        }
    }

    DeferredUpdateRequests::get_instance().request_monster_update_and_map_redrawing();
    world.timewalk_m_idx = 0;
    const auto p_pos = creature.get_position();
    const auto m_pos = monster.get_position();
    auto should_output_message = floor.has_los_at(m_pos);
    should_output_message &= projectable(floor, p_pos, m_pos);
    if (vs_player || should_output_message) {
        const auto m_name = monster_desc(creature, monster, 0);
        const auto time_message = monrace.get_message(m_name, MonsterMessageType::MESSAGE_TIMESTART);
        if (time_message) {
            msg_print(*time_message);
        }
        msg_erase();
    }

    handle_stuff(creature);
    return true;
}
