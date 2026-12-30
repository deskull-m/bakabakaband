/*!
 * @brief ゲームプレイのメインルーチン
 * @details
 * Copyright (c) 1989 James E. Wilson, Robert A. Koeneke
 * This software may be copied and distributed for educational, research, and
 * not for profit purposes provided that this copyright and statement are
 * included in all such copies.
 * 2013 Deskull rearranged comment for Doxygen.
 */

#include "core/game-play.h"
#include "autopick/autopick-pref-processor.h"
#include "birth/character-builder.h"
#include "birth/inventory-initializer.h"
#include "cmd-io/cmd-gameoption.h"
#include "core/asking-player.h"
#include "core/disturbance.h"
#include "core/game-closer.h"
#include "core/player-processor.h"
#include "core/score-util.h"
#include "core/scores.h"
#include "core/speed-table.h"
#include "core/stuff-handler.h"
#include "core/visuals-reseter.h"
#include "core/window-redrawer.h"
#include "definitions-reader/town-map-loader.h"
#include "definitions-reader/wilderness-reader.h"
#include "dungeon/dungeon-processor.h"
#include "dungeon/quest.h"
#include "flavor/object-flavor.h"
#include "floor/fixed-map-generator.h"
#include "floor/floor-changer.h"
#include "floor/floor-leaver.h"
#include "floor/floor-mode-changer.h"
#include "floor/floor-save.h"
#include "floor/floor-util.h"
#include "floor/geometry.h"
#include "game-option/cheat-options.h"
#include "game-option/input-options.h"
#include "game-option/play-record-options.h"
#include "game-option/runtime-arguments.h"
#include "io/files-util.h"
#include "io/input-context.h"
#include "io/input-key-acceptor.h"
#include "io/input-key-processor.h"
#include "io/input-key-requester.h"
#include "io/read-pref-file.h"
#include "io/record-play-movie.h"
#include "io/screen-util.h"
#include "io/signal-handlers.h"
#include "io/write-diary.h"
#include "load/load.h"
#include "load/quest-loader.h"
#include "main/sound-of-music.h"
#include "market/arena-entry.h"
#include "market/bounty.h"
#include "market/building-initializer.h"
#include "monster-floor/monster-generator.h"
#include "monster-floor/monster-remover.h"
#include "monster-floor/place-monster-types.h"
#include "monster/monster-util.h"
#include "player-base/player-class.h"
#include "player-base/player-race.h"
#include "player-info/class-info.h"
#include "player-info/race-types.h"
#include "player/player-personality-types.h"
#include "player/player-skill.h"
#include "player/player-status.h"
#include "player/process-name.h"
#include "racial/racial-android.h"
#include "save/save.h"
#include "spell/spells-status.h"
#include "status/buff-setter.h"
#include "store/home.h"
#include "store/store-util.h"
#include "store/store.h"
#include "sv-definition/sv-weapon-types.h"
#include "system/angband-system.h"
#include "system/angband-version.h"
#include "system/baseitem/baseitem-service.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/dungeon/quest-definition.h"
#include "system/dungeon/quest-fixed-map.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/gamevalue.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/system-variables.h"
#include "target/target-checker.h"
#include "term/gameterm.h"
#include "term/screen-processor.h"
#include "term/z-rand.h"
#include "util/angband-files.h"
#include "view/display-messages.h"
#include "view/display-player.h"
#include "window/main-window-util.h"
#include "wizard/wizard-special-process.h"
#include "world/world-collapsion.h"
#include "world/world.h"
#include <ctime>
#include <fmt/format.h>
#include <ranges>

static void restore_windows(CreatureEntity &creature)
{
    creature.set_hack_mutation(false);
    AngbandWorld::get_instance().character_icky_depth = 1;
    term_activate(angband_terms[0]);
    if (angband_terms[0] != nullptr) {
        angband_terms[0]->install_resize(0, true);
    }
    for (const auto &[index, term] : std::views::zip(std::views::iota(1), angband_terms | std::views::drop(1))) {
        if (term != nullptr) {
            term->install_resize(index, false);
        }
    }

    term_set_cursor(false);
}

