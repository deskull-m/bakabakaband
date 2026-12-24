/*!
 * @brief 既知のクエストを表示する
 * @date 2020/04/23
 * @author Hourier
 */

#include "knowledge/knowledge-quests.h"
#include "alliance/alliance.h"
#include "artifact/fixed-art-types.h"
#include "dungeon/quest.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "io-dump/dump-util.h"
#include "io/temp-file.h"
#include "locale/english.h"
#include "object-enchant/special-object-flags.h"
#include "system/artifact-type-definition.h"
#include "system/creature-entity.h"
#include "system/dungeon/dungeon-record.h"
#include "system/dungeon/quest-definition.h"
#include "system/enums/dungeon/dungeon-id.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "term/screen-processor.h"
#include "util/buffer-shaper.h"
#include "util/enum-converter.h"
#include "world/world.h"
#include <fmt/format.h>
#include <fmt/ostream.h>
#include <fmt/printf.h>
#include <numeric>
#include <ostream>

/*!
 * @brief Check on the status of an active quest
 * @param creature クリーチャーへの参照
 */
void do_cmd_checkquest(CreatureEntity &creature)
{
    screen_save();
    do_cmd_knowledge_quests(creature);
    screen_load();
}

/*!
 * @brief Print all active quests
 * @param creature クリーチャーへの参照
 * @param fff 出力先のストリーム
 * @todo PlayerTypeではなくQUEST_IDXを引数にすべきかもしれない
 */
static void do_cmd_knowledge_quests_current(CreatureEntity &creature, std::ostream &fff)
{
    const auto &quests = QuestList::get_instance();
    std::string rand_tmp_str;
    int rand_level = 100;
    int total = 0;

    fmt::println(fff, _("《遂行中のクエスト》", "< Current Quest >"));
    const auto &dungeon_records = DungeonRecords::get_instance();
    for (const auto &[quest_id, quest] : quests) {
        if (quest_id == QuestId::NONE) {
            continue;
        }

        auto is_print = quest.status == QuestStatusType::TAKEN;
        is_print |= (quest.status == QuestStatusType::STAGE_COMPLETED) && (quest.type == QuestKindType::TOWER);
        is_print |= quest.status == QuestStatusType::COMPLETED;
        if (!is_print) {
            continue;
        }

        populate_quest_text_lines(quest_id);
        if (quest.flags & QUEST_FLAG_SILENT) {
            continue;
        }

        total++;
        if (quest.type != QuestKindType::RANDOM) {
            std::string note;
            if (quest.status == QuestStatusType::TAKEN || quest.status == QuestStatusType::STAGE_COMPLETED) {
                switch (quest.type) {
                case QuestKindType::KILL_LEVEL: {
                    const auto &monrace = quest.get_bounty();
                    if (quest.max_num > 1) {
#ifdef JP
                        note = fmt::format(" - {} 体の{}を倒す。(あと {} 体)", quest.max_num, monrace.name, quest.max_num - quest.cur_num);
#else
                        const auto monster_name = pluralize(monrace.name);
                        note = fmt::format(" - kill {} {}, have killed {}.", quest.max_num, monster_name, quest.cur_num);
#endif
                    } else {
                        note = fmt::format(_(" - {}を倒す。", " - kill {}."), monrace.name);
                    }

                    break;
                }
                case QuestKindType::FIND_ARTIFACT: {
                    std::string item_name("");
                    if (quest.has_reward()) {
                        ItemEntity item(quest.get_reward_bi_id());
                        item.fa_id = quest.get_reward().value_or(FixedArtifactId::NONE);
                        item.ident.set(IdentificationFlag::STORE);
                        item_name = describe_flavor(creature, item, OD_NAME_ONLY);
                    }

                    note = fmt::format(_("\n   - {}を見つけ出す。", "\n   - Find {}."), item_name);
                    break;
                }
                case QuestKindType::FIND_EXIT:
                    note = _(" - 出口に到達する。", " - Reach exit.");
                    break;
                case QuestKindType::KILL_NUMBER:
#ifdef JP
                    note = fmt::format(" - {} 体のモンスターを倒す。(あと {} 体)", quest.max_num, quest.max_num - quest.cur_num);
#else
                    note = fmt::format(" - Kill {} monsters, have killed {}.", quest.max_num, quest.cur_num);
#endif
                    break;

                case QuestKindType::KILL_ALL:
                case QuestKindType::TOWER:
                    note = _(" - 全てのモンスターを倒す。", " - Kill all monsters.");
                    break;
                case QuestKindType::KILL_ANY_LEVEL: {
                    const auto it = alliance_list.find(quest.target_alliance);
                    const std::string alliance_name = (it != alliance_list.end()) ? it->second->name : std::string(_("謎の勢力", "an unknown faction"));
#ifdef JP
                    note = fmt::format(" - {}の構成員を {} 体倒す。(あと {} 体)", alliance_name, quest.max_num, quest.max_num - quest.cur_num);
#else
                    note = fmt::format(" - Kill {} members of {}, have killed {}.", quest.max_num, alliance_name, quest.cur_num);
#endif
                    break;
                }
                default:
                    break;
                }
            }

            fmt::println(fff, _("  {} (危険度:{}階相当){}", "  {} (Danger level: {}){}"), quest.name, (int)quest.level, note);
            if (quest.status == QuestStatusType::COMPLETED) {
                fff << _("    クエスト達成 - まだ報酬を受けとってない。\n", "    Quest Completed - Unrewarded\n");
                continue;
            }

            for (const auto &line : quest_text_lines) {
                fmt::println(fff, "    {}", line);
            }

            continue;
        }

        if (quest.level >= rand_level) {
            continue;
        }
        rand_level = quest.level;
        if (dungeon_records.get_record(DungeonId::ANGBAND).get_max_level() < rand_level) {
            continue;
        }

        const auto &monrace = quest.get_bounty();
        if (quest.max_num <= 1) {
            constexpr auto mes = _("  {} ({} 階) - {}を倒す。\n", "  {} (Dungeon level: {})\n  Kill {}.\n");
            rand_tmp_str = fmt::format(mes, quest.name, quest.level, monrace.name);
            continue;
        }

#ifdef JP
        rand_tmp_str = fmt::format("  {} ({} 階) - {} 体の{}を倒す。(あと {} 体)\n", quest.name, quest.level, quest.max_num, monrace.name, quest.max_num - quest.cur_num);
#else
        const auto monster_name = pluralize(monrace.name);
        rand_tmp_str = fmt::format("  {} (Dungeon level: {})\n  Kill {} {}, have killed {}.\n", quest.name, quest.level, quest.max_num, monster_name, quest.cur_num);
#endif
    }

    if (!rand_tmp_str.empty()) {
        fff << rand_tmp_str;
    }

    if (!total) {
        fmt::println(fff, _("  なし", "  Nothing."));
    }
}

