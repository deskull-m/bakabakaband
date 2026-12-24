#include "dungeon/quest-completion-checker.h"
#include "alliance/alliance.h"
#include "effect/effect-characteristics.h"
#include "floor/floor-object.h"
#include "floor/floor-util.h"
#include "grid/grid.h"
#include "object-enchant/item-apply-magic.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/dungeon/quest-definition.h"
#include "system/enums/terrain/terrain-tag.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/terrain/terrain-definition.h"
#include "util/bit-flags-calculator.h"
#include "view/display-messages.h"
#include <algorithm>

bool quest_counts_alliance_kill(QuestKindType type, AllianceType target, AllianceType killed)
{
    return (type == QuestKindType::KILL_ANY_LEVEL) && (target != AllianceType::NONE) && (killed == target);
}

int64_t reduce_alliance_power(int64_t base_power, int64_t subtracted)
{
    return (std::max<int64_t>)(0, base_power - subtracted);
}

QuestCompletionChecker::QuestCompletionChecker(CreatureEntity &creature, const CreatureEntity &monster, bool is_death)
    : creature_ptr(&creature)
    , m_ptr(&monster)
    , is_death(is_death)
    , quest_idx(QuestId::NONE)
{
}

/*!
 * @brief 特定の敵を倒した際にクエスト達成処理 /
 * Check for "Quest" completion when a quest monster is killed or charmed.
 * @param creature クリーチャーへの参照
 * @param m_ptr 撃破したモンスターの構造体参照ポインタ
 */
void QuestCompletionChecker::complete()
{
    this->set_quest_idx();
    auto create_stairs = false;
    auto reward = false;
    auto &quests = QuestList::get_instance();
    if (inside_quest(this->quest_idx) && (quests.get_quest(this->quest_idx).status == QuestStatusType::TAKEN)) {
        this->q_ptr = &quests.get_quest(this->quest_idx);
        auto [tmp_create_stairs, tmp_reward] = this->switch_completion();
        create_stairs = tmp_create_stairs;
        reward = tmp_reward;
    }

    auto pos = this->make_stairs(create_stairs);
    if (!reward) {
        return;
    }

    this->make_reward(pos);
}

static bool check_quest_completion(CreatureEntity &creature, const QuestType &quest, const CreatureEntity &monster)
{
    const auto &floor = *creature.get_floor();
    if (quest.status != QuestStatusType::TAKEN) {
        return false;
    }

    if (any_bits(quest.flags, QUEST_FLAG_PRESET)) {
        return false;
    }

    if ((quest.level != floor.dun_level) && (quest.type != QuestKindType::KILL_ANY_LEVEL)) {
        return false;
    }

    if ((quest.type == QuestKindType::FIND_ARTIFACT) || (quest.type == QuestKindType::FIND_EXIT)) {
        return false;
    }

    auto kill_them_all = quest.type == QuestKindType::KILL_NUMBER;
    kill_them_all |= quest.type == QuestKindType::TOWER;
    kill_them_all |= quest.type == QuestKindType::KILL_ALL;
    if (kill_them_all) {
        return true;
    }

    auto is_target = (quest.type == QuestKindType::RANDOM) && (quest.r_idx == monster.get_r_idx());
    if ((quest.type == QuestKindType::KILL_LEVEL) || is_target) {
        return true;
    }

    if (quest_counts_alliance_kill(quest.type, quest.target_alliance, monster.get_alliance_idx())) {
        return true;
    }

    return false;
}

void QuestCompletionChecker::set_quest_idx()
{
    const auto &floor = *this->creature_ptr->get_floor();
    const auto &quests = QuestList::get_instance();
    this->quest_idx = floor.quest_number;
    if (inside_quest(this->quest_idx)) {
        return;
    }
    auto q = std::find_if(quests.rbegin(), quests.rend(), [this](auto q) { return check_quest_completion(*this->creature_ptr, q.second, *this->m_ptr); });

    if (q != quests.rend()) {
        this->quest_idx = q->first;
    } else {
        this->quest_idx = QuestId::NONE;
    }
}

std::tuple<bool, bool> QuestCompletionChecker::switch_completion()
{
    switch (this->q_ptr->type) {
    case QuestKindType::KILL_NUMBER:
        this->complete_kill_number();
        return std::make_tuple(false, false);
    case QuestKindType::KILL_ALL:
        this->complete_kill_all();
        return std::make_tuple(false, false);
    case QuestKindType::KILL_LEVEL:
    case QuestKindType::RANDOM:
        return this->complete_random();
    case QuestKindType::KILL_ANY_LEVEL:
        this->complete_kill_any_level();
        return std::make_tuple(false, false);
    case QuestKindType::TOWER:
        this->complete_tower();
        return std::make_tuple(false, false);
    default:
        return std::make_tuple(false, false);
    }
}

void QuestCompletionChecker::complete_kill_number()
{
    this->q_ptr->cur_num++;
    if (this->q_ptr->cur_num >= this->q_ptr->num_mon) {
        complete_quest(*this->creature_ptr, this->quest_idx);
        this->q_ptr->cur_num = 0;
    }
}

void QuestCompletionChecker::complete_kill_all()
{
    if (!this->m_ptr->is_hostile() || (this->count_all_hostile_monsters() != 1)) {
        return;
    }

    if (any_bits(this->q_ptr->flags, QUEST_FLAG_SILENT)) {
        this->q_ptr->status = QuestStatusType::FINISHED;
    } else {
        complete_quest(*this->creature_ptr, this->quest_idx);
    }
}

