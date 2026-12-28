#include "load/quest-loader.h"
#include "alliance/alliance.h"
#include "artifact/fixed-art-types.h"
#include "load/load-util.h"
#include "load/load-zangband.h"
#include "load/savedata-old-flag-types.h"
#include "object-enchant/trg-types.h"
#include "system/angband-exceptions.h"
#include "system/artifact-type-definition.h"
#include "system/dungeon/quest-definition.h"
#include "system/floor/floor-info.h"
#include "system/floor/town-list.h"
#include "system/inner-game-data.h"
#include "system/monrace/monrace-definition.h"
#include "util/enum-converter.h"
#include "view/display-messages.h"
#include "world/world.h"
#include <fmt/format.h>

errr load_town(void)
{
    size_t max_towns_load = rd_u16b();
    if (max_towns_load <= TownList::get_instance().size()) {
        return 0;
    }

    load_note(fmt::format(_("町が多すぎる({})！", "Too many ({}) towns!"), max_towns_load));
    return 23;
}

std::tuple<uint16_t, byte> load_quest_info()
{
    auto max_quests_load = rd_u16b();
    byte max_rquests_load;
    max_rquests_load = rd_byte();

    return std::make_tuple(max_quests_load, max_rquests_load);
}

static void load_quest_completion(QuestType *q_ptr)
{
    q_ptr->status = i2enum<QuestStatusType>(rd_s16b());
    q_ptr->level = rd_s16b();
    q_ptr->complev = rd_byte();
    q_ptr->comptime = rd_u32b();
}

static void load_quest_details(CreatureEntity &creature, QuestType *q_ptr, const QuestId loading_quest_id)
{
    q_ptr->cur_num = rd_s16b();
    q_ptr->max_num = rd_s16b();
    q_ptr->type = i2enum<QuestKindType>(rd_s16b());

    q_ptr->r_idx = i2enum<MonraceId>(rd_s16b());
    if (loading_savefile_version_is_older_than(67)) {
        q_ptr->target_alliance = i2enum<AllianceType>(0);
    } else {
        q_ptr->target_alliance = i2enum<AllianceType>(rd_s32b());
    }
    // KILL_ANY_LEVEL (アライアンス討伐) のクエスト名は保存されないため、標的アライアンス名から復元する
    // (スロットの JSON 名「ランダムクエスト」のままだとクエスト一覧・達成日記に出てしまう)。
    if (q_ptr->type == QuestKindType::KILL_ANY_LEVEL) {
        const auto it = alliance_list.find(q_ptr->target_alliance);
        if (it != alliance_list.end()) {
            q_ptr->name = it->second->name;
        }
    }
    if ((q_ptr->type == QuestKindType::RANDOM) && !q_ptr->get_bounty().is_valid()) {
        auto &quests = QuestList::get_instance();
        determine_random_questor(creature, quests.get_quest(loading_quest_id));
    }

    q_ptr->reset_reward();
    const auto reward_fa_id = i2enum<FixedArtifactId>(rd_s16b());
    if (reward_fa_id != FixedArtifactId::NONE) {
        q_ptr->set_reward(reward_fa_id);
    }

    q_ptr->flags = rd_byte();
}

static bool is_loadable_quest(const QuestId q_idx, const byte max_rquests_load)
{
    const auto &quests = QuestList::get_instance();
    if (quests.contains(q_idx)) {
        return true;
    }

    auto status = i2enum<QuestStatusType>(rd_s16b());

    strip_bytes(7);

    auto is_quest_running = (status == QuestStatusType::TAKEN);
    is_quest_running |= (status == QuestStatusType::COMPLETED);
    is_quest_running |= ((enum2i(q_idx) >= MIN_RANDOM_QUEST) && (enum2i(q_idx) <= (MIN_RANDOM_QUEST + max_rquests_load)));
    if (!is_quest_running) {
        return false;
    }

    strip_bytes(2);
    strip_bytes(2);
    strip_bytes(2);
    strip_bytes(2);
    strip_bytes(2);
    strip_bytes(1);
    return false;
}

void analyze_quests(CreatureEntity &creature, const uint16_t max_quests_load, const byte max_rquests_load)
{
    for (auto i = 0; i < max_quests_load; i++) {
        QuestId quest_id;
        if (loading_savefile_version_is_older_than(17)) {
            quest_id = i2enum<QuestId>(i);
        } else {
            quest_id = i2enum<QuestId>(rd_s16b());
        }
        if (!is_loadable_quest(quest_id, max_rquests_load)) {
            continue;
        }

        auto &quests = QuestList::get_instance();
        auto &quest = quests.get_quest(quest_id);

        load_quest_completion(&quest);
        auto is_quest_running = (quest.status == QuestStatusType::TAKEN);
        is_quest_running |= (quest.status == QuestStatusType::COMPLETED);
        is_quest_running |= (enum2i(quest_id) >= MIN_RANDOM_QUEST) && (enum2i(quest_id) <= (MIN_RANDOM_QUEST + max_rquests_load));
        if (!is_quest_running) {
            continue;
        }

        load_quest_details(creature, &quest, quest_id);

        quest.dungeon = i2enum<DungeonId>(rd_byte());

        if (quest.status == QuestStatusType::TAKEN || quest.status == QuestStatusType::UNTAKEN) {
            auto &monrace = quest.get_bounty();
            if (monrace.kind_flags.has(MonsterKindType::UNIQUE)) {
                monrace.misc_flags.set(MonsterMiscType::QUESTOR);
            }
        }
    }
}

/*!
 * @brief メル子くんを倒したのに勝利者になっていないセーブデータかを調べる
 * @param status メル子くんのクエストの状態
 * @param is_winner 既に勝利者か否か
 * @return 勝利者にするべきか否か
 * @details 勝利者は死ぬと資格を失い、復活しても戻らない。それを取り戻させないよう、不具合を直す前の版 (69 未満) だけを対象にする.
 */
bool should_restore_winner(QuestStatusType status, bool is_winner)
{
    return loading_savefile_version_is_older_than(69) && !is_winner && (status == QuestStatusType::FINISHED);
}

/*!
 * @brief メル子くんを倒しても勝利者にならない不具合のあった版のセーブデータを、勝利者にする
 * @param creature クリーチャーへの参照
 */
void restore_winner_by_melko_quest(CreatureEntity &creature)
{
    auto &world = AngbandWorld::get_instance();
    if (!should_restore_winner(QuestList::get_instance().get_quest(QuestId::MELKO).status, world.total_winner > 0)) {
        return;
    }

    world.total_winner = true;
    InnerGameData::get_instance().add_winner_class(creature.pclass);
    msg_print(_("メル子くんを倒した功績が認められ、あなたは＊勝利者＊になった！", "Your victory over Melko has been recognized. You are a *WINNER*!"));
    msg_erase();
}
