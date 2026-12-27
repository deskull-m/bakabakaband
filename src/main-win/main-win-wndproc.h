#pragma once
/*!
 * @file main-win-wndproc.h
 * @brief Windows版のウィンドウ手続き
 */

#include "main-win/main-win-term.h"
#include "system/h-type.h"
#include <array>
#include <cstdint>

//! ウィンドウ生成中に、手続きへ渡すターミナル
extern term_data *my_td;

//! 特殊キーにする仮想キー
extern const std::array<uint8_t, 77> special_key_list;

//! 修飾キーがあってもマクロにしないキー。メニュー文字を含む
extern const std::array<uint8_t, 17> ignore_key_list;

//! マクロトリガーにするキー
extern bool special_key[256];

//! 修飾キーがあってもマクロにしないキー
extern bool ignore_key[256];

errr term_xtra_win_event(int v);
errr term_xtra_win_flush();
LRESULT PASCAL main_window_procedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
LRESULT PASCAL sub_window_procedure(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam);
