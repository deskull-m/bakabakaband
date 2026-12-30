/*!
 * @file godot-term-hooks.cpp
 * @brief term_type フック関数の Godot 実装
 */

#include "main-godot/godot-term-hooks.h"
#include "main-godot/godot-audio-manager.h"
#include "main-godot/godot-character-sheet.h"
#include "main-godot/godot-input-handler.h"
#include "main-godot/godot-player-items.h"
#include "main-godot/godot-player-status.h"
#include "main-godot/godot-screen-state.h"
#include "main-godot/godot-terminal.h"
#include "main-godot/godot-tile-layer.h"
#include "main-godot/godot-world-snapshot.h"

#include "core/visuals-reseter.h"
#include "game-option/runtime-arguments.h"
#include "game-option/special-options.h"
#include "locale/character-encoding.h"
#include "system/floor/floor-info.h"
#include "system/player-type-definition.h"
#include "system/system-variables.h"
#include "target/target-checker.h"
#include "term/gameterm.h"
#include "term/z-term.h"
#include "util/enum-converter.h"
#include "view/original-tiles.h"
#include "window/main-window-util.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

using namespace hengband_godot;

/// シーン内の GodotInputHandler への参照（HengbandGame が設定する）
static GodotInputHandler *s_input_handler = nullptr;
/// term_data_godot 配列への参照（TerminalRequest::REACT / resize_hook 用）
static term_data_godot *s_term_data = nullptr;
static int s_term_count = 0;

namespace {
/// Godot スレッドから頼まれた端末の大きさの変更 (ゲームスレッドが入力待ちの合間に反映する)
struct PendingTermResize {
    term_type *term;
    int cols;
    int rows;
};
std::mutex s_resize_mutex;
std::vector<PendingTermResize> s_pending_resizes;
}

/// Godot スレッドからタイルモードが変更されたことをゲームスレッドに伝えるフラグ
/// apply_tile_mode() がセット → TerminalRequest::REACT がクリアして reset_visuals() を呼ぶ
static std::atomic<bool> s_graphics_mode_changed{ false };

/// ビッグタイルの ON/OFF が変化したことをゲームスレッドに伝えるフラグ
/// apply_bigtile_mode() がセット → TerminalRequest::REACT がクリアして resize_map() を呼ぶ
static std::atomic<bool> s_bigtile_mode_changed{ false };

namespace {
/// request_original32_catalog() で渡された、ゲームスレッドがまだ公開していない追加画像の状態
std::mutex s_catalog_mutex;
std::unique_ptr<original_tiles::CatalogState> s_pending_catalog;

/// 渡された追加画像の状態があれば公開する (ゲームスレッドから呼ぶ)
void publish_pending_original32_catalog()
{
    std::unique_ptr<original_tiles::CatalogState> pending;
    {
        std::lock_guard<std::mutex> lock(s_catalog_mutex);
        pending = std::move(s_pending_catalog);
    }
    if (pending) {
        original_tiles::publish_catalog_state(*pending);
    }
}
}

void set_input_handler(GodotInputHandler *handler)
{
    s_input_handler = handler;
}

void set_term_data_array(term_data_godot *arr, int count)
{
    s_term_data = arr;
    s_term_count = count;
}

void request_term_resize(term_type *term, int cols, int rows)
{
    const std::scoped_lock lock(s_resize_mutex);
    const auto it = std::find_if(s_pending_resizes.begin(), s_pending_resizes.end(), [term](const auto &r) { return r.term == term; });
    if (it != s_pending_resizes.end()) {
        it->cols = cols;
        it->rows = rows;
        return;
    }
    s_pending_resizes.push_back({ term, cols, rows });
}

bool apply_pending_term_resizes()
{
    std::vector<PendingTermResize> pending;
    {
        const std::scoped_lock lock(s_resize_mutex);
        pending.swap(s_pending_resizes);
    }
    for (const auto &resize : pending) {
        auto *saved = game_term;
        term_activate(resize.term);
        term_resize(resize.cols, resize.rows);
        // term_resize() は再描画を予約するだけで、入力待ちの間は term_fresh() が呼ばれない。
        // Godot 側の端末は大きさを変えると中身が空になるので、ここで描き直す (開いている一覧が消えないように)
        term_redraw();
        if (saved) {
            term_activate(saved);
        }
    }
    return !pending.empty();
}

