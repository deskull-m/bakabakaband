/*!
 * @brief モンスターの逃走に関する処理
 * @date 2020/03/08
 * @author Hourier
 */

#include "monster-floor/monster-runaway.h"
#include "core/disturbance.h"
#include "dungeon/quest-completion-checker.h"
#include "grid/grid.h"
#include "monster-floor/monster-remover.h"
#include "monster/monster-describer.h"
#include "monster/monster-info.h"
#include "monster/monster-processor-util.h"
#include "pet/pet-fall-off.h"
#include "system/angband-system.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/monrace/monrace-definition.h"
#include "target/projection-path-calculator.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include <fmt/format.h>

/*!
 * @brief MonsterMessages.jsonc において、発話ではなく行動のみが描写されているモンスターであるかを調べる
 * @param r_idx モンスター種族ID
 * @return 会話内容が行動のみのモンスターか否か
 */
static bool is_acting_monster(const MonraceId r_idx)
{
    auto is_acting_monster = r_idx == MonraceId::GRIP;
    is_acting_monster |= r_idx == MonraceId::WOLF;
    is_acting_monster |= r_idx == MonraceId::FANG;
    return is_acting_monster;
}

/*!
 * @brief HPが1/3未満になった友好的なユニークモンスターの逃走処理を行う
 * @param player プレイヤーへの参照
 * @param is_riding_mon 騎乗状態ならばTRUE
 * @param m_ptr モンスターへの参照ポインタ
 * @param m_name モンスター名称
 */
static void escape_monster(CreatureEntity &player, turn_flags *turn_flags_ptr, const CreatureEntity &monster, concptr m_name)
{
    if (turn_flags_ptr->is_riding_mon) {
        msg_print(_("{}はあなたの束縛から脱出した。", "{} succeeded to escape from your restriction!"), str_upcase_first(m_name));
        if (process_fall_off_horse(player, -1, false)) {
            msg_print(_("地面に落とされた。", "You have fallen from the pet you were riding."));
        }
    }

    if (turn_flags_ptr->see_m) {
        static constexpr auto flags = {
            MonsterSpeakType::SPEAK_ALL,
            MonsterSpeakType::SPEAK_BATTLE,
            MonsterSpeakType::SPEAK_FEAR,
        };

        auto speak = monster.get_monrace().speak_flags.has_any_of(flags);
        speak &= !is_acting_monster(monster.get_r_idx());
        const auto &floor = *player.get_floor();
        const auto p_pos = player.get_position();
        const auto m_pos = monster.get_position();
        speak &= player.get_floor()->has_los_at(m_pos);
        speak &= projectable(floor, m_pos, p_pos);
        if (speak) {
            msg_print(_("{}「ピンチだ！退却させてもらう！」", "{} says 'It is the pinch! I will retreat'."), str_upcase_first(m_name));
        }

        msg_print(_("{}がテレポート・レベルの巻物を読んだ。", "{} reads a scroll of teleport level."), str_upcase_first(m_name));
        msg_print(_("{}が消え去った。", "{} disappears."), str_upcase_first(m_name));
    }

    if (turn_flags_ptr->is_riding_mon && process_fall_off_horse(player, -1, false)) {
        msg_print(_("地面に落とされた。", "You have fallen from the pet you were riding."));
    }
}

/*!
 * @brief ペットや友好的なモンスターがフロアから逃げる処理を行う
 * @param creature クリーチャーへの参照
 * @param m_idx モンスターID
 * @param is_riding_mon 騎乗状態ならばTRUE
 * @param see_m モンスターが視界内にいたらTRUE
 * @return モンスターがフロアから消えたらTRUE
 */
bool runaway_monster(CreatureEntity &creature, turn_flags *turn_flags_ptr, MONSTER_IDX m_idx)
{
    const auto &monster = creature.get_floor()->get_monster(m_idx);
    const auto &monrace = monster.get_monrace();
    bool can_runaway = monster.is_pet() || monster.is_friendly();
    can_runaway &= (monrace.kind_flags.has(MonsterKindType::UNIQUE)) || (monrace.population_flags.has(MonsterPopulationType::NAZGUL));
    can_runaway &= !AngbandSystem::get_instance().is_phase_out();
    if (!can_runaway) {
        return false;
    }

    if (monster.hp >= monster.maxhp / 3) {
        /* Reset the counter */
        if (turn_flags_ptr->is_riding_mon) {
            creature.set_riding_pinch(0);
        }

        return false;
    }

    const auto m_name = monster_desc(creature, monster, 0);
    if (turn_flags_ptr->is_riding_mon && creature.get_riding_pinch() < 2) {
        msg_print(_("{}は傷の痛さの余りあなたの束縛から逃れようとしている。", "{} seems to be in so much pain and tries to escape from your restriction."), str_upcase_first(m_name));
        creature.set_riding_pinch(creature.get_riding_pinch() + 1);
        disturb(creature, true, true);
        return false;
    }

    escape_monster(creature, turn_flags_ptr, monster, m_name.data());
    QuestCompletionChecker(creature, monster).complete();
    delete_monster_idx(creature, m_idx);
    return true;
}
