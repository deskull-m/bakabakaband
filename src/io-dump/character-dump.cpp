#include "io-dump/character-dump.h"
#include "artifact/fixed-art-types.h"
#include "avatar/avatar.h"
#include "definitions-reader/definition-hash-data.h"
#include "dungeon/quest.h"
#include "flavor/flavor-describer.h"
#include "game-option/birth-options.h"
#include "game-option/game-play-options.h"
#include "inventory/inventory-slot-types.h"
#include "io-dump/player-status-dump.h"
#include "io-dump/special-class-dump.h"
#include "io/mutations-dump.h"
#include "io/write-diary.h"
#include "knowledge/knowledge-alliance.h"
#include "knowledge/knowledge-incident.h"
#include "knowledge/knowledge-quests.h"
#include "market/arena-entry.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "monster/monster-info.h"
#include "monster/monster-status.h"
#include "monster/smart-learn-types.h"
#include "object/object-info.h"
#include "pet/pet-util.h"
#include "player-info/alignment.h"
#include "player/player-realm.h"
#include "player/player-status-flags.h"
#include "player/player-status-table.h"
#include "player/race-info-table.h"
#include "store/store-util.h"
#include "store/store.h"
#include "system/angband-system.h"
#include "system/building-type-definition.h"
#include "system/creature-entity.h"
#include "system/dungeon/quest-definition.h"
#include "system/floor/floor-info.h"
#include "system/floor/town-list.h"
#include "system/inner-game-data.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/services/dungeon-service.h"
#include "term/gameterm.h"
#include "util/buffer-shaper.h"
#include "util/enum-converter.h"
#include "util/int-char-converter.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "world/world.h"
#include <algorithm>
#include <fmt/format.h>
#include <numeric>
#include <ranges>
#include <string>

/*!
 * @brief プレイヤーのペット情報をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 */
static void dump_aux_pet(CreatureEntity &creature, FILE *fff)
{
    const auto &floor = *creature.get_floor();
    auto pet = false;
    auto pet_settings = false;
    for (auto i = floor.m_max - 1; i >= 1; i--) {
        const auto &monster = floor.get_monster(static_cast<MONSTER_IDX>(i));
        if (!monster.is_valid()) {
            continue;
        }

        if (!monster.is_pet()) {
            continue;
        }

        pet_settings = true;
        if (!monster.is_named() && !monster.is_riding()) {
            continue;
        }

        if (!pet) {
            fmt::println(fff, _("\n\n  [主なペット]\n", "\n\n  [Leading Pets]\n"));
            pet = true;
        }

        const auto pet_name = monster_desc(creature, monster, MD_ASSUME_VISIBLE | MD_INDEF_VISIBLE);
        fmt::println(fff, "{}", pet_name);
    }

    if (!pet_settings) {
        return;
    }

    fmt::println(fff, _("\n\n  [ペットへの命令]", "\n\n  [Command for Pets]"));

    fmt::print(fff, _("\n ドアを開ける:                       {}", "\n Pets open doors:                    {}"),
        creature.has_pet_extra_flag(PF_OPEN_DOORS) ? "ON" : "OFF");

    fmt::print(fff, _("\n アイテムを拾う:                     {}", "\n Pets pick up items:                 {}"),
        creature.has_pet_extra_flag(PF_PICKUP_ITEMS) ? "ON" : "OFF");

    fmt::print(fff, _("\n テレポート系魔法を使う:             {}", "\n Allow teleport:                     {}"),
        creature.has_pet_extra_flag(PF_TELEPORT) ? "ON" : "OFF");

    fmt::print(fff, _("\n 攻撃魔法を使う:                     {}", "\n Allow cast attack spell:            {}"),
        creature.has_pet_extra_flag(PF_ATTACK_SPELL) ? "ON" : "OFF");

    fmt::print(fff, _("\n 召喚魔法を使う:                     {}", "\n Allow cast summon spell:            {}"),
        creature.has_pet_extra_flag(PF_SUMMON_SPELL) ? "ON" : "OFF");

    fmt::print(fff, _("\n プレイヤーを巻き込む範囲魔法を使う: {}", "\n Allow involve creature in area spell: {}"),
        creature.has_pet_extra_flag(PF_BALL_SPELL) ? "ON" : "OFF");

    fmt::print(fff, "\n");
}