// ---------------------------------------------------------------------------
// resize_hook: ゲームがターミナルサイズを変更した時のコールバック
// ---------------------------------------------------------------------------
void term_resize_hook_godot()
{
    if (!game_term || !game_term->data) {
        return;
    }
    auto *td = reinterpret_cast<term_data_godot *>(game_term->data);
    const int new_cols = static_cast<int>(game_term->wid);
    const int new_rows = static_cast<int>(game_term->hgt);
    if (td->cols == new_cols && td->rows == new_rows) {
        return;
    }
    td->cols = new_cols;
    td->rows = new_rows;
    if (td->terminal) {
        td->terminal->set_grid_size(new_cols, new_rows);
    }
    if (td->tile_layer) {
        td->tile_layer->set_grid_size(new_cols, new_rows);
    }
}

// ---------------------------------------------------------------------------
// text_hook: テキスト描画
// ---------------------------------------------------------------------------
errr term_text_godot(int x, int y, int n, TERM_COLOR a, concptr s)
{
    auto *term = get_terminal(game_term);
    if (!term) {
        return 1;
    }
#ifdef JP
    // z-term から渡される s は SJIS(CP932) エンコード、n はバイト数 = セル数。
    // Godot のフォント描画は UTF-8 を要求するため変換する。
    // n バイト分だけを変換対象とし、null 終端に依存しない。
    const auto utf8 = sys_to_utf8(std::string_view(s, static_cast<size_t>(n)));
    const char *str = utf8 ? utf8->c_str() : s;
    term->draw_text(x, y, n, static_cast<uint8_t>(a), str);
#else
    term->draw_text(x, y, n, static_cast<uint8_t>(a), s);
#endif
    return 0;
}

// ---------------------------------------------------------------------------
// wipe_hook: セル消去
// ---------------------------------------------------------------------------
errr term_wipe_godot(int x, int y, int n)
{
    auto *term = get_terminal(game_term);
    if (!term) {
        return 1;
    }
    term->wipe_cells(x, y, n);
    return 0;
}

// ---------------------------------------------------------------------------
// curs_hook: カーソル描画
// ---------------------------------------------------------------------------
errr term_curs_godot(int x, int y)
{
    auto *term = get_terminal(game_term);
    if (!term) {
        return 1;
    }
    term->set_cursor(x, y);
    return 0;
}

