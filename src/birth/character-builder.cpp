/*!
 * @file birth.c
 * @brief プレイヤーの作成を行う / Create a creature character
 * @date 2013/12/28
 * @author
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke\n
 *\n
 * This software may be copied and distributed for educational, research,\n
 * and not for profit purposes provided that this copyright and statement\n
 * are included in all such copies.  Other copyrights may also apply.\n
 * 2013 Deskull Doxygen向けのコメント整理\n
 */

#include "birth/character-builder.h"
#include "birth/birth-explanations-table.h"
#include "birth/birth-wizard.h"
#include "birth/game-play-initializer.h"
#include "birth/monster-birth.h"
#include "birth/quick-start.h"
#include "core/asking-player.h"
#include "core/window-redrawer.h"
#include "definitions-reader/town-map-loader.h"
#include "dungeon/quest.h"
#include "game-option/option-flags.h"
#include "io/input-key-acceptor.h"
#include "io/write-diary.h"
#include "main/music-definitions-table.h"
#include "main/sound-of-music.h"
#include "mind/mind-elementalist.h"
#include "monster-floor/monster-remover.h"
#include "player-base/player-class.h"
#include "player-base/player-race.h"
#include "player-info/class-info.h"
#include "player-info/race-types.h"
#include "player/patron.h"
#include "player/player-personality.h"
#include "player/player-realm.h"
#include "player/player-sex.h"
#include "player/race-info-table.h"
#include "store/store-owners.h"
#include "store/store.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/enums/dungeon/dungeon-id.h"
#include "system/floor/floor-info.h"
#include "system/floor/town-info.h"
#include "system/floor/town-list.h"
#include "system/floor/wilderness-grid.h"
#include "system/gamevalue.h"
#include "term/gameterm.h"
#include "term/screen-processor.h"
#include "util/enum-converter.h"
#include "view/display-messages.h"
#include "world/world.h"
#include <fmt/format.h>

/*!
 * @brief プレイヤーキャラの作成結果を日記に書く
 * @param creature クリーチャーへの参照
 */
static void write_birth_diary(CreatureEntity &creature)
{
    concptr indent = "                            ";

    message_add(" ");
    message_add("  ");
    message_add("====================");
    message_add(" ");
    message_add("  ");
    const auto &floor = *creature.get_floor();
    exe_write_diary(floor, DiaryKind::GAMESTART, 1, _("-------- 新規ゲーム開始 --------", "------- Started New Game -------"));
    exe_write_diary(floor, DiaryKind::DIALY, 0);
    const auto mes_sex = fmt::format(_("{}性別に{}を選択した。", "{}chose {} gender."), indent, sex_info[creature.psex].title);
    exe_write_diary(floor, DiaryKind::DESCRIPTION, 1, mes_sex);
    const auto mes_race = fmt::format(_("{}種族に{}を選択した。", "{}chose {} race."), indent, race_info[enum2i(creature.prace)].title);
    exe_write_diary(floor, DiaryKind::DESCRIPTION, 1, mes_race);
    const auto mes_class = fmt::format(_("{}職業に{}を選択した。", "{}chose {} class."), indent, class_info.at(creature.pclass).title);
    exe_write_diary(floor, DiaryKind::DESCRIPTION, 1, mes_class);
    PlayerRealm pr(creature);
    if (pr.realm1().is_available()) {
        const auto mes_realm2 = pr.realm2().is_available() ? fmt::format(_("と{}", " and {} realms"), pr.realm2().get_name()) : _("", " realm");
        const auto mes_realm = fmt::format(_("{}魔法の領域に{}{}を選択した。", "{}chose {}{}."), indent, pr.realm1().get_name(), mes_realm2);
        exe_write_diary(floor, DiaryKind::DESCRIPTION, 1, mes_realm);
    }

    if (creature.get_element_realm() != ElementRealmType::NONE) {
        const auto mes_element = fmt::format(_("{}元素系統に{}を選択した。", "{}chose {} system."), indent, get_element_title(creature.get_element_realm()));
        exe_write_diary(floor, DiaryKind::DESCRIPTION, 1, mes_element);
    }

    const auto mes_personality = fmt::format(_("{}性格に{}を選択した。", "{}chose {} personality."), indent, personality_info[creature.ppersonality].title);
    exe_write_diary(floor, DiaryKind::DESCRIPTION, 1, mes_personality);
    if (CreatureClass(creature).equals(PlayerClassType::CHAOS_WARRIOR)) {
        constexpr auto fmt_patron = _("{}守護神{}と契約を交わした。", "{}made a contract with patron {}.");
        const auto mes_patron = fmt::format(fmt_patron, indent, patron_list[creature.get_patron()].name);
        exe_write_diary(floor, DiaryKind::DESCRIPTION, 1, mes_patron);
    }
}