/*!
 * @brief クエスト情報をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 */
static void dump_aux_quest(CreatureEntity &creature, FILE *fff)
{
    fmt::println(fff, _("\n\n  [クエスト情報]", "\n\n  [Quest Information]"));
    const auto &quests = QuestList::get_instance();
    const auto quest_ids = quests.get_sorted_quest_ids();
    fmt::print(fff, "\n");
    do_cmd_knowledge_quests_completed(creature, fff, quest_ids);
    fmt::print(fff, "\n");
    do_cmd_knowledge_quests_failed(creature, fff, quest_ids);
    fmt::print(fff, "\n");
}

/*!
 * @brief 死の直前メッセージ並びに遺言をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 */
static void dump_aux_last_message(CreatureEntity &creature, FILE *fff)
{
    if (!creature.is_dead()) {
        return;
    }

    if (!AngbandWorld::get_instance().total_winner) {
        fmt::println(fff, _("\n  [死ぬ直前のメッセージ]\n", "\n  [Last Messages]\n"));
        constexpr auto msg_line_max = 30;
        constexpr auto msg_width = 80;
        std::vector<std::string> msg_lines;
        for (auto i = 0; i < message_num() && std::size(msg_lines) < msg_line_max; ++i) {
            const auto msg = message_str(i);
            auto lines = shape_buffer(*msg, msg_width);

            msg_lines.insert(msg_lines.end(),
                std::make_move_iterator(lines.rbegin()), std::make_move_iterator(lines.rend()));
        }

        std::reverse(msg_lines.begin(), msg_lines.end());
        for (const auto &line : msg_lines) {
            fmt::println(fff, "> {}", line);
        }

        fmt::print(fff, "\n");
        return;
    }

    if (creature.last_message.empty()) {
        return;
    }

    fmt::println(fff, _("\n  [*勝利*メッセージ]\n", "\n  [*Winning* Message]\n"));
    fmt::println(fff, "  {}\n", creature.last_message);
}

/*!
 * @brief 帰還場所情報をファイルにダンプする
 * @param fff ファイルポインタ
 */
static void dump_aux_recall(FILE *fff)
{
    fmt::println(fff, _("\n  [帰還場所 (訪問済み)]\n", "\n  [Recall Depth (Visited)]\n"));
    for (const auto &known_dungeon : DungeonService::build_known_dungeons(DungeonMessageFormat::DUMP, true)) {
        fmt::print(fff, "{}", known_dungeon);
    }
    fmt::println(fff, _("\n  [帰還場所 (解放済み・未訪問)]\n", "\n  [Recall Depth (Unlocked Only)]\n"));
    for (const auto &known_dungeon : DungeonService::build_known_dungeons(DungeonMessageFormat::DUMP, false)) {
        fmt::print(fff, "{}", known_dungeon);
    }
}

/*!
 * @brief オプション情報をファイルにダンプする
 * @param fff ファイルポインタ
 */
