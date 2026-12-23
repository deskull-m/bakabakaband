#pragma once
/*!
 * @file main-win-menu.h
 * @brief Windows版のメニュー表示とメニューコマンド
 */

#include <windows.h>

class CreatureEntity;

void setup_menus();
void process_menus(CreatureEntity &creature, WORD wCmd);