// ---------------------------------------------------------------------------
// request_hook: 端末への依頼
// ---------------------------------------------------------------------------
errr term_request_godot(TerminalRequest n, int v)
{
    switch (n) {
    case TerminalRequest::CLEAR: {
        auto *term = get_terminal(game_term);
        if (term) {
            term->clear_all();
        }
        auto *tiles = get_tile_layer(game_term);
        if (tiles) {
            tiles->clear_all();
        }
        return 0;
    }
    case TerminalRequest::FRESH:
    case TerminalRequest::FROSH: {
        // 全ターミナルの再描画をメインスレッドにキュー
        auto *term = get_terminal(game_term);
        if (term) {
            term->call_deferred("queue_redraw");
        }
        auto *tiles = get_tile_layer(game_term);
        if (tiles) {
            tiles->call_deferred("queue_redraw");
        }
        // メインターミナル (term 0) の更新時にプレイヤーステータスを同期する
        if (game_term == term_screen) {
            player_status_push(PlayerType::get_instance_ptr());
            world_snapshot_push(PlayerType::get_instance_ptr());
            player_items_push(PlayerType::get_instance_ptr());
            character_sheet_push(PlayerType::get_instance_ptr());
            screen_state_update();
        }
        return 0;
    }
    case TerminalRequest::SHAPE:
        // カーソル表示/非表示 (v=0 で非表示)
        if (v == 0) {
            auto *term = get_terminal(game_term);
            if (term) {
                term->hide_cursor();
            }
        }
        return 0;
    case TerminalRequest::DELAY:
        // v = ミリ秒
        // Phase 4: シングルスレッドのため sleep で実装
        // Phase 7: ゲームスレッド内での sleep に置き換える
        if (v > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(v));
        }
        return 0;
    case TerminalRequest::EVENT:
        // v=true: キーが来るまで待機、v=false: ノンブロッキング
        // Godot スレッドから頼まれた端末の大きさの変更は、ここ (ゲームスレッド) で反映する。
        // Godot スレッドで直接 term_resize() すると、ゲームスレッドが画面を読んでいる最中に配列が変わりうる
        apply_pending_term_resizes();
        if (s_input_handler) {
            if (v) {
                // 入力待ちに入る直前は、待っている入力の文脈が定まっている (#9294)
                screen_state_update();
                // ステータスパネル (C の画面のダンプ) は入力待ちの間にも作り直す。
                // 表示を開いたときなど、画面の更新が無くても待ちの途中で作れるよう短い間隔で起きる
                character_sheet_push(PlayerType::get_instance_ptr());
                while (!s_input_handler->wait_for_key_for(100)) {
                    if (apply_pending_term_resizes()) {
                        screen_state_update();
                    }
                    if (character_sheet_is_refresh_requested()) {
                        character_sheet_push(PlayerType::get_instance_ptr());
                    }
                }
            } else {
                s_input_handler->poll_events();
            }
        }
        return 0;
    case TerminalRequest::FLUSH:
    case TerminalRequest::BORED:
    case TerminalRequest::ALIVE:
    case TerminalRequest::LEVEL:
        return 0;
    case TerminalRequest::REACT:
        // Windows 版 term_request_win_react() 相当:
        //   1. タイルモードが変化していれば prf ファイルを再ロード (reset_visuals)
        //      ※ このケースは必ずゲームスレッドから呼ばれるので安全
        //   2. 全ターミナルのサイズ同期
        publish_pending_original32_catalog();
        if (s_graphics_mode_changed.exchange(false)) {
            reset_visuals(PlayerType::get_instance());
        }
        // ビッグタイル変更時: パネル境界のみ再計算し、スクロール幅を補正する。
        // resize_map() は内部で term_redraw() を呼ぶため、
        // do_cmd_redraw 内から TerminalRequest::REACT に来た場合に二重クリアが起きる。
        // そのため verify_panel() だけ呼び、描画は do_cmd_redraw 本体に任せる。
        if (s_bigtile_mode_changed.exchange(false)) {
            auto &player = PlayerType::get_instance();
            const auto *floor = player.get_floor();
            panel_row_max = 0;
            panel_col_max = 0;
            panel_row_min = floor->height;
            panel_col_min = floor->width;
            verify_panel(player);
        }
        if (s_term_data) {
            for (int i = 0; i < s_term_count; ++i) {
                auto &td = s_term_data[i];
                const int w = static_cast<int>(td.t.wid);
                const int h = static_cast<int>(td.t.hgt);
                if (w > 0 && h > 0 && (td.cols != w || td.rows != h)) {
                    td.cols = w;
                    td.rows = h;
                    if (td.terminal) {
                        td.terminal->set_grid_size(w, h);
                    }
                    if (td.tile_layer) {
                        td.tile_layer->set_grid_size(w, h);
                    }
                }
            }
        }
        return 0;
    case TerminalRequest::SOUND:
        hengband_godot::audio_play_sound(v);
        return 0;
    case TerminalRequest::MUSIC_BASIC:
    case TerminalRequest::MUSIC_DUNGEON:
    case TerminalRequest::MUSIC_QUEST:
    case TerminalRequest::MUSIC_TOWN:
    case TerminalRequest::MUSIC_MONSTER:
        hengband_godot::audio_play_music(enum2i(n), v);
        return 0;
    case TerminalRequest::MUSIC_MUTE:
        hengband_godot::audio_stop_music();
        return 0;
    default:
        return 1; // 未サポート
    }
}