static void dump_aux_options(FILE *fff)
{
    fmt::println(fff, _("\n  [オプション設定]", "\n  [Option Settings]"));
    if (preserve_mode) {
        fmt::print(fff, _("\n 保存モード:         ON", "\n Preserve Mode:      ON"));
    } else {
        fmt::print(fff, _("\n 保存モード:         OFF", "\n Preserve Mode:      OFF"));
    }

    if (ironman_smallest_floor) {
        fmt::print(fff, _("\n 小さいダンジョン:   ALWAYS", "\n Small Levels:       ALWAYS"));
    } else if (always_small_floor) {
        fmt::print(fff, _("\n 小さいダンジョン:   ON", "\n Small Levels:       ON"));
    } else if (allow_smallest_floor) {
        fmt::print(fff, _("\n 小さいダンジョン:   ENABLED", "\n Small Levels:       ENABLED"));
    } else {
        fmt::print(fff, _("\n 小さいダンジョン:   OFF", "\n Small Levels:       OFF"));
    }

    if (always_large_floor) {
        fmt::print(fff, _("\n 大きいダンジョン:   ON", "\n Large Levels:       ON"));
    } else if (allow_largest_floor) {
        fmt::print(fff, _("\n 大きいダンジョン:   ENABLED", "\n Large Levels:       ENABLED"));
    } else {
        fmt::print(fff, _("\n 大きいダンジョン:   OFF", "\n Large Levels:       OFF"));
    }

    if (vanilla_town) {
        fmt::print(fff, _("\n 元祖の町のみ:       ON", "\n Vanilla Town:       ON"));
    } else if (lite_town) {
        fmt::print(fff, _("\n 小規模な町:         ON", "\n Lite Town:          ON"));
    }

    if (ironman_shops) {
        fmt::print(fff, _("\n 店なし:             ON", "\n No Shops:           ON"));
    }

    if (ironman_downward) {
        fmt::print(fff, _("\n 階段を上がれない:   ON", "\n Diving Only:        ON"));
    }

    if (ironman_rooms) {
        fmt::print(fff, _("\n 普通でない部屋:     ON", "\n Unusual Rooms:      ON"));
    }

    if (ironman_nightmare) {
        fmt::print(fff, _("\n 悪夢モード:         ON", "\n Nightmare Mode:     ON"));
    }

    if (ironman_force_arena_floor) {
        fmt::print(fff, _("\n アリーナ:           ALWAYS", "\n Arena Levels:       ALWAYS"));
    } else if (allow_arena_floor) {
        fmt::print(fff, _("\n アリーナ:           ENABLED", "\n Arena Levels:       ENABLED"));
    } else {
        fmt::print(fff, _("\n アリーナ:           OFF", "\n Arena Levels:       OFF"));
    }

    fmt::print(fff, "\n");
    if (InnerGameData::get_instance().is_no_score()) {
        fmt::println(fff, _("\n 何か不正なことをしてしまっています。", "\n You have done something illegal."));
    }

    fmt::print(fff, "\n");
}

/*!
 * @brief 闘技場の情報をファイルにダンプする
 * @param fff ファイルポインタ
 * @details 旧バージョン (v1.5.0.1より前)では何回戦で敗北したか記録していないので、便宜的に1回戦で敗北したことにする.
 */
static void dump_aux_arena(FILE *fff)
{
    if (lite_town || vanilla_town) {
        return;
    }

    const auto &entries = ArenaEntryList::get_instance();
    if (entries.get_defeated_entry() && !entries.is_player_true_victor()) {
        constexpr auto fmt = _("\n 闘技場: {0}で{1}の前に敗北", "\n Arena: Defeated by {1} in {0}");
        const auto &monrace = entries.get_monrace();
        const auto fight_number = entries.get_fight_number(false);
        fmt::println(fff, fmt, fight_number, monrace.name);
        fmt::print(fff, "\n");
        return;
    }

    const auto current_entry = entries.get_current_entry();
    if (current_entry > entries.get_true_max_entries()) {
        fmt::println(fff, _("\n 闘技場: 真のチャンピオン", "\n Arena: True Champion"));
        fmt::print(fff, "\n");
        return;
    }

    const auto max_entries = entries.get_max_entries();
    if (current_entry >= max_entries) {
        fmt::println(fff, _("\n 闘技場: チャンピオン", "\n Arena: Champion"));
        fmt::print(fff, "\n");
        return;
    }

#ifdef JP
    fmt::println(fff, "\n 闘技場: {:2}勝", current_entry);
#else
    fmt::println(fff, "\n Arena: {:2} {}", current_entry, (current_entry == 1) ? "Victory" : "Victories");
#endif
    fmt::print(fff, "\n");
}

/*!
 * @brief 撃破モンスターの情報をファイルにダンプする
 * @param fff ファイルポインタ
 */