/*!
 * @brief ゲーム開始方式の選択肢
 */
enum class BirthMode {
    NORMAL, //!< 通常のキャラクター作成
    AS_MONSTER, //!< モンスターとしてゲーム開始
};

/*!
 * @brief ゲーム開始方式をプレイヤーに問い合わせる
 * @return 選択された開始方式
 */
static BirthMode ask_birth_mode()
{
    term_clear();
    put_str(_("ゲーム開始方式を選んでください。",
                "Choose how to start the game."),
        11, 2);
    put_str(_("a) 通常のキャラクター作成 (推奨)",
                "a) Normal character creation (recommended)"),
        13, 4);
    put_str(_("b) モンスターとしてゲーム開始 (実験的)",
                "b) Start as a monster (experimental)"),
        14, 4);
    while (true) {
        put_str(_("どちらを選びますか？ [a/b]", "Which? [a/b]"), 16, 10);
        const auto c = inkey();
        if (c == 'Q') {
            quit("");
        }
        if (c == 'a' || c == 'A') {
            return BirthMode::NORMAL;
        }
        if (c == 'b' || c == 'B') {
            return BirthMode::AS_MONSTER;
        }
    }
}

/*!
 * @brief チュートリアルから始めるかをプレイヤーに問い合わせる
 * @param creature クリーチャーへの参照
 * @return チュートリアルから始めるならtrue
 */
static bool ask_tutorial(CreatureEntity &creature)
{
    term_clear();
    put_str(_("基本的な操作を学べる訓練場から冒険を始めることができます。",
                "You can start your adventure in a training ground to learn the basics."),
        11, 2);
    put_str(_("移動はテンキーかカーソルキーです。訓練場の出口は街に通じています。",
                "Move with the numeric keypad or cursor keys. Its exit leads to the town."),
        12, 2);
    const auto is_tutorial = input_check_strict(creature, _("チュートリアルから始めますか？", "Start with the tutorial? "), UserCheck::NO_HISTORY);
    term_clear();
    return is_tutorial;
}

/*!
 * @brief プレイヤー作成処理のメインルーチン/ Create a new character.
 * @details
 * Note that we may be called with "junk" leftover in the various
 * fields, so we must be sure to clear them first.
 * @param creature クリーチャーへの参照
 * @param initial_quest_id ゲーム開始時に突入するクエストID（オプション）
 */
void player_birth(CreatureEntity &creature, std::optional<QuestId> initial_quest_id)
{

    TermCenteredOffsetSetter tcos(MAIN_TERM_MIN_COLS, MAIN_TERM_MIN_ROWS);

    AngbandWorld::get_instance().play_time.reset();
    wipe_monsters_list(creature);
    player_wipe_without_name(creature);
    if (!ask_quick_start(creature)) {
        play_music(TERM_XTRA_MUSIC_BASIC, MUSIC_BASIC_NEW_GAME);
        const auto mode = ask_birth_mode();
        if (mode == BirthMode::AS_MONSTER) {
            while (true) {
                if (player_birth_as_monster(creature)) {
                    break;
                }
                player_wipe_without_name(creature);
            }
        } else {
            while (true) {
                if (player_birth_wizard(creature)) {
                    break;
                }

                player_wipe_without_name(creature);
            }
        }
    }

    write_birth_diary(creature);
    for (size_t i = 1; i < TownList::get_instance().size(); i++) {
        for (auto sst : STORE_SALE_TYPE_LIST) {
            store_init(i, sst);
        }
    }

    WildernessGrids::get_instance().initialize_seeds();
    if (CreatureRace(&creature).equals(PlayerRaceType::BEASTMAN)) {
        creature.set_hack_mutation(true);
    } else {
        creature.set_hack_mutation(false);
    }

    if (g_window_flags[1].none()) {
        g_window_flags[1].set(SubWindowRedrawingFlag::MESSAGE);
    }

    if (g_window_flags[2].none()) {
        g_window_flags[2].set(SubWindowRedrawingFlag::INVENTORY);
    }

    if (!initial_quest_id && ask_tutorial(creature)) {
        initial_quest_id = QuestId::TUTORIAL;
    }

    // ゲーム開始時に特定のクエストに突入する処理
    if (initial_quest_id.has_value()) {
        auto &quests = QuestList::get_instance();
        auto &quest = quests.get_quest(*initial_quest_id);

        // クエストの初期化処理（ウィザードモードのwiz_enter_quest関数を参考）
        creature.get_floor()->quest_number = *initial_quest_id;
        assign_json_quest_metadata(*initial_quest_id);
        populate_quest_text_lines(*initial_quest_id);
        quest.status = QuestStatusType::TAKEN;

        // クエストに突入
        if (quest.dungeon == DungeonId::WILDERNESS) {
            exe_enter_quest(creature, *initial_quest_id);
        }
    }
}