static bool do_cmd_knowledge_quests_aux([[maybe_unused]] CreatureEntity &creature, std::ostream &fff, QuestId q_idx)
{
    const auto &quests = QuestList::get_instance();
    const auto &quest = quests.get_quest(q_idx);

    auto is_fixed_quest = QuestType::is_fixed(q_idx);
    if (is_fixed_quest) {
        if (quest.flags & QUEST_FLAG_SILENT) {
            return false;
        }
    }

    const auto playtime_str = fmt::format("{:02}:{:02}:{:02}", quest.comptime / (60 * 60), (quest.comptime / 60) % 60, quest.comptime % 60);
    auto fputs_name_remain = [&fff](const auto &name) {
        for (auto i = 1U; i < name.size(); ++i) {
            fmt::println(fff, "  {}", name[i]);
        }
    };

    // shape_buffer() は終端文字の分を除いた maxlen - 1 バイトごとに区切るので、名前の欄の幅 + 1 を渡す
    constexpr auto name_maxlen = 35 + 1;
    if (is_fixed_quest || !quest.get_bounty().is_valid()) {
        const auto name = shape_buffer(quest.name, name_maxlen);
        constexpr auto mes = _("  {:<35} (危険度:{:3}階相当) - レベル{:2} - {}\n", "  {:<35} (Danger  level: {:3}) - level {:2} - {}\n");
        fmt::print(fff, mes, name.front(), (int)quest.level, quest.complev, playtime_str);
        fputs_name_remain(name);
        return true;
    }

    const auto name = shape_buffer(quest.get_bounty().name, name_maxlen);
    if (quest.complev == 0) {
        constexpr auto mes = _("  {:<35} ({:3}階)            -   不戦勝 - {}\n", "  {:<35} (Dungeon level: {:3}) - Unearned - {}\n");
        fmt::print(fff, mes, name.front(), (int)quest.level, playtime_str);
        fputs_name_remain(name);
        return true;
    }

    constexpr auto mes = _("  {:<35} ({:3}階)            - レベル{:2} - {}\n", "  {:<35} (Dungeon level: {:3}) - level {:2} - {}\n");
    fmt::print(fff, mes, name.front(), (int)quest.level, quest.complev, playtime_str);
    fputs_name_remain(name);
    return true;
}

/*
 * Print all finished quests
 * @param creature クリーチャーへの参照
 * @param fff 出力先のストリーム
 * @param quest_ids 受注したことのあるクエスト群
 */