static void dump_aux_monsters(FILE *fff)
{
    fmt::println(fff, _("\n  [倒したモンスター]\n", "\n  [Defeated Monsters]\n"));
    std::vector<MonraceId> monrace_ids;
    const auto &monraces = MonraceList::get_instance();
    auto norm_total = 0;
    for (const auto &[monrace_id, monrace] : monraces) {
        /* Ignore unused index */
        if (!monrace->is_valid()) {
            continue;
        }

        if (monrace->kind_flags.has(MonsterKindType::UNIQUE)) {
            if (monrace->is_dead_unique()) {
                norm_total++;

                /* Add a unique monster to the list */
                monrace_ids.push_back(monrace->idx);
            }

            continue;
        }

        if (monrace->r_pkills > 0) {
            norm_total += monrace->r_pkills;
        }
    }

    /* No monsters is defeated */
    if (norm_total < 1) {
        fmt::println(fff, _("まだ敵を倒していません。", "You have defeated no enemies yet."));
        return;
    }

    const int uniq_total = std::ssize(monrace_ids);
    /* Defeated more than one normal monsters */
    if (uniq_total == 0) {
#ifdef JP
        fmt::println(fff, "{}体の敵を倒しています。", norm_total);
#else
        fmt::println(fff, "You have defeated {} {}.", norm_total, norm_total == 1 ? "enemy" : "enemies");
#endif
        return;
    }

    /* Defeated more than one unique monsters */
#ifdef JP
    fmt::println(fff, "{}体のユニーク・モンスターを含む、合計{}体の敵を倒しています。", uniq_total, norm_total);
#else
    fmt::println(fff, "You have defeated {} {} including {} unique monster{} in total.", norm_total, norm_total == 1 ? "enemy" : "enemies", uniq_total, (uniq_total == 1 ? "" : "s"));
#endif

    std::ranges::stable_sort(monrace_ids, [&monraces](auto x, auto y) { return monraces.order(x, y); });
    std::ranges::reverse(monrace_ids);

    const auto id_to_monrace = [&monraces](auto id) -> const MonraceDefinition & { return monraces.get_monrace(id); };
    const auto top_display_num = std::min(uniq_total, 10);
    const auto top_monraces = monrace_ids | std::ranges::views::take(top_display_num) | std::ranges::views::transform(id_to_monrace);
    const auto max_defeat_time = std::ranges::max(top_monraces | std::ranges::views::transform(&MonraceDefinition::defeat_time));
    const auto max_hour_digits = count_digits(max_defeat_time / (60 * 60));

    fmt::println(fff, _("\n《上位{}体のユニーク・モンスター》", "\n< Unique monsters top {} >"), top_display_num);
    for (const auto &monrace : top_monraces) {
        const auto defeat_level = monrace.defeat_level;
        const auto defeat_time = monrace.defeat_time;
        std::string defeat_info;
        if ((defeat_level > 0) && (defeat_time > 0)) {
            const auto defeat_hour = defeat_time / (60 * 60);
            const auto defeat_minute = (defeat_time / 60) % 60;
            const auto defeat_second = defeat_time % 60;
            constexpr auto fmt = _(" - レベル{:2} - {:>{}}:{:02}:{:02}", " - level {:2} - {:>{}}:{:02}:{:02}");
            defeat_info = fmt::format(fmt, defeat_level, defeat_hour, max_hour_digits, defeat_minute, defeat_second);
        }

        // shape_buffer() は終端文字の分を除いた maxlen - 1 バイトごとに区切るので、名前の欄の幅 + 1 を渡す
        const auto names = shape_buffer(monrace.name, 40 + 1);
        fmt::println(fff, _("  {:<40} (レベル{:3}){}", "  {:<40} (level {:3}){}"), fmt::bytes(names.front()), monrace.level, defeat_info);
        for (const auto &name : names | std::ranges::views::drop(1)) {
            fmt::println(fff, "  {}", name);
        }
    }
}

/*!
 * @brief 元種族情報をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 */
static void dump_aux_race_history(CreatureEntity &creature, FILE *fff)
{
    if (!creature.get_old_race_flags1() && !creature.get_old_race_flags2()) {
        return;
    }

    const auto start_race = InnerGameData::get_instance().get_start_race();
    fmt::print(fff, _("\n\n あなたは{}として生まれた。", "\n\n You were born as {}."), race_info[enum2i(start_race)].title);
    for (auto i = 0; i < MAX_RACES; i++) {
        if (enum2i(start_race) == i) {
            continue;
        }
        if (i < 32) {
            if (!(creature.get_old_race_flags1() & 1UL << i)) {
                continue;
            }
        } else {
            if (!(creature.get_old_race_flags2() & 1UL << (i - 32))) {
                continue;
            }
        }

        fmt::print(fff, _("\n あなたはかつて{}だった。", "\n You were a {} before."), race_info[i].title);
    }

    fmt::print(fff, "\n");
}

/*!
 * @brief 元魔法領域情報をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 */
static void dump_aux_realm_history(CreatureEntity &creature, FILE *fff)
{
    if (creature.get_old_realm() == 0) {
        return;
    }

    fmt::print(fff, "\n");
    for (auto realm : MAGIC_REALM_RANGE) {
        if (!(creature.get_old_realm() & (1UL << (enum2i(realm) - 1)))) {
            continue;
        }
        fmt::print(fff, _("\n あなたはかつて{}魔法を使えた。", "\n You were able to use {} magic before."), PlayerRealm::get_name(realm));
    }

    fmt::print(fff, "\n");
}

