#pragma once
/*!
 * @file godot-screen-state.h
 * @brief 画面の状態 (view/screen-state.h) の Godot 側へのブリッジ (#9294)
 *
 * ゲームスレッドが入力待ちに入るとき (TerminalRequest::EVENT) と画面の更新 (TerminalRequest::FRESH) で
 * 画面の状態を求めて公開し、Godot メインスレッドが screen_state_get() で受け取る。
 */

#include "term/screen-processor.h"
#include "view/observable-world.h"
#include "view/screen-state.h"

#include <cstdint>
#include <string>

/// Godot 側へ渡す画面の状態
struct GodotScreenState {
    uint64_t version{ 0 }; ///< 変わるたびに増える
    ScreenStateInfo info;
    int icky_depth{ 0 };
    std::string prompt; ///< 待っている入力のプロンプト (UTF-8)

    /// メイン端末の地図の表示位置 (端末のセル → フロア座標の変換用、#9296)
    /// フロアの x は (セルの列 - map_col0) / (bigtile ? 2 : 1) + panel_col_min、y はセルの行 + panel_row_prt
    struct MapPanel {
        int map_col0{ 0 }; ///< panel_col_min の x を描く端末の列
        int panel_col_min{ 0 };
        int panel_row_prt{ 0 };
        bool bigtile{ false };

        bool operator==(const MapPanel &) const = default;
    } map_panel;

    /// 地図の上に重ねている一覧などの範囲 (端末の桁・行、1 行目を除く)。重ねていなければ無し
    tl::optional<ScreenRegion> overlay_region;

    /// ターゲットの選択 (見るコマンドを除く) の間、プレイヤーからカーソルまでの射線。それ以外は無し
    tl::optional<ObservedTargetPath> target_path;
};

/// ゲームスレッドから呼ぶ: 画面の状態を求め直し、変わっていれば公開する
void screen_state_update();

/// 公開している画面の状態の版 (毎フレーム呼んでよい)
uint64_t screen_state_get_version();

/// 公開している画面の状態
GodotScreenState screen_state_get();
