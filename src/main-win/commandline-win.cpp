/*!
 * @file commandline-win.cpp
 * @brief Windows版固有実装(コマンドライン)。スポイラー出力もここから行う
 */

#include "main-win/commandline-win.h"
#include "game-option/runtime-arguments.h"
#include "main-win/main-win-init-stuff.h"
#include "main-win/main-win-utils.h"
#include "main/angband-initializer.h"
#include "system/player-type-definition.h"
#include "term/z-util.h"
#include "wizard/spoiler-util.h"
#include "wizard/wizard-spoiler.h"
#include <cstdio>
#include <fmt/format.h>
#include <iostream>
#include <string>
#include <string_view>
#include <windows.h>

// interface object
CommandLine command_line{};

namespace {
/*!
 * @brief プラットフォームに依存しない長いコマンドライン引数を解釈する
 * @param option コマンドライン引数
 * @return 実行時オプションとして解釈した場合TRUE
 * @details
 * オプションの綴りと値の解釈をUnix版と共有するため、ワイド文字列をマルチバイトへ変換して
 * parse_runtime_argument()に委譲する。値が不正な場合はその旨を通知して終了する。
 *
 * 本関数はコンソールもquit_aux/plog_auxも用意されていない起動直後に呼ばれるため、
 * 終了する前に自前でコンソールを確保する。これを怠るとquit()のメッセージが出力先を失い、
 * 何も表示されないまま終了してしまう。
 */
bool parse_runtime_option(const WCHAR *option)
{
    auto converted = to_multibyte(option);
    if (converted.c_str() == nullptr) {
        return false;
    }

    const std::string_view narrow_option(converted.c_str());
    if (!narrow_option.starts_with("--")) {
        return false;
    }

    switch (parse_runtime_argument(narrow_option.substr(2))) {
    case RuntimeArgumentResult::HANDLED:
        return true;
    case RuntimeArgumentResult::INVALID:
        attach_console();
        quit(fmt::format("Invalid value in '{}'", narrow_option));
        return true;
    case RuntimeArgumentResult::NOT_HANDLED:
        break;
    }

    return false;
}

/*!
 * @brief 全スポイラー出力を行う
 * @details スポイラー出力処理の成功、失敗に関わらずプロセスを終了する。
 */
void create_debug_spoiler()
{
    init_stuff();
    init_angband(PlayerType::get_instance(), true);

    // GUI アプリはコンソールを持たないことがあり、fmt::print() は書き込みに失敗すると例外を投げるので、std::fputs() で出力する
    switch (output_all_spoilers()) {
    case SpoilerOutputResultType::SUCCESSFUL:
        std::fputs("Successfully created a spoiler file.", stdout);
        break;
    case SpoilerOutputResultType::FILE_OPEN_FAILED:
        std::fputs("Cannot create spoiler file.", stderr);
        break;
    case SpoilerOutputResultType::FILE_CLOSE_FAILED:
        std::fputs("Cannot close spoiler file.", stderr);
        break;
    default:
        break;
    }

    quit("");
}
}

/*!
 * @brief デバッグ用のコンソールを作成する
 * @details
 * attach_console()が繋ぐ標準エラー出力に加えて、標準出力もコンソールへ繋ぐ。
 */
static void create_console()
{
    attach_console();
    FILE *stream = nullptr;
    freopen_s(&stream, "CONOUT$", "w+", stdout);
    std::cout << "Bakabakaband debug console" << std::endl;
}

void CommandLine::handle()
{
    int argc;
    auto *argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr) {
        // GUI アプリはコンソールを持たないことがあり、fmt::print() は書き込みに失敗すると例外を投げるので、std::fputs() で出力する
        std::fputs("CommandLineToArgvW failed.", stdout);
        quit("");
        return;
    }

    // 0番目の引数は実行ファイル名なので、1番目以降を解釈する.
    for (auto i = 1; i < argc; i++) {
        const std::wstring_view option(argv[i]);
        // 引数ダンプは診断用。--bot-json-output=- は標準出力をJSONLの排他的な出力先として使うため、標準エラーへ出す
        fwprintf(stderr, L"argv[%d] : %s\n", i, argv[i]);
        if (option == L"--debug-console") {
            create_console();
            continue;
        }

        if (option == L"--output-spoilers") {
            create_debug_spoiler();
            continue;
        }

        if (parse_runtime_option(argv[i])) {
            continue;
        }

        // "-"で始まらない最初のオプションをセーブファイル名とみなす
        if (!option.starts_with(L'-') && this->savefile_option.empty()) {
            this->savefile_option = to_multibyte(argv[i]).c_str();
        }
    }

    ::LocalFree(argv);
}

const std::string &CommandLine::get_savefile_option()
{
    return this->savefile_option;
}