static void send_waiting_record(CreatureEntity &creature)
{
    auto &system = AngbandSystem::get_instance();
    if (!system.is_awaiting_report_status()) {
        return;
    }

    if (!input_check_strict(creature, _("待機していたスコア登録を今行ないますか？", "Do you register score now? "), UserCheck::NO_HISTORY)) {
        quit("");
    }

    DeferredUpdateRequests::get_instance().request_player_status_recalculation();
    update_creature(creature);
    creature.is_dead_ = true;
    auto &world = AngbandWorld::get_instance();
    world.play_time.pause();
    signals_ignore_tstp();
    world.character_icky_depth = 1;
    /* 町名消失バグ対策(#38205)のためここで世界マップ情報を読み出す */
    (void)apply_wilderness_definition();
    bool success = send_world_score(creature, true);
    if (!success && !input_check_strict(creature, _("スコア登録を諦めますか？", "Do you give up score registration? "), UserCheck::NO_HISTORY)) {
        constexpr auto prompt = _("引き続き待機します。", "standing by for future registration...");
        prt(prompt, 0, 0);
        (void)input_key_with_context(InputKind::ANY_KEY, prompt);
    } else {
        system.set_awaiting_report_score(false);
        top_twenty(creature);
        if (!save_player(creature, SaveType::CLOSE_GAME)) {
            msg_print(_("セーブ失敗！", "death save failed!"));
        }
    }

    signals_handle_tstp();
    quit("");
}

static void init_random_seed(CreatureEntity &creature, bool new_game)
{
    auto &world = AngbandWorld::get_instance();
    auto init_game_rng = false;
    if (!world.character_loaded) {
        new_game = true;
        world.character_dungeon = false;
        init_game_rng = true;
        init_saved_floors(false);
    } else if (new_game) {
        init_saved_floors(true);
    }

    if (!new_game) {
        process_player_name(creature);
    }

    // 既存のセーブデータから新規ゲームを始める場合、乱数生成器の状態はセーブデータのものが
    // 読み込まれている。固定シードを指定した時はこれを上書きしないと再現性が得られない
    if (init_game_rng || (new_game && arg_fixed_seed)) {
        Rand_state_init(arg_fixed_seed);
    }

    // ゲームの進行に影響しない乱数生成器はセーブデータに記録されないため、固定シードを指定した時は
    // 既存のセーブデータを読み込んだ場合も初期化する。タイトル画面での乱数の消費に左右されないよう、ゲームの開始時に行う
    if (arg_fixed_seed) {
        Rand_external_state_init(arg_fixed_seed);
    }
}

static void init_world_floor_info(CreatureEntity &creature, std::optional<QuestId> initial_quest_id = std::nullopt)
{
    AngbandWorld::get_instance().character_dungeon = false;
    wc_ptr->collapse_degree = 0;
    auto &floor = *creature.get_floor();
    floor.reset_dungeon_index();
    floor.dun_level = 0;
    floor.quest_number = QuestId::NONE;
    floor.inside_arena = false;
    AngbandSystem::get_instance().set_phase_out(false);

    // 死んだキャラクターなどのセーブを読み込んでから新しく始めるときに、そのセーブのコマンドの繰り返しを持ち越さない
    command_cmd = 0;
    command_arg = 0;
    command_rep = 0;
    command_dir = Direction::none();

    write_level = true;
    auto &system = AngbandSystem::get_instance();
    system.set_seed_flavor(randint0(0x10000000));
    system.set_seed_town(randint0(0x10000000));
    player_birth(creature, initial_quest_id);
    counts_write(creature, 2, 0);
    creature.set_count(0);
    load = false;
    determine_bounty_uniques(creature);
    determine_daily_bounty(creature);
    wipe_o_list(floor);
}

/*!
 * @brief フロア情報をゲームロード時に復帰
 * @todo 3.0.Xで削除予定
 * 1.0.9 以前はセーブ前に creature.get_riding() = -1 としていたので、再設定が必要だった。
 * もう不要だが、以前のセーブファイルとの互換のために残しておく。
 */
static void restore_world_floor_info(CreatureEntity &creature)
{
    write_level = false;
    constexpr auto mes = _("                            ----ゲーム再開----", "                            --- Restarted Game ---");
    const auto &floor = *creature.get_floor();
    exe_write_diary(floor, DiaryKind::GAMESTART, 1, mes);

    if (creature.get_riding() != -1) {
        return;
    }

    creature.ride_monster(0);
    for (short i = floor.m_max; i > 0; i--) {
        const auto &monster = floor.get_monster(i);
        if (creature.is_located_at({ monster.y, monster.x })) {
            creature.ride_monster(i);
            break;
        }
    }
}

