/*!
 * @file main-win-window-frame.cpp
 * @brief メインウィンドウの通常サイズ・最大化と、サブウィンドウを残すか
 */

#include "main-win/main-win-window-frame.h"

AngbandWindowFrame AngbandWindowFrame::instance;

/*!
 * @brief プロセスで唯一のウィンドウ枠の状態を返す
 * @return 通常サイズ・最大化・サブウィンドウを残すか
 */
AngbandWindowFrame &AngbandWindowFrame::get_instance()
{
    return instance;
}

/*!
 * @brief 最大化する前の列数と行数を返す
 * @return まだ覚えていなければ 0
 */
const POINT &AngbandWindowFrame::normal_size() const
{
    return this->normal_grid;
}

/*!
 * @brief 最大化する前の列数と行数を覚える
 * @param columns 列数
 * @param rows 行数
 */
void AngbandWindowFrame::remember_normal_size(const LONG columns, const LONG rows)
{
    this->normal_grid.x = columns;
    this->normal_grid.y = rows;
}

/*!
 * @brief 前回、メインウィンドウが最大化されていたかを返す
 * @return 最大化されていたなら true
 */
bool AngbandWindowFrame::was_maximized() const
{
    return this->maximized;
}

/*!
 * @brief 前回の最大化を覚える
 * @param zoomed 最大化されていたなら true
 */
void AngbandWindowFrame::remember_maximized(const bool zoomed)
{
    this->maximized = zoomed;
}

/*!
 * @brief フォーカスが無くてもサブウィンドウを表示するかを返す
 * @return 表示するなら true
 */
bool AngbandWindowFrame::keeps_subwindows() const
{
    return this->keep_subwindows;
}

/*!
 * @brief フォーカスが無くてもサブウィンドウを表示するかを覚える
 * @param keep 表示するなら true
 */
void AngbandWindowFrame::remember_subwindows(const bool keep)
{
    this->keep_subwindows = keep;
}

/*!
 * @brief サブウィンドウを残すかを反転する
 */
void AngbandWindowFrame::toggle_subwindows()
{
    this->keep_subwindows = !this->keep_subwindows;
}
