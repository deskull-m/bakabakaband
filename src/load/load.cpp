/*!
 * @brief セーブファイル読み込み処理 / Purpose: support for loading savefiles -BEN-
 * Copyright (c) 1997 Ben Harrison, James E. Wilson, Robert A. Koeneke
 *
 * This software may be copied and distributed for educational, research,
 * and not for profit purposes provided that this copyright and statement
 * are included in all such copies.  Other copyrights may also apply.
 */

#include "load/load.h"
#include "core/asking-player.h"
#include "game-option/birth-options.h"
#include "io/files-util.h"
#include "io/report.h"
#include "io/uid-checker.h"
#include "load/alliance-loader.h"
#include "load/death-spell-relocator.h"
#include "load/dummy-loader.h"
#include "load/dungeon-loader.h"
#include "load/extra-loader.h"
#include "load/info-loader.h"
#include "load/inventory-loader.h"
#include "load/item/item-loader-factory.h"
#include "load/load-util.h"
#include "load/load-zangband.h"
#include "load/lore-loader.h"
#include "load/old/item-loader-savefile50.h"
#include "load/old/load-v1-5-0.h"
#include "load/old/load-v1-7-0.h"
#include "load/option-loader.h"
#include "load/player-info-loader.h"
#include "load/quest-loader.h"
#include "load/store-loader.h"
#include "load/world-loader.h"
#include "player-base/player-class.h"
#include "player-info/class-info.h"
#include "player-info/race-info.h"
#include "player/player-personality.h"
#include "player/player-sex.h"
#include "player/race-info-table.h"
#include "system/angband-exceptions.h"
#include "system/angband-system.h"
#include "system/angband-version.h"
#include "system/dungeon/quest-definition.h"
#include "system/inner-game-data.h"
#include "system/player-type-definition.h"
#include "system/system-variables.h"
#include "util/angband-files.h"
#include "util/enum-converter.h"
#include "util/finalizer.h"
#include "view/display-messages.h"
#include "world/world-collapsion.h"
#include "world/world.h"
#include <fmt/format.h>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

/*!
 * @brief 変愚蛮怒 v2.1.3で追加された街とクエストについて読み込む
 * @param creature クリーチャーへの参照
 * @return エラーコード
 * @details 旧海底都市クエスト (クエストNo.18)は廃止済
 */
static errr load_town_quest(CreatureEntity &creature)
{
    auto load_town_result = load_town();
    if (load_town_result != 0) {
        return load_town_result;
    }

    auto [max_quests_load, max_rquests_load] = load_quest_info();
    analyze_quests(creature, max_quests_load, max_rquests_load);

    load_wilderness_info(creature);
    return analyze_wilderness();
}

/*!
 * @brief 合計のプレイ時間をロードする
 */
static void rd_total_play_time()
{
    if (loading_savefile_version_is_older_than(4)) {
        return;
    }

    InnerGameData::get_instance().set_total_play_time(rd_u32b());
}

/*!
 * @brief 世界状況をロードする
 */
static void rd_world_info()
{
    if (loading_savefile_version_is_older_than(9)) {
        wc_ptr->collapse_degree = 0;
        return;
    }

    // 桁あふれで負になっていた値 (#9959) は 0 に直す
    wc_ptr->set_degree(static_cast<int32_t>(rd_u32b()));
}

/*!
 * @brief 勝利した職業フラグをロードする
 */
static void rd_winner_class()
{
    if (loading_savefile_version_is_older_than(4)) {
        return;
    }

    auto &igd = InnerGameData::get_instance();
    EnumClassFlagGroup<PlayerClassType> winner_classes{};
    rd_FlagGroup(winner_classes, rd_byte);
    igd.set_won_classes(winner_classes);
    EnumClassFlagGroup<PlayerClassType> retired_classes{};
    rd_FlagGroup(retired_classes, rd_byte);
    igd.set_retired_classes(retired_classes);
}

