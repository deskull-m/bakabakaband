/*!
 * @file main-win-state.cpp
 * @brief Windows版で main-win.cpp とほかの翻訳単位が共有する状態
 */

#include "main-win/main-win-state.h"

term_data data[MAX_TERM_DATA];
bg_mode current_bg_mode = bg_mode::BG_NONE;
std::filesystem::path wallpaper_path = "";