void do_cmd_knowledge_quests_completed(CreatureEntity &creature, std::ostream &fff, const std::vector<QuestId> &quest_ids)
{
    fmt::println(fff, _("《達成したクエスト》", "< Completed Quest >"));
    int16_t total = 0;
    for (const auto quest_id : quest_ids) {
        const auto &quests = QuestList::get_instance();
        const auto &quest = quests.get_quest(quest_id);
        if (quest.status == QuestStatusType::FINISHED && do_cmd_knowledge_quests_aux(creature, fff, quest_id)) {
            ++total;
        }
    }

    if (total == 0) {
        fmt::println(fff, _("  なし", "  Nothing."));
    }
}

/*
 * Print all failed quests
 * @param creature クリーチャーへの参照
 * @param fff 出力先のストリーム
 * @param quest_ids 受注したことのあるクエスト群
 */
void do_cmd_knowledge_quests_failed(CreatureEntity &creature, std::ostream &fff, const std::vector<QuestId> &quest_ids)
{
    fmt::println(fff, _("《失敗したクエスト》", "< Failed Quest >"));
    int16_t total = 0;
    for (const auto quest_id : quest_ids) {
        const auto &quests = QuestList::get_instance();
        const auto &quest = quests.get_quest(quest_id);
        if (((quest.status == QuestStatusType::FAILED_DONE) || (quest.status == QuestStatusType::FAILED)) && do_cmd_knowledge_quests_aux(creature, fff, quest_id)) {
            ++total;
        }
    }

    if (total == 0) {
        fmt::println(fff, _("  なし", "  Nothing."));
    }
}

/*!
 * @brief Print all random quests
 * @param fff 出力先のストリーム
 */
static void do_cmd_knowledge_quests_wiz_random(std::ostream &fff)
{
    fmt::println(fff, _("《残りのランダムクエスト》", "< Remaining Random Quest >"));
    const auto &quests = QuestList::get_instance();
    int16_t total = 0;
    for (const auto &[q_idx, quest] : quests) {
        if (quest.flags & QUEST_FLAG_SILENT) {
            continue;
        }

        if ((quest.type == QuestKindType::RANDOM) && (quest.status == QuestStatusType::TAKEN)) {
            total++;
            constexpr auto mes = _("  {} ({}階, {})\n", "  {} ({}, {})\n");
            fmt::print(fff, mes, quest.name, (int)quest.level, quest.get_bounty().name);
        }
    }

    if (total == 0) {
        fmt::println(fff, _("  なし", "  Nothing."));
    }
}

/*
 * Print quest status of all active quests
 * @param creature クリーチャーへの参照
 */
void do_cmd_knowledge_quests(CreatureEntity &creature)
{
    TempFile fff;
    const auto &quests = QuestList::get_instance();
    const auto quest_ids = quests.get_sorted_quest_ids();
    do_cmd_knowledge_quests_current(creature, fff);
    fff << '\n';
    do_cmd_knowledge_quests_completed(creature, fff, quest_ids);
    fff << '\n';
    do_cmd_knowledge_quests_failed(creature, fff, quest_ids);
    if (AngbandWorld::get_instance().wizard) {
        fff << '\n';
        do_cmd_knowledge_quests_wiz_random(fff);
    }

    show_temp_file(creature.name, fff, _("クエスト達成状況", "Quest status"));
}

/*!
 * @brief 死亡履歴を表示する
 * @param creature クリーチャーへの参照
 */
void do_cmd_knowledge_death_history(CreatureEntity &creature)
{
    TempFile fff;
    fff << fmt::sprintf(_("《死亡履歴》\n", "< Death History >\n"));

    if (creature.death_history.empty()) {
        fff << fmt::sprintf(_("まだ一度も死亡していない。\n", "You have never died.\n"));
    } else {
        int16_t total = 0;
        for (const auto &record : creature.death_history) {
            total++;

            // 死亡原因の名前を取得
            std::string cause_name = record.cause;

            // モンスターIDが有効な場合はモンスター名を追加
            if (MonraceList::is_valid(record.killer_monrace_id) && record.killer_monrace_id != MonraceId::PLAYER) {
                const auto &monrace = MonraceList::get_instance().get_monrace(record.killer_monrace_id);
                if (!cause_name.empty() && cause_name != monrace.name.string()) {
                    cause_name = fmt::format(_("{}({})", "{}({})"), cause_name, monrace.name);
                }
            }

            // 死亡日時と死因を表示
            constexpr auto mes = _("%3d. %d日目 %02d:%02d - レベル%2d - %s\n",
                "%3d. Day %d %02d:%02d - Level %2d - %s\n");
            fff << fmt::sprintf(mes, total, record.day, record.hour, record.min,
                record.player_level, cause_name.data());
        }

        fff << fmt::sprintf(_("\n合計死亡回数: %d\n", "\nTotal deaths: %d\n"), total);
    }

    show_temp_file(creature.name, fff, _("死亡履歴", "Death History"));
}
