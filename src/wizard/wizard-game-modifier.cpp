/*!
 * @brief ゲーム属性を変更するデバッグコマンド
 */

#include "wizard/wizard-game-modifier.h"
#include "alliance/alliance.h"
#include "core/asking-player.h"
#include "dungeon/quest.h"
#include "io/input-key-requester.h"
#include "player-info/self-info.h"
#include "system/building-type-definition.h"
#include "system/creature-entity.h"
#include "system/dungeon/quest-definition.h"
#include "system/enums/dungeon/dungeon-id.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-populations.h"
#include "system/system-variables.h"
#include "term/screen-processor.h"
#include "util/bit-flags-calculator.h"
#include "util/int-char-converter.h"
#include "view/display-messages.h"
#include "world/world.h"
#include <array>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

void wiz_enter_quest(CreatureEntity &creature);
void wiz_complete_quest(CreatureEntity &creature);
void wiz_create_alliance_subjugation_quest(CreatureEntity &creature);
void wiz_restore_monster_max_num(MonraceId r_idx);

/*!
 * @brief ゲーム設定コマンド一覧表
 */
constexpr auto wizard_game_modifier_menu_table = std::to_array({
    std::make_tuple('t', _("プレイ時間変更", "Modify played time")),
    std::make_tuple('q', _("現在のクエストを完了", "Complete current quest")),
    std::make_tuple('Q', _("クエストに突入", "Enter quest")),
    std::make_tuple('A', _("アライアンス討伐クエスト生成", "Create alliance subjugation quest")),
    std::make_tuple('u', _("ユニーク/ナズグルの生存数を復元", "Restore living info of unique/nazgul")),
    std::make_tuple('g', _("モンスター闘技場出場者更新", "Update gambling monster")),
});

/*!
 * @brief ゲーム設定コマンドの一覧を表示する
 */
static void display_wizard_game_modifier_menu()
{
    for (auto y = 1U; y <= wizard_game_modifier_menu_table.size(); y++) {
        term_erase(14, y, 64);
    }

    int r = 1;
    int c = 15;
    for (const auto &[symbol, desc] : wizard_game_modifier_menu_table) {
        std::stringstream ss;
        ss << symbol << ") " << desc;
        put_str(ss.str(), r++, c);
    }
}

/*!
 * @brief ゲーム設定コマンドの入力を受け付ける
 * @param creature クリーチャーへの参照
 */
void wizard_game_modifier(CreatureEntity &creature)
{
    screen_save();
    display_wizard_game_modifier_menu();

    const auto command = input_command("Player Command: ");
    const auto cmd = command.value_or(ESCAPE);
    screen_load();

    switch (cmd) {
    case ESCAPE:
    case ' ':
    case '\n':
    case '\r':
        break;
    case 'g': {
        auto &melee_arena = MeleeArena::get_instance();
        melee_arena.update_gladiators(creature);
        break;
    }
    case 'q':
        wiz_complete_quest(creature);
        break;
    case 'Q':
        wiz_enter_quest(creature);
        break;
    case 'A':
        wiz_create_alliance_subjugation_quest(creature);
        break;
    case 'u':
        wiz_restore_monster_max_num(i2enum<MonraceId>(command_arg));
        break;
    case 't':
        AngbandWorld::get_instance().set_gametime();
        break;
    }
}

/*!
 * @brief 指定したクエストに突入する
 * @param creature クリーチャーへの参照
 */
void wiz_enter_quest(CreatureEntity &creature)
{
    auto &quests = QuestList::get_instance();
    const auto quest_max = enum2i(quests.rbegin()->first);
    const auto quest_id = input_numerics("QuestID", 0, quest_max - 1, QuestId::NONE);
    if (!quest_id) {
        return;
    }

    creature.get_floor()->quest_number = *quest_id;
    // 旧 INIT_ASSIGN 相当: メタデータ確立と報酬解決 (Vault 等の報酬アーティファクト予約) を
    // status を TAKEN にする前 (UNTAKEN のうち) に行う。抜けると報酬セルが空のまま生成される。
    assign_json_quest_metadata(*quest_id);
    populate_quest_text_lines(*quest_id);
    auto &quest = quests.get_quest(*quest_id);
    quest.status = QuestStatusType::TAKEN;
    if (quest.dungeon == DungeonId::WILDERNESS) {
        exe_enter_quest(creature, *quest_id);
    }
}

