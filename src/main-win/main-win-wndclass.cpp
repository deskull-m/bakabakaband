/*!
 * @file main-win-wndclass.cpp
 * @date 2026/12/11
 * @author Hourier
 * @brief メインウィンドウとサブウィンドウのウィンドウクラス
 */

#include "main-win/main-win-wndclass.h"
#include "main-win/main-win-define.h"
#include "main-win/main-win-game-main.h"
#include "main-win/main-win-state.h"
#include "main-win/main-win-wndproc.h"
#include <cstdlib>

HICON hIcon;

/*!
 * @brief メインウィンドウとサブウィンドウのウィンドウクラスを登録する
 * @details メインのクラス名は APPLICATION_NAME、手続きは main_window_procedure。サブのクラス名は ANGBAND_WINDOW_CLASS、手続きは sub_window_procedure。
 * アイコンは APPLICATION_NAME から読み、hIcon に残す。どちらかを登録できなければ終了する。
 */
void register_wndclass()
{
    WNDCLASSW wc{};
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = main_window_procedure;
    wc.cbClsExtra = 0;
    wc.cbWndExtra = 4;
    wc.hInstance = AngbandProcess::get_instance().handle();
    wc.hIcon = hIcon = LoadIconW(AngbandProcess::get_instance().handle(), APPLICATION_NAME.data());
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = NULL;
    wc.lpszMenuName = APPLICATION_NAME.data();
    wc.lpszClassName = APPLICATION_NAME.data();

    if (!RegisterClassW(&wc)) {
        std::exit(1);
    }

    wc.lpfnWndProc = sub_window_procedure;
    wc.lpszMenuName = NULL;
    wc.lpszClassName = ANGBAND_WINDOW_CLASS.data();

    if (!RegisterClassW(&wc)) {
        std::exit(2);
    }
}