static void reset_world_info(CreatureEntity &creature)
{
    auto &world = AngbandWorld::get_instance();
    world.creating_savefile = false;
    creature.set_teleport_town(false);
    creature.set_sutemi(false);
    world.timewalk_m_idx = 0;
    creature.set_now_damaged(false);
    now_message = 0;
    record_item_name.clear();
}

static void generate_wilderness(CreatureEntity &creature)
{
    (void)apply_wilderness_definition();
    init_flags = INIT_ONLY_BUILDINGS;
    parse_fixed_map(creature, TOWN_DEFINITION_LIST, 0, 0, MAX_HGT, MAX_WID);
    select_floor_music(creature);
}

/*!
 * @brief 読み込んだ階が使えないときに作り直す
 * @param creature クリーチャーへの参照
 * @param is_panic_save パニックセーブを読み込んだか
 */
static void change_floor_if_error(CreatureEntity &creature, bool is_panic_save)
{
    if (!AngbandWorld::get_instance().character_dungeon) {
        change_floor(creature);
    } else if (is_panic_save) {
        if (!creature.y || !creature.x) {
            msg_print(_("プレイヤーの位置がおかしい。フロアを再生成します。", "What a strange creature location, regenerate the dungeon floor."));
            change_floor(creature);
        }

        if (!creature.y || !creature.x) {
            creature.y = creature.x = 10;
        }
    }

    // パニックセーブは処理の途中のどこででも書かれ、セーブした休憩・釣り・コマンドの繰り返しが前の階でのものだったり、
    // 落ちた処理につながったりするので、続けずに止める
    if (is_panic_save) {
        disturb(creature, false, true);
        AngbandSystem::get_instance().set_panic_save(false);
    }
}

static void generate_world(CreatureEntity &creature, bool new_game)
{
    reset_world_info(creature);
    const auto &floor = *creature.get_floor();

    // 表示する範囲を決め直させる。セーブを読み込んで再開するときは、セーブした範囲を使う (古いセーブでは読み込みで負にしてある)。
    // パニックセーブは見回しなどで範囲をずらしている途中のことがあるので決め直させる
    const auto is_panic_save = AngbandSystem::get_instance().is_panic_save_executed();
    if (new_game || (panel_row_min < 0) || is_panic_save) {
        panel_row_min = floor.height;
        panel_col_min = floor.width;
    }

    BaseitemService::initialize_items_flavor();
    prt(_("お待ち下さい...", "Please wait..."), 0, 0);
    term_fresh();
    generate_wilderness(creature);
    change_floor_if_error(creature, is_panic_save);
    auto &world = AngbandWorld::get_instance();
    world.character_generated = true;
    world.character_icky_depth = 0;
    if (!new_game) {
        return;
    }

    const auto mes = fmt::format(_("{}に降り立った。", "arrived in {}."), map_name(creature));
    exe_write_diary(floor, DiaryKind::DESCRIPTION, 0, mes);
}

static void init_io(CreatureEntity &creature)
{
    term_request(TerminalRequest::REACT, 0);
    DeferredUpdateRequests::get_instance().fill_up_sub_flags();
    handle_stuff(creature);
    if (arg_force_original) {
        rogue_like_commands = false;
    }

    if (arg_force_roguelike) {
        rogue_like_commands = true;
    }
}

static void init_riding_pet(CreatureEntity &creature, bool new_game)
{
    CreatureClass pc(creature);
    if (!new_game || !pc.is_tamer()) {
        return;
    }

    const auto pet_id = pc.equals(PlayerClassType::CAVALRY) ? MonraceId::HORSE : MonraceId::YASE_HORSE;
    const auto &monrace = MonraceList::get_instance().get_monrace(pet_id);
    const auto m_idx = place_specific_monster(creature, creature.y, creature.x - 1, pet_id, (PM_FORCE_PET | PM_NO_KAGE));
    auto &monster = creature.get_floor()->get_monster(*m_idx);
    monster.speed = monrace.speed;
    monster.maxhp = monrace.hit_dice.floored_expected_value();
    monster.max_maxhp = monster.maxhp;
    monster.hp = monrace.hit_dice.floored_expected_value();
    monster.set_dealt_damage(0);
    monster.set_energy_need(ENERGY_NEED() + ENERGY_NEED());
}

