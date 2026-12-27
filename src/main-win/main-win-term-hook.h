#pragma once
/*!
 * @file main-win-term-hook.h
 * @brief セル描画以外のターミナルフック
 */

#include "main-win/graphics-win.h"

struct term_data;

void refresh_color_table();
void change_graphics_mode(graphics_mode mode);
void term_data_link(term_data *td);