static void load_player_world(CreatureEntity &creature)
{
    rd_total_play_time();
    rd_world_info();
    rd_winner_class();
    rd_alliance_base_power();
    rd_base_info(creature);
    rd_player_info(creature);
    preserve_mode = rd_bool();
    AngbandSystem::get_instance().set_awaiting_report_score(rd_bool());
    rd_dummy2();
    rd_global_configurations(creature);
    rd_extra(creature);

    if (creature.get_energy_need() < -999) {
        creature.set_timewalking(true);
    }

    load_note(_("特別情報をロードしました", "Loaded extra information"));
}

static errr load_hp(CreatureEntity &creature)
{
    auto tmp16u = rd_u16b();
    if (tmp16u > PY_MAX_LEVEL) {
        load_note(fmt::format(_("ヒットポイント配列が大きすぎる({})！", "Too many ({}) hitpoint entries!"), tmp16u));
        return 25;
    }

    for (auto i = 0; i < tmp16u; i++) {
        creature.set_hp_table(i, rd_s16b());
    }

    return 0;
}

static void load_spells(CreatureEntity &creature)
{
    creature.set_spell_learned_flags(0, rd_u32b());
    creature.set_spell_learned_flags(1, rd_u32b());
    creature.set_spell_worked_flags(0, rd_u32b());
    creature.set_spell_worked_flags(1, rd_u32b());
    creature.set_spell_forgotten_flags(0, rd_u32b());
    creature.set_spell_forgotten_flags(1, rd_u32b());
    creature.set_learned_spells(rd_s16b());
    creature.set_add_spells(rd_s16b());
}

static errr verify_checksum()
{
    auto n_v_check = v_check;
    auto a = rd_u32b();
    if (a == n_v_check) {
        return 0;
    }

    load_note(_("チェックサムがおかしい", "Invalid checksum"));
    return 11;
}

static errr verify_encoded_checksum()
{
    auto n_x_check = x_check;
    auto a = rd_u32b();
    if (a == n_x_check) {
        return 0;
    }

    load_note(_("エンコードされたチェックサムがおかしい", "Invalid encoded checksum"));
    return 11;
}

/*!
 * @brief セーブファイル読み込み処理の実体 / Actually read the savefile
 * @return エラーコード
 */
static errr exe_reading_savefile(CreatureEntity &creature)
{
    rd_version_info();
    if (!loading_savefile_version_is_older_than(SAVEFILE_VERSION + 1)) {
        load_note(_("セーブデータのバージョンが新しすぎる", "Savefile version is too new"));
        return -1;
    }

    rd_dummy3();
    rd_system_info();
    load_lore();
    auto item_loader = ItemLoaderFactory::create_loader();
    item_loader->load_item();
    auto load_town_quest_result = load_town_quest(creature);
    if (load_town_quest_result != 0) {
        return load_town_quest_result;
    }

    load_note(_("クエスト情報をロードしました", "Loaded Quests"));
    item_loader->load_artifact();
    load_player_world(creature);
    auto load_hp_result = load_hp(creature);
    if (load_hp_result != 0) {
        return load_hp_result;
    }

    sp_ptr = &sex_info[creature.psex];
    creature.race = &race_info[enum2i(creature.prace)];
    cp_ptr = &class_info.at(creature.pclass);
    creature.pclass_ref = &class_info.at(creature.pclass);
    creature.personality = &personality_info[creature.ppersonality];

    auto short_pclass = enum2i(creature.pclass);
    mp_ptr = &class_magics_info[short_pclass];

    load_spells(creature);
    if (CreatureClass(creature).equals(PlayerClassType::MINDCRAFTER)) {
        creature.set_add_spells(0);
    }

    auto load_inventory_result = load_inventory(creature);
    if (load_inventory_result != 0) {
        return load_inventory_result;
    }

    if (loading_savefile_version_is_older_than(71)) {
        DeathSpellRelocator::relocate_player(creature);
    }

    load_store(creature);
    creature.set_pet_follow_distance(rd_s16b());
    creature.set_pet_extra_flags(rd_u16b());

    // セーブ側 (wr_savefile_new()) は生死に関わらずここで画面ダンプを NUL 終端文字列として書いている。
    // 以前は読まずに rd_dungeon() 冒頭の 1 バイト読み捨てで代用しており、空文字列 (= NUL 1 バイト) の時しか
    // 位置が合わなかった。死亡時 (WORLD_SCORE 版) に画面ダンプが記録された後で復活してセーブすると以降が
    // 丸ごとズレて落ち、死亡したキャラクタのセーブはチェックサム異常で読めなかった。
    restore_screen_dump(rd_string());

    auto restore_dungeon_result = restore_dungeon(creature);
    if (restore_dungeon_result != 0) {
        return restore_dungeon_result;
    }

    auto checksum_result = verify_checksum();
    if (checksum_result != 0) {
        return checksum_result;
    }

    return verify_encoded_checksum();
}