/*!
 * @brief アライアンス討伐クエスト(KILL_ANY_LEVEL)を生成してランダムクエスト枠に割り当てる
 * @param creature クリーチャーへの参照
 * @details 標的アライアンスの構成員をどの階でも規定数倒すクエスト。倒すたびに
 * そのアライアンスの基本勢力指数が削られる。
 */
void wiz_create_alliance_subjugation_quest(CreatureEntity &creature)
{
    const auto max_alliance = enum2i(alliance_list.rbegin()->first);
    const auto alliance_id = input_numerics("AllianceID", 1, max_alliance, AllianceType::AMBER);
    if (!alliance_id) {
        return;
    }

    if (!alliance_list.contains(*alliance_id)) {
        msg_print(_("そのアライアンスは存在しません。", "No such alliance."));
        return;
    }

    const auto count = input_numerics("KillCount", 1, 100, 5);
    if (!count) {
        return;
    }

    auto &quests = QuestList::get_instance();
    tl::optional<QuestId> slot;
    for (const auto quest_id : RANDOM_QUEST_ID_RANGE) {
        if (quests.get_quest(quest_id).status != QuestStatusType::TAKEN) {
            slot = quest_id;
            break;
        }
    }

    if (!slot) {
        msg_print(_("空きのクエスト枠がありません。", "No free quest slot."));
        return;
    }

    auto &quest = quests.get_quest(*slot);
    quest.reset();
    quest.type = QuestKindType::KILL_ANY_LEVEL;
    quest.target_alliance = *alliance_id;
    quest.max_num = *count;
    quest.cur_num = 0;
    quest.level = creature.get_level();
    quest.status = QuestStatusType::TAKEN;
    quest.name = alliance_list.at(*alliance_id)->name;
    msg_print(_("アライアンス討伐クエストを生成しました。", "Created an alliance subjugation quest."));
}

/*!
 * @brief 指定したクエストを完了させる
 * @param creature クリーチャーへの参照
 */
void wiz_complete_quest(CreatureEntity &creature)
{
    const auto &floor = *creature.get_floor();
    if (!floor.is_in_quest()) {
        msg_print("No current quest");
        msg_erase();
        return;
    }

    const auto &quests = QuestList::get_instance();
    if (quests.get_quest(floor.quest_number).status == QuestStatusType::TAKEN) {
        complete_quest(creature, floor.quest_number);
    }
}

void wiz_restore_monster_max_num(MonraceId monrace_id)
{
    if (!MonraceList::is_valid(monrace_id)) {
        const auto restore_monrace_id = input_numerics("MonsterID", 1, MonraceList::get_instance().size() - 1, MonraceId::FILTHY_URCHIN);
        if (!restore_monrace_id.has_value()) {
            return;
        }

        monrace_id = *restore_monrace_id;
    }
    auto &monraces = MonraceList::get_instance();
    auto &monrace = monraces.get_monrace(monrace_id);
    tl::optional<int> max_num;
    if (monrace.kind_flags.has(MonsterKindType::UNIQUE)) {
        max_num = MAX_UNIQUE_NUM;
    } else if (monrace.population_flags.has(MonsterPopulationType::NAZGUL)) {
        max_num = MAX_NAZGUL_NUM;
    }

    auto &population = MonracePopulations::get_instance().get_population(monrace_id);
    if (population.get_max_number() == 0) {
        msg_print(_("出現数に制限がないモンスターです。", "This monster can appear any time."));
        msg_erase();
        return;
    }

    monrace.mob_num = population.get_max_number();

    std::stringstream ss;
    ss << monrace.name << _("の出現数を復元しました。", " can appear again now.");
    msg_print(ss.str());
    msg_erase();
}
