/*!
 * @file main-win-game-session.cpp
 * @brief 開始待ち、ゲームの開始、終了
 */

#include "main-win/main-win-game-session.h"
#include "core/game-play.h"
#include "io/files-util.h"
#include "main-win/main-win-game-start.h"
#include "main-win/main-win-startup-plan.h"
#include "system/player-type-definition.h"
#include "term/z-term.h"
#include "term/z-util.h"
#include <windows.h>

/*!
 * @brief ユーザーがゲーム開始を選ぶまでメッセージを処理する
 */
void GameSession::wait()
{
    // ユーザーがゲーム開始を選択するまで待つループ
    const auto &session = AngbandSession::get_instance();
    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
        if (StartupWait(session.game_in_progress(), session.movie_in_progress()).finished()) {
            break;
        }
    }
}

/*!
 * @brief ムービー、新規、選択したセーブファイルのどれかを始める
 */
void GameSession::play()
{
    term_flush();
    const auto start = GameStartSelection(AngbandSession::get_instance().movie_in_progress(), savefile.empty()).call();
    play_game(PlayerType::get_instance(), start.new_game, start.browsing_movie);
}

/*!
 * @brief 空のメッセージで終了する
 */
void GameSession::finish()
{
    quit("");
}