/*!
 * @brief セーブファイル読み込み処理 (UIDチェック等含む) / Reading the savefile (including UID check)
 * @param creature クリーチャーへの参照
 * @return エラーコード
 */
static errr rd_savefile(CreatureEntity &creature)
{
    safe_setuid_grab();
    auto ifs = open_ifstream(savefile, std::ios::binary);
    safe_setuid_drop();
    if (!ifs) {
        return -1;
    }

    loading_savefile = &ifs;
    const auto finalizer = util::make_finalizer([] { loading_savefile = nullptr; });
    try {
        auto err = exe_reading_savefile(creature);
        if (ifs.bad()) {
            err = -1;
        }

        return err;
    } catch (SaveDataNotSupportedException const &e) {
        msg_print(e.what());
        return 1;
    }
}

/*!
 * @brief 死亡した、または互換性のないセーブデータを読み込んだ時にやりなおさせる
 * @param creature クリーチャーへの参照
 * @param new_game 新しくゲームを始めさせるフラグ
 * @return 常にtrue (前後の処理上都合が良いため)
 */
static bool reset_save_data(CreatureEntity &creature, bool *new_game)
{
    *new_game = true;
    creature.is_dead_ = false;
    return true;
}

static bool on_read_save_data_not_supported(CreatureEntity &creature, bool *new_game)
{
    auto mes_not_play = _("このセーブデータの続きをプレイすることはできません。", "You can't play the rest of the game from this save data.");
    auto mes_check_restart = _("最初からプレイを始めますか？(モンスターの思い出は引き継がれます)", "Play from the beginning? (Monster recalls will be inherited.) ");
    msg_print(mes_not_play);
    msg_erase();
    if (!input_check(mes_check_restart)) {
        msg_print(_("ゲームを終了します。", "Exit the game."));
        msg_erase();
        return false;
    }

    AngbandSystem::get_instance().set_awaiting_report_score(false);
    return reset_save_data(creature, new_game);
}

/**
 * @brief セーブデータから引き継いでプレイできるかどうか調べる
 *
 * @param creature クリーチャーへの参照
 * @return 引き継ぎ可能ならtrue、そうでなければfalseを返す
 */
static bool can_takeover_savefile(CreatureEntity &creature)
{
    if (loading_savefile_version_is_older_than(8) && CreatureClass(creature).equals(PlayerClassType::SMITH)) {
        return false;
    }

    return true;
}

/*!
 * @brief セーブデータ読み込みのメインルーチン /
 * Attempt to Load a "savefile"
 * @param creature クリーチャーへの参照
 * @param new_game セーブデータの新規作成が必要か否か
 * @return セーブデータが読み込めればtrue
 */