// ---------------------------------------------------------------------------
// pict_hook: タイル描画
// ---------------------------------------------------------------------------
errr term_pict_godot(TERM_LEN x, TERM_LEN y,
    const std::vector<uint8_t> &foreground_attributes, std::string_view cp,
    const std::vector<uint8_t> &background_attributes, std::string_view tcp)
{
    const auto n = static_cast<int>(foreground_attributes.size());
    auto *tiles = get_tile_layer(game_term);
    if (!tiles || !tiles->is_tileset_loaded()) {
        // タイルセット未ロード時はテキスト消去で代替
        return term_wipe_godot(x, y, n);
    }

    // エンジンの bigtile spacing (panel_col_of は use_bigtile で列を2倍にする) と
    // 描画側の倍幅・継続セル抑止を必ず一致させるため、pict のたびにレイヤーの
    // bigtile 状態をエンジンの use_bigtile (ゲームスレッドのグローバル) に同期する。
    // set_bigtile_enabled は Godot メインスレッドから設定するため、ゲームスレッドが
    // 実際にマップを描画する時点の use_bigtile と食い違い、「半分」や二重描画の崩れが
    // 生じていた。ここで同期すれば spacing と描画が常に整合する。
    if (tiles->is_bigtile() != use_bigtile) {
        tiles->set_bigtile(use_bigtile);
    }

    // タイルを描画する位置のテキスト層セルを空白にする。
    // GodotTerminal は空白セルを描画スキップするため、タイル層が透けて見える。
    // bigtile 時は 1 タイルが 2 列を占有し、右半分セル (z-term が AF_BIGTILE2
    // としてスキップする継続セル) も併せてクリアしないと、前フレームの文字が
    // 残ってタイルに重なる。
    auto *term = get_terminal(game_term);
    if (term) {
        const int wipe_n = use_bigtile ? n * 2 : n;
        term->wipe_cells(x, y, wipe_n);
    }

    tiles->draw_tiles(x, y, n,
        foreground_attributes.data(), cp.data(),
        background_attributes.data(), tcp.data());
    return 0;
}

// ---------------------------------------------------------------------------
// init_hook / nuke_hook
// ---------------------------------------------------------------------------
void term_init_godot(term_type *t)
{
    // GodotTerminal の設定は HengbandGame::_ready() 側で行う
    (void)t;
}

void term_nuke_godot(term_type *t)
{
    // GodotTerminal はシーンのライフサイクルで管理されるため何もしない
    (void)t;
}

// ---------------------------------------------------------------------------
// タイルモード切り替えユーティリティ
// ---------------------------------------------------------------------------

void apply_bigtile_mode(bool enabled)
{
    arg_bigtile = enabled;
    use_bigtile = enabled;
    // ゲームスレッドに panel_col_max の再計算を依頼する
    s_bigtile_mode_changed.store(true);
    s_graphics_mode_changed.store(true);
}

void request_original32_catalog(const original_tiles::CatalogState &state)
{
    auto pending = std::make_unique<original_tiles::CatalogState>(state);
    std::lock_guard<std::mutex> lock(s_catalog_mutex);
    s_pending_catalog = std::move(pending);
}

void apply_tile_mode(bool enabled, const char *graf_name)
{
    // フラグ類の設定は Godot メインスレッドから呼ばれても安全な単純代入のみ行う。
    // reset_visuals() の呼び出しはゲームスレッドで TerminalRequest::REACT が処理する。

    use_graphics = enabled;
    // graf_name が一時バッファを指している場合に備えて、
    // ANGBAND_GRAF には必ず静的な文字列リテラルを代入する。
    if (!enabled) {
        ANGBAND_GRAF = "ascii";
    } else if (strcmp(graf_name, "new") == 0) {
        ANGBAND_GRAF = "new";
    } else if (strcmp(graf_name, "ne2") == 0) {
        ANGBAND_GRAF = "ne2";
    } else if (strcmp(graf_name, "original32") == 0) {
        // 32×32 のタイル。記号はゲーム本体の original_tiles が地形・アクター・アイテムごとに作る
        ANGBAND_GRAF = "original32";
    } else {
        ANGBAND_GRAF = "old"; // "old" またはデフォルト
    }

    // term_screen の higher_pict フラグを更新する
    if (term_screen) {
        term_screen->higher_pict = enabled;
    }

    // ゲームスレッドへの通知: 次の TerminalRequest::REACT で reset_visuals() を呼ばせる
    s_graphics_mode_changed.store(true);
}