/*!
 * @brief 徳の情報をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 */
static void dump_aux_virtues(CreatureEntity &creature, FILE *fff)
{
    fmt::println(fff, _("\n\n  [自分に関する情報]\n", "\n\n  [HP-rate & Max stat & Virtues]\n"));

#ifdef JP
    if (creature.has_knowledge(KNOW_HPRATE)) {
        fmt::println(fff, "現在の体力ランク : {}/100\n", creature.calc_life_rating());
    } else {
        fmt::println(fff, "現在の体力ランク : ???\n");
    }
    fmt::println(fff, "能力の最大値");
#else
    if (creature.has_knowledge(KNOW_HPRATE)) {
        fmt::println(fff, "Your current Life Rating is {}/100.\n", creature.calc_life_rating());
    } else {
        fmt::println(fff, "Your current Life Rating is ???.\n");
    }
    fmt::println(fff, "Limits of maximum stats");
#endif
    for (auto v_nr = 0; v_nr < A_MAX; v_nr++) {
        if ((creature.has_knowledge(KNOW_STAT)) || creature.get_stat_max(v_nr) == creature.get_stat_max_max(v_nr)) {
            fmt::println(fff, "{} 18/{}", stat_names[v_nr], creature.get_stat_max_max(v_nr) - 18);
        } else {
            fmt::println(fff, "{} ???", stat_names[v_nr]);
        }
    }

    std::string alg = PlayerAlignment(creature).get_alignment_description();
    fmt::println(fff, _("\n属性 : {}", "\nYour alignment : {}"), alg);
    fmt::print(fff, "\n");
    dump_virtues(creature, fff);
}

/*!
 * @brief 突然変異の情報をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 */
static void dump_aux_mutations(CreatureEntity &creature, FILE *fff)
{
    if (creature.get_mutations().any()) {
        fmt::println(fff, _("\n\n  [突然変異]\n", "\n\n  [Mutations]\n"));
        dump_mutations(creature, fff);
    }
}

/*!
 * @brief 各アライアンスに対する印象値の簡易一覧をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 * @details 整形は知識画面の簡易表示 (~ → 各アライアンスの簡易情報) と共通の
 * write_alliance_impression_summary() に委ねる。
 */
static void dump_aux_alliance_impression(CreatureEntity &creature, FILE *fff)
{
    fmt::println(fff, _("\n\n  [各アライアンスへの印象値]\n", "\n\n  [Alliance Impressions]\n"));
    write_alliance_impression_summary(creature, fff);
}

/*!
 * @brief これまでの出来事 (インシデント) をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 * @details 整形は知識画面 (~ → これまで行った行為) と共通の write_incident_report() に委ねる。
 * 何も記録が無いキャラクタでは見出しだけが残らないよう節ごと省略する。
 */
static void dump_aux_incident(CreatureEntity &creature, FILE *fff)
{
    if (creature.incident_tree.empty()) {
        return;
    }

    fmt::println(fff, _("\n\n  [これまでの出来事]\n", "\n\n  [Incidents]\n"));
    write_incident_report(creature, fff);
}

/*!
 * @brief 所持品の情報をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 */
static void dump_aux_equipment_inventory(CreatureEntity &creature, FILE *fff)
{
    if (creature.get_equip_cnt()) {
        fmt::println(fff, _("  [キャラクタの装備]\n", "  [Character Equipment]\n"));
        for (const auto i_idx : INVEN_WIELDING_SLOTS) {
            // 体構造的に存在しない部位は出力しない (アイテムが入っている場合は残す)
            if (!creature.should_display_equipment_slot(i_idx)) {
                continue;
            }

            auto item_name = describe_flavor(creature, *creature.inventory[i_idx], 0);
            auto is_two_handed = ((i_idx == INVEN_MAIN_HAND) && can_attack_with_sub_hand(creature));
            is_two_handed |= ((i_idx == INVEN_SUB_HAND) && can_attack_with_main_hand(creature));
            if (is_two_handed && creature.has_two_handed_weapons()) {
                item_name = _("(武器を両手持ち)", "(wielding with two-hands)");
            }

            fmt::println(fff, "{}) {}", index_to_label(i_idx), item_name);
        }

        fmt::println(fff, "\n");
    }

    fmt::println(fff, _("  [キャラクタの持ち物]\n", "  [Character Inventory]\n"));
    for (const auto i_idx : INVEN_PACK_SLOTS) {
        if (!creature.inventory[i_idx]->is_valid()) {
            break;
        }

        const auto item_name = describe_flavor(creature, *creature.inventory[i_idx], 0);
        fmt::println(fff, "{}) {}", index_to_label(i_idx), item_name);
    }

    fmt::println(fff, "\n");
}