static void decide_arena_death(CreatureEntity &creature)
{
    if (!creature.is_playing() || !creature.is_dead()) {
        return;
    }

    auto &world = AngbandWorld::get_instance();
    auto &floor = *creature.get_floor();
    if (!floor.inside_arena) {

        while (true) {
            char i;

            if (!input_check(_("復活せずに何もかも諦めますか? ", "Do you give up everything without resurrection?? "))) {
                cheat_death(creature, cheat_live);
                return;
            }

            /* Special Verification for suicide */
            prt(_("確認のため '@' を押して下さい。", "Please verify SUICIDE by typing the '@' sign: "), 0, 0);

            flush();
            i = inkey();
            prt("", 0, 0);
            if (i == '@') {
                break;
            }
        }
    }

    floor.inside_arena = false;
    auto &entries = ArenaEntryList::get_instance();
    if (entries.is_player_true_victor()) {
        entries.increment_entry();
    } else {
        entries.set_defeated_entry();
    }
    creature.set_playing(false);
    creature.is_dead_ = true;
    creature.set_leaving(true);

    world.set_arena(true);
    reset_arena_buffs(creature);
    FloorChangeModesStore::get_instace()->set({ FloorChangeMode::SAVE_FLOORS, FloorChangeMode::RANDOM_CONNECT });
    leave_floor(creature);
}

static void process_game_turn(CreatureEntity &creature)
{
    auto load_game = true;
    auto &floor = *creature.get_floor();
    auto &world = AngbandWorld::get_instance();
    world.play_time.unpause();
    while (true) {
        process_dungeon(creature, load_game);
        world.character_xtra = true;
        handle_stuff_with_inventory_arrangement(creature);
        world.character_xtra = false;
        health_track(creature, 0);
        floor.forget_lite();
        floor.forget_view();
        floor.forget_mon_lite();
        if (!creature.is_playing() && !creature.is_dead()) {
            break;
        }

        wipe_o_list(floor);
        if (!creature.is_dead()) {
            wipe_monsters_list(creature);
        }

        msg_erase();
        load_game = false;
        decide_arena_death(creature);
        if (creature.is_dead() || wc_ptr->is_blown_away()) {
            break;
        }
        change_floor(creature);
    }
}

/*!
 * @brief 1ゲームプレイの主要ルーチン / Actually play a game
 * @param creature クリーチャーへの参照
 * @param new_game 新規にゲームを始めたかどうか
 * @param browsing_movie ムービーモードか
 * @note
 * If the "new_game" parameter is true, then, after loading the
 * savefile, we will commit suicide, if necessary, to allow the
 * creature to start a new game.
 */
void play_game(CreatureEntity &creature, bool new_game, bool browsing_movie, std::optional<QuestId> initial_quest_id)
{
    if (browsing_movie) {
        reset_visuals(creature);
        browse_movie();
        return;
    }

    restore_windows(creature);
    if (!load_savedata(creature, &new_game)) {
        quit(_("セーブファイルが壊れています", "broken savefile"));
    }

    extract_option_vars();
    send_waiting_record(creature);
    AngbandWorld::get_instance().creating_savefile = new_game;
    init_random_seed(creature, new_game);
    if (new_game) {
        init_world_floor_info(creature, initial_quest_id);
    } else {
        restore_world_floor_info(creature);
    }

    // クエスト開始時は、マップサイズを事前に取得する
    auto &floor = *creature.get_floor();
    if (new_game && floor.is_in_quest()) {
        const auto fixed_map = QuestFixedMapList::get_instance().find(floor.quest_number);
        if (fixed_map) {
            get_quest_floor_size_from_json(creature, *fixed_map);
        }

        // サイズが取得できなかった場合はデフォルト値を設定
        if (floor.height == 0 || floor.width == 0) {
            floor.height = MAX_HGT;
            floor.width = MAX_WID;
        }
    }

    generate_world(creature, new_game);
    creature.set_playing(true);
    reset_visuals(creature);
    load_all_pref_files(creature);
    if (new_game) {
        player_outfit(creature);
    }

    init_io(creature);
    if (creature.hp < 0 && !cheat_immortal) {
        creature.is_dead_ = true;
    }

    if (CreatureRace(&creature).equals(PlayerRaceType::ANDROID)) {
        calc_android_exp(creature);
    }

    init_riding_pet(creature, new_game);
    if (!new_game) {
        // 読み込み中に知らせるとメッセージの履歴に残らないので、キャラクターの準備ができてから行う
        restore_winner_by_melko_quest(creature);
    }

    (void)combine_and_reorder_home(creature, StoreSaleType::HOME);
    (void)combine_and_reorder_home(creature, StoreSaleType::MUSEUM);
    select_floor_music(creature);
    process_game_turn(creature);
    close_game(creature);
    quit("");
}
