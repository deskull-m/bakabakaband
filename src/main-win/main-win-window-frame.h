#pragma once
/*!
 * @file main-win-window-frame.h
 * @brief ウィンドウの寸法、描画、BGM、サブウィンドウの表示と、ウィンドウ枠の状態
 * @details 寸法と BGM の判定は wndproc-decision が行う。ここは Win32 の反映を行う。
 */

#include "main-win/main-win-term.h"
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

//! リサイズメッセージを、ターミナルの寸法とサブウィンドウの表示へ反映する
class WindowResizeAction {
public:
    static bool apply(term_data *td, UINT message, WPARAM wparam, LPARAM lparam);
};

//! ウィンドウの再描画で、ターミナルを描く
class WindowPaint {
public:
    static void paint(HWND hwnd, term_data *td, bool validate_after);
};

//! アクティブの変化に合わせて、BGM を止めるか再開する
class WindowMusicFocus {
public:
    static void apply(HWND hwnd, UINT message, WPARAM wparam);
};

//! サブウィンドウを、メインのアクティブ変化とキャプション操作に合わせる
class SubwindowVisibility {
public:
    static void activate(HWND owner);
    static void show_or_hide(bool active);
    static void restore_when_disabled(WPARAM enabled_state);
    static bool hide_from_caption(term_data *td, WPARAM hit);
};