bool load_savedata(CreatureEntity &creature, bool *new_game)
{
    auto what = "generic";
    AngbandWorld::get_instance().game_turn = 0;
    creature.is_dead_ = false;
    if (savefile.empty()) {
        return true;
    }

    const auto &savefile_str = savefile.string();
#ifndef WINDOWS
    if (access(savefile_str.data(), 0) < 0) {
        msg_print(_("セーブファイルがありません。", "Savefile does not exist."));
        msg_erase();
        *new_game = true;
        return true;
    }
#endif

    auto err = false;
    auto fd = -1;

    // バリアント名長1バイト+バージョン番号4バイト+セーブファイルエンコードキー1バイト == 6バイト.
    constexpr auto variant_length = static_cast<char>(VARIANT_NAME.length());
    constexpr auto version_length = variant_length + 6;
    char tmp_ver[version_length]{};
    if (!err) {
        fd = fd_open(savefile, O_RDONLY);
        if (fd < 0) {
            err = true;
        }

        if (err) {
            what = _("セーブファイルを開けません", "Cannot open savefile");
        }
    }

    if (!err) {
        if (fd_read(fd, tmp_ver, version_length)) {
            err = true;
        }

        if (err) {
            what = _("セーブファイルを読めません", "Cannot read savefile");
        }
    }

    if (err) {
        msg_print("{}: {}", what, savefile_str);
        msg_erase();
        return false;
    }

    if (!err) {
        // v0.0.X～v3.0.0 Alpha51までは、セーブデータの第1バイトがFAKE_MAJOR_VERというZangbandと互換性を取ったバージョン番号フィールドだった.
        // v3.0.0 Alpha52以降は、バリアント名の長さフィールドとして再定義した.
        // 10～13はその名残。変愚蛮怒から更にバリアントを切ったらこの評価は不要.
        auto &system = AngbandSystem::get_instance();
        auto tmp_major = tmp_ver[0];
        auto is_old_ver = (10 <= tmp_major) && (tmp_major <= 13);
        if (tmp_major == variant_length) {
            if (std::string_view(&tmp_ver[1], variant_length) != VARIANT_NAME) {
                THROW_EXCEPTION(std::runtime_error, _("セーブデータのバリアントは Bakabaka 以外です", "The variant of save data is other than Bakabaka!"));
            }

            system.savefile_key = tmp_ver[version_length - 1];
            (void)fd_close(fd);
        } else if (is_old_ver) {
            system.savefile_key = tmp_ver[3];
            (void)fd_close(fd);
        } else {
            (void)fd_close(fd);
            THROW_EXCEPTION(std::runtime_error, _("異常なバージョンが検出されました！", "Invalid version is detected!"));
        }
    }

    if (!err) {
        term_clear();
        auto ret_rd_savefile = rd_savefile(creature);
        // SAVEFILE_VERSION 47 以降は checksum エラー (11) をエラーとして扱う。
        // 46 以前は XOR 鎖バグで v_check が必ずズレていたため許容する互換処理。
        const auto ignore_checksum_error = loading_savefile_version_is_older_than(47);
        const auto is_fatal = [ignore_checksum_error](errr ret) {
            if (ret == 0) {
                return false;
            }
            if (ret == 11 && ignore_checksum_error) {
                return false;
            }
            return true;
        };
        if (is_fatal(ret_rd_savefile)) {
            err = true;
        }

        if (ret_rd_savefile < 0) {
            what = _("セーブファイルを解析出来ません。", "Cannot parse savefile");
        } else if (ret_rd_savefile > 0 && is_fatal(ret_rd_savefile)) {
            return on_read_save_data_not_supported(creature, new_game);
        }
    }

    auto &world = AngbandWorld::get_instance();
    if (!err) {
        if (!world.game_turn) {
            err = true;
        }

        if (err) {
            what = _("セーブファイルが壊れています", "Broken savefile");
        }
    }

    if (err) {
        auto &system = AngbandSystem::get_instance();
        constexpr auto fmt = _("エラー({})がバージョン {} 用セーブファイル読み込み中に発生。", "Error ({}) reading {} savefile.");
        msg_print(fmt, what, system.build_version_expression(VersionExpression::WITH_EXTRA));
        msg_erase();
        return false;
    }

    if (!can_takeover_savefile(creature)) {
        return on_read_save_data_not_supported(creature, new_game);
    }

    if (creature.is_dead() || wc_ptr->is_blown_away()) {
        return reset_save_data(creature, new_game);
    }

    world.character_loaded = true;
    auto tmp = counts_read(creature, 2);
    if (tmp > creature.get_count()) {
        creature.set_count(tmp);
    }

    const auto play_time = world.play_time.elapsed_sec();
    if (counts_read(creature, 0) > play_time || counts_read(creature, 1) == play_time) {
        creature.set_count(creature.get_count() + 1);
        counts_write(creature, 2, creature.get_count());
    }

    counts_write(creature, 1, play_time);
    return true;
}
