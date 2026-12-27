#pragma once
/*!
 * @file main-win-window-frame.h
 * @brief メインウィンドウの通常サイズ・最大化と、サブウィンドウを残すか
 * @details プロセスに 1 つ。最大化する前の列数と行数、前回の最大化、
 * フォーカスが無くてもサブウィンドウを残すかを覚える。
 */

#define NOMINMAX
#include <windows.h>

/*!
 * @brief ウィンドウ枠の状態を管理する
 * @details プロセスに 1 つ。初期値は通常サイズ 0・最大化オフ・サブウィンドウを残すオン。
 * 設定の読み込みは ini の値で上書きする。
 */
class AngbandWindowFrame {
public:
    AngbandWindowFrame(const AngbandWindowFrame &) = delete;
    AngbandWindowFrame(AngbandWindowFrame &&) = delete;
    AngbandWindowFrame &operator=(const AngbandWindowFrame &) = delete;
    AngbandWindowFrame &operator=(AngbandWindowFrame &&) = delete;

    static AngbandWindowFrame &get_instance();

    const POINT &normal_size() const;
    void remember_normal_size(LONG columns, LONG rows);
    bool was_maximized() const;
    void remember_maximized(bool zoomed);

    bool keeps_subwindows() const;
    void remember_subwindows(bool keep);
    void toggle_subwindows();

private:
    AngbandWindowFrame() = default;

    static AngbandWindowFrame instance;

    POINT normal_grid{}; //!< 最大化する前のメインウィンドウの列数と行数
    bool maximized = false; //!< 前回、メインウィンドウが最大化されていた
    bool keep_subwindows = true; //!< フォーカスが無くてもサブウィンドウを表示する
};
