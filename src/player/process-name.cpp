#include "player/process-name.h"
#include "autopick/autopick-reader-writer.h"
#include "core/asking-player.h"
#include "game-option/birth-options.h"
#include "io/files-util.h"
#include "io/uid-checker.h"
#include "io/write-diary.h"
#include "locale/multibyte-char.h"
#include "player/player-personality.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "term/screen-processor.h"
#include "term/term-color-types.h"
#include "util/angband-files.h"
#include "util/finalizer.h"
#include "util/string-processor.h"
#include "view/display-player-misc-info.h"
#include "world/world.h"
#include <fmt/format.h>
#include <sstream>
#ifdef SAVEFILE_USE_UID
#include "main-unix/unix-user-ids.h"
#endif

/*!
 * @brief プレイヤーの名前をチェックして修正する
 * Process the creature name.
 * @param creature クリーチャーへの参照
 * @param sf セーブファイル名に合わせた修正を行うならばTRUE
 * @details
 * Extract a clean "base name".
 * Build the savefile name if needed.
 */
void process_player_name(CreatureEntity &creature, bool is_new_savefile)
{
    const auto &world = AngbandWorld::get_instance();
    const std::string old_player_base = world.character_generated ? creature.base_name : "";

    const auto name_c_str = creature.name.c_str();
    for (size_t i = 0; i < creature.name.length(); i++) {
        if (const auto mb_len = mb_char_byte_length(name_c_str[i]); mb_len > 1) {
            // 多バイト文字は丸ごと読み飛ばす
            i += mb_len - 1;
            continue;
        }

        if (iscntrl(static_cast<unsigned char>(name_c_str[i]))) {
            quit(fmt::format(_("'{}' という名前は不正なコントロールコードを含んでいます。", "The name '{}' contains control chars!"), creature.name));
        }
    }

    creature.base_name.clear();
    for (size_t i = 0; i < creature.name.length(); i++) {
#ifdef JP
        unsigned char c = name_c_str[i];
#else
        char c = name_c_str[i];
#endif

#ifdef JP
        if (const auto mb_len = mb_char_byte_length(static_cast<char>(c)); mb_len > 1) {
            // 多バイト文字は全バイトをまとめて写す
            if (creature.base_name.length() + mb_len >= 40 || i + mb_len - 1 >= creature.name.length()) {
                break;
            }

            for (size_t k = 0; k < mb_len; k++) {
                creature.base_name += name_c_str[i + k];
            }
            i += mb_len - 1;
        }
#ifdef SJIS
        else if (iskana(c))
            creature.base_name += c;
#endif
        else
#endif
            if (!strncmp(PATH_SEP, name_c_str + i, strlen(PATH_SEP))) {
            creature.base_name += '_';
            i += strlen(PATH_SEP);
        }
#if defined(WINDOWS)
        else if (angband_strchr("\"*,/:;<>?\\|", c))
            creature.base_name += '_';
#endif
        else if (isprint(c)) {
            creature.base_name += c;
        }
    }

    if (creature.base_name.empty()) {
        creature.base_name = "PLAYER";
    }

    auto is_modified = false;
    if (is_new_savefile && (savefile.empty() || !keep_savefile)) {
        std::stringstream ss;

#ifdef SAVEFILE_USE_UID
        ss << UnixUserIds::get_instance().get_user_id();
        ss << '.' << creature.base_name;
#else
        ss << creature.base_name;
#endif
        savefile = path_build(ANGBAND_DIR_SAVE, ss.str());
        is_modified = true;
    }

    if (is_modified || savefile_base.empty()) {
#ifdef SAVEFILE_USE_UID
        const auto savefile_str = savefile.filename().string();
        const auto split = str_split(savefile_str, '.');
        savefile_base = split[1];
#else
        savefile_base = savefile.filename();
#endif
    }

#if defined(JP) && defined(UTF8) && !defined(_WIN32)
    if (is_modified) {
        // 旧名のファイルを付け替える。キャラクターの作成で名前を入れたときにも付け替えるが、作成をやめても中身は失われず、
        // 旧版でも同じ名前なら同じファイルに書いていた。付け替えられずに旧名のセーブファイルを使うときも、
        // 日記などに使う savefile_base は内部の文字コードのままにするため、savefile_base を決めた後で付け替える。
        // セーブファイルのディレクトリは setgid で動くときにだけ書けることがあるので、権限を得てから付け替える
        safe_setuid_grab();
        const auto inherited_savefile = rename_legacy_named_file(savefile);
        safe_setuid_drop();

        // 旧名のセーブファイルを引き継いだときだけ、日記も付け替える。
        // セーブファイルと関係なく付け替えると、旧名の日記だけが残っている別のキャラクターの記録をつないでしまう。
        // 日記はユーザーディレクトリにあるので、権限は要らない。付け替えられなければ、新しい名前の日記に書く
        if (inherited_savefile) {
            savefile = *inherited_savefile;
            (void)rename_legacy_named_file(get_diary_path());
        }
    }
#endif

    if (world.character_generated && old_player_base != creature.base_name) {
        autopick_load_pref(creature, false);
    }
}

/*!
 * @brief プレイヤーの名前を変更する
 * @param creature クリーチャーへの参照
 * @details PlayerType::name は32バイトで定義されているが、
 * スコアファイル（lib/apex/scores.raw）に保存されているプレイヤー名が最大16バイト (ヌル文字含)となっている
 * このため最大値を16バイトに制限する
 */
void get_name(CreatureEntity &creature)
{
    const auto finalizer = util::make_finalizer([&creature]() {
        display_player_misc_info(creature);
        // 名前を表示するプレイヤーの情報のサブウィンドウも描き直す (店の中ではプレイヤーのターンごとの要求が来ない)
        DeferredUpdateRequests::get_instance().set_flag(SubWindowRedrawingFlag::PLAYER);
    });

    std::string initial_name = creature.name;
    const auto max_name_size = 40;
    constexpr auto prompt = _("キャラクターの名前を入力して下さい: ", "Enter a name for your character: ");
    const auto name = input_string(prompt, max_name_size, initial_name);
    if (name && !name->empty()) {
        creature.name = *name;
        return;
    }

    if (initial_name.empty()) {
        creature.name = "PLAYER";
    }
}

/*!
 * @brief 条件式の $PLAYER で使うプレイヤー名を作る
 * @param name プレイヤー名
 * @return 空白と括弧を「_」に置き換えた名前
 * @details 2バイト文字は、後半バイトが空白や括弧と同じ値でもそのまま残す。
 */
std::string make_player_name_for_expression(std::string_view name)
{
    std::string result;
    for (size_t i = 0; i < name.length();) {
#ifdef JP
        if (is_multibyte_char_at(name, i)) {
            result += name.substr(i, 2);
            i += 2;
            continue;
        }
#endif
        const auto c = name[i];
        result += (std::string_view(" []").find(c) != std::string_view::npos) ? '_' : c;
        ++i;
    }

    return result;
}
