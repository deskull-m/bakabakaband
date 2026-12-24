#pragma once

#include "dungeon/quest.h"
#include "system/angband.h"
#include "system/creature-entity.h"
#include "util/point-2d.h"
#include <cstdint>
#include <tuple>

class ItemEntity;
class QuestType;
enum class QuestKindType : short;
enum class AllianceType : int;
class QuestCompletionChecker {
public:
    QuestCompletionChecker(CreatureEntity &creature, const CreatureEntity &monster, bool is_death = false);
    virtual ~QuestCompletionChecker() = default;

    void complete();

private:
    CreatureEntity *creature_ptr;
    const CreatureEntity *m_ptr;
    bool is_death; //!< 撃破による完了判定か (charm/テレポートレベル/逃走等は false)
    QuestId quest_idx;
    QuestType *q_ptr = nullptr;

    void set_quest_idx();
    std::tuple<bool, bool> switch_completion();
    void complete_kill_number();
    void complete_kill_all();
    std::tuple<bool, bool> complete_random();
    void complete_kill_any_level();
    void complete_tower();
    int count_all_hostile_monsters();
    Pos2D make_stairs(const bool create_stairs);
    void make_reward(const Pos2D pos);
    bool check_quality(ItemEntity &item);
};

//! 撃破がアライアンス討伐クエスト(KILL_ANY_LEVEL)の達成カウント対象かを返す
bool quest_counts_alliance_kill(QuestKindType type, AllianceType target, AllianceType killed);

//! アライアンスの基本勢力指数を撃破ぶん削った値を返す (下限 0)
int64_t reduce_alliance_power(int64_t base_power, int64_t subtracted);