/*!
 * @brief 我が家と博物館のオブジェクト情報をファイルにダンプする
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 */
static void dump_aux_home_museum(CreatureEntity &creature, FILE *fff)
{
    const auto &towns = TownList::get_instance();
    const auto &home = towns.get_home();
    if (home.stock_num) {
        fmt::println(fff, _("  [我が家のアイテム]", "  [Home Inventory]"));
        auto page = 1;
        for (auto i = 0; i < home.stock_num; i++) {
            if ((i % 12) == 0) {
                fmt::println(fff, _("\n ( {} ページ )", "\n ( page {} )"), page++);
            }

            const auto item_name = describe_flavor(creature, *home.stock[i], 0);
            fmt::println(fff, "{}) {}", I2A(i % 12), item_name);
        }

        fmt::println(fff, "\n");
    }

    const auto &museum = towns.get_museum();
    if (museum.stock_num == 0) {
        return;
    }

    fmt::println(fff, _("  [博物館のアイテム]", "  [Museum]"));
    auto page = 1;
    for (auto i = 0; i < museum.stock_num; i++) {
        if ((i % 12) == 0) {
            fmt::println(fff, _("\n ( {} ページ )", "\n ( page {} )"), page++);
        }

        const auto item_name = describe_flavor(creature, *museum.stock[i], 0);
        fmt::println(fff, "{}) {}", I2A(i % 12), item_name);
    }

    fmt::println(fff, "\n");
}

/*!
 * @brief ダンプ出力のメインルーチン
 * @param creature クリーチャーへの参照
 * @param fff ファイルポインタ
 * @details プレイヤーは装備・所持品・クエスト履歴等のフル情報を、
 * モンスターはステータス画面と突然変異情報のみを出力する。
 */
void make_character_dump(CreatureEntity &creature, FILE *fff)
{
    TermCenteredOffsetSetter tos(MAIN_TERM_MIN_COLS, tl::nullopt);

    constexpr auto fmt = _("  [{} キャラクタ情報]\n", "  [{} Character Dump]\n");
    fmt::println(fff, fmt, AngbandSystem::get_instance().build_version_expression(VersionExpression::FULL));

    dump_aux_player_status(creature, fff);

    // モンスターはプレイヤー固有のダンプ項目を持たないため、最低限のダンプのみ出力する
    if (!creature.is_player()) {
        dump_aux_mutations(creature, fff);
        const std::string checksum = DefinitionHashData::get_instance().get_check_sum().erase(48);
        fmt::println(fff, _("  [チェックサム: \"{}\"]\n", "  [Check Sum: \"{}\"]\n"), checksum);
        return;
    }

    dump_aux_last_message(creature, fff);
    dump_aux_options(fff);
    dump_aux_recall(fff);
    dump_aux_quest(creature, fff);
    dump_aux_arena(fff);
    dump_aux_monsters(fff);
    dump_aux_virtues(creature, fff);
    dump_aux_race_history(creature, fff);
    dump_aux_realm_history(creature, fff);
    dump_aux_class_special(creature, fff);
    dump_aux_mutations(creature, fff);
    dump_aux_pet(creature, fff);
    dump_aux_incident(creature, fff);
    dump_aux_alliance_impression(creature, fff);
    fputs("\n\n", fff);
    dump_aux_equipment_inventory(creature, fff);
    dump_aux_home_museum(creature, fff);

    // ダンプの幅をはみ出さないように48文字目以降を切り捨てる
    const std::string checksum = DefinitionHashData::get_instance().get_check_sum().erase(48);
    fmt::println(fff, _("  [チェックサム: \"{}\"]\n", "  [Check Sum: \"{}\"]\n"), checksum);
}
