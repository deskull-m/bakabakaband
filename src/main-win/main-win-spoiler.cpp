/*!
 * @file main-win-spoiler.cpp
 * @brief 全スポイラーを出力して終了する
 */

#include "main-win/main-win-spoiler.h"
#include "main-win/main-win-init-stuff.h"
#include "main/angband-initializer.h"
#include "system/player-type-definition.h"
#include "term/z-util.h"
#include "wizard/spoiler-util.h"
#include "wizard/wizard-spoiler.h"
#include <cstdio>

/*!
 * @brief 全スポイラー出力を行う
 * Create Spoiler files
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
