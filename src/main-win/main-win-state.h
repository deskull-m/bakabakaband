#pragma once
/*!
 * @file main-win-state.h
 * @brief Windows版で main-win.cpp とほかの翻訳単位が共有する状態
 */

#include "main-win/main-win-bg.h"
#include "main-win/main-win-term.h"
#include "term/gameterm.h"
#include <filesystem>

extern term_data data[MAX_TERM_DATA]; //!< 各ターミナルの状態
extern bg_mode current_bg_mode; //!< 壁紙の表示方法
extern std::filesystem::path wallpaper_path; //!< 壁紙ファイル