std::tuple<bool, bool> QuestCompletionChecker::complete_random()
{
    if (this->q_ptr->r_idx != this->m_ptr->get_r_idx()) {
        return std::make_tuple(false, false);
    }

    this->q_ptr->cur_num++;
    if (this->q_ptr->cur_num < this->q_ptr->max_num) {
        return std::make_tuple(false, false);
    }

    complete_quest(*this->creature_ptr, this->quest_idx);
    auto create_stairs = false;
    if (none_bits(this->q_ptr->flags, QUEST_FLAG_PRESET)) {
        create_stairs = true;
        this->creature_ptr->get_floor()->quest_number = QuestId::NONE;
    }

    if (this->quest_idx == QuestId::MELKO) {
        this->q_ptr->status = QuestStatusType::FINISHED;
    }

    auto reward = false;
    if (this->q_ptr->type == QuestKindType::RANDOM) {
        reward = true;
        this->q_ptr->status = QuestStatusType::FINISHED;
    }

    return std::make_tuple(create_stairs, reward);
}

void QuestCompletionChecker::complete_kill_any_level()
{
    // 標的アライアンスの構成員を「倒した」ので、その種族の戦力ぶん基本勢力指数を削る。
    // charm/テレポートレベル/逃走等の撃破でない完了契機 (is_death == false) では削らない
    // (カウント自体は KILL_NUMBER / KILL_ALL と同じく従来どおり進める)。
    const auto it = alliance_list.find(this->q_ptr->target_alliance);
    if (this->is_death && (it != alliance_list.end())) {
        auto &alliance = *it->second;
        const auto &monrace = MonraceList::get_instance().get_monrace(this->m_ptr->get_r_idx());
        alliance.set_base_power(reduce_alliance_power(alliance.get_base_power(), monrace.calc_power()));
    }

    this->q_ptr->cur_num++;
    if (this->q_ptr->cur_num >= this->q_ptr->max_num) {
        complete_quest(*this->creature_ptr, this->quest_idx);
        this->q_ptr->cur_num = 0;
    }
}

void QuestCompletionChecker::complete_tower()
{
    const auto &quests = QuestList::get_instance();
    if (!this->m_ptr->is_hostile()) {
        return;
    }

    if (this->count_all_hostile_monsters() != 1) {
        return;
    }

    this->q_ptr->status = QuestStatusType::STAGE_COMPLETED;
    auto is_tower_completed = quests.get_quest(QuestId::TOWER1).status == QuestStatusType::STAGE_COMPLETED;
    is_tower_completed &= quests.get_quest(QuestId::TOWER2).status == QuestStatusType::STAGE_COMPLETED;
    is_tower_completed &= quests.get_quest(QuestId::TOWER3).status == QuestStatusType::STAGE_COMPLETED;
    if (is_tower_completed) {
        complete_quest(*this->creature_ptr, QuestId::TOWER1);
    }
}

/*!
 * @brief 現在フロアに残っている敵モンスターの数を返す /
 * @return 現在の敵モンスターの数
 */
int QuestCompletionChecker::count_all_hostile_monsters()
{
    const auto &floor = *this->creature_ptr->get_floor();
    const auto hostile_monster_exists = [&floor](const Pos2D &pos) {
        const auto &grid = floor.get_grid(pos);
        return grid.has_monster() && floor.get_monster(grid.m_idx).is_hostile();
    };

    return std::ranges::count_if(floor.get_area(), hostile_monster_exists);
}

Pos2D QuestCompletionChecker::make_stairs(const bool create_stairs)
{
    auto m_pos = this->m_ptr->get_position();
    if (!create_stairs) {
        return m_pos;
    }

    auto &floor = *this->creature_ptr->get_floor();
    const auto *grid_ptr = &floor.get_grid(m_pos);
    while (floor.has_terrain_characteristics(m_pos, TerrainCharacteristics::PERMANENT) || !grid_ptr->o_idx_list.empty() || grid_ptr->is_object()) {
        m_pos = scatter(floor, m_pos, 1, PROJECT_NONE);
        grid_ptr = &floor.get_grid(m_pos);
    }

    msg_print(_("魔法の階段が現れた...", "A magical staircase appears..."));
    set_terrain_id_to_grid(*this->creature_ptr, m_pos, TerrainTag::DOWN_STAIR);
    DeferredUpdateRequests::get_instance().set_flag(StatusRecalculatingFlag::FLOW);
    return m_pos;
}

void QuestCompletionChecker::make_reward(const Pos2D pos)
{
    const auto drop_num = this->creature_ptr->get_floor()->dun_level / 15 + 1;
    const auto &monrace = this->m_ptr->get_monrace();
    for (auto i = 0; i < drop_num; i++) {
        while (auto item = make_object(*this->creature_ptr, AM_GOOD | AM_GREAT, nullptr, monrace.level)) {
            if (!this->check_quality(*item)) {
                continue;
            }

            (void)drop_near(*this->creature_ptr, *item, pos);
            break;
        }
    }
}

/*!
 * @brief ランダムクエスト報酬の品質をチェックする
 * @param item 生成された高級品への参照
 * @return 十分な品質か否か
 * @details 以下のものを弾く
 * 1. 呪われれた装備品
 * 2. 固定アーティファクト以外の矢弾
 * 3. 穴掘りエゴの装備品
 */
bool QuestCompletionChecker::check_quality(ItemEntity &item)
{
    auto is_good_reward = !item.is_cursed();
    is_good_reward &= !item.is_ammo() || (item.is_ammo() && item.is_fixed_artifact());
    is_good_reward &= item.ego_idx != EgoType::DIGGING;
    return is_good_reward;
}
