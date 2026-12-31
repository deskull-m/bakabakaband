#pragma once
/*!
 * @file hengband-gdextension.h
 * @brief Hengband GDExtension メインヘッダ
 *
 * Godot Engine の GDExtension として Hengband を統合するための
 * エントリポイントおよびコアクラス宣言。
 */

#include "main-godot/godot-audio-manager.h"
#include "main-godot/godot-input-handler.h"
#include "main-godot/godot-player-status.h"
#include "main-godot/godot-term-hooks.h"
#include "main-godot/godot-terminal.h"
#include "main-godot/godot-tile-layer.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node2d.hpp>
#include <godot_cpp/classes/thread.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>

/// ターミナル数（メイン + サブウィンドウ最大8）
static constexpr int HENGBAND_TERM_COUNT = 8;

namespace hengband_godot {

/*!
 * @brief Hengband ゲームのGodotノード
 *
 * Godot シーンに配置し、ゲームロジックのライフサイクルを管理する。
 * ゲームループは別スレッドで実行される（FR-07参照）。
 */
class HengbandGame : public godot::Node {
    GDCLASS(HengbandGame, godot::Node)

public:
    HengbandGame() = default;
    ~HengbandGame() override = default;

    void _ready() override;
    void _process(double delta) override;
    void _notification(int p_what);

    /// ゲームを開始する (Godot Thread を起動して play_game() を呼ぶ)
    /// @param lib_path  lib/ ディレクトリの絶対パス。省略時は実行ファイルの隣を使う。
    /// @param save_path セーブファイルのパス。空文字列 = 新規ゲーム。
    void start_game(const godot::String &lib_path = godot::String(),
        const godot::String &save_path = godot::String());

    /// ゲームスレッド本体 (Callable として Thread に渡す)
    void _game_thread_func(godot::String lib_path, godot::String save_path);

    /// フォントを設定する（GDScript から呼び出す）
    void set_game_font(const godot::Ref<godot::Font> &font, int size);

    /// サブウィンドウ(idx=1〜7)の表示/非表示を切り替える
    void set_sub_window_visible(int idx, bool visible);

    /// サブウィンドウのターミナルサイズを変更する
    void set_sub_window_size(int idx, int cols, int rows);

    /// ウィンドウレイアウト(表示状態・位置)をConfigFileに保存する
    void save_window_layout(const godot::String &path);

    /// ウィンドウレイアウトをConfigFileから復元する
    void load_window_layout(const godot::String &path);

    /// ビューポートのピクセルサイズに合わせてメインターミナルのグリッドを最大化する
    /// @param viewport_size ビューポートのピクセルサイズ (SubViewport のサイズと同値にして呼ぶこと)
    void fit_term_to_viewport(const godot::Vector2i &viewport_size);

    /// 2倍幅タイルモードを有効/無効にする（use_bigtile 相当）
    void set_bigtile_enabled(bool enabled);

    /// タイル描画を有効/無効にする
    /// enabled=false のときは TileLayer0 を非表示にして higher_pict を下げる
    void set_tile_rendering_enabled(bool enabled);

    /// ゲームスレッドが起動済みかどうかを返す（WM_CLOSE_REQUEST 判定用）
    bool is_game_started() const;
    /// 日本語版のビルドか (タイトル画面で news_j.txt / news.txt を選ぶ)
    static bool is_japanese();
    /// ゲームのバージョンの表記 (例: "Bakabakaband 0.0.4.3-Alpha")。タイトル画面に出す
    static godot::String get_version_string();

    /// lib/save/ 内のセーブファイルをスキャンしてキャラクタ情報の配列を返す
    /// @param lib_path lib/ ディレクトリの絶対パス
    /// @return Array[Dictionary{path,name,level,prace,pclass,ppersonality}]
    godot::Array scan_save_files(const godot::String &lib_path);

    /// GDScript 側で動的に作成したターミナルノードを登録する
    /// @param idx      ターミナルインデックス (0〜HENGBAND_TERM_COUNT-1)
    /// @param term_obj GodotTerminal ノード
    /// @param tile_obj GodotTileLayer ノード (null 可)
    void register_terminal(int idx, godot::Object *term_obj, godot::Object *tile_obj);

    /// 登録済みターミナルの参照を解除する（ペインクローズ時に呼ぶ）
    /// idx=0 は無視する
    void unregister_terminal(int idx);

    /// 現在のプレイヤーステータスを Dictionary で返す
    /// キー: hp, max_hp, sp, max_sp, level, dun_level, gold, exp, max_exp,
    ///       speed, ac, name, race, class, stat_str/int/wis/dex/con/chr,
    ///       stat_top_str/int/wis/dex/con/chr
    godot::Dictionary get_player_status();

    /// 座標・方向で指定する入力 (#9296)。地図を見ていてコマンドを受け付けるときだけ送り、送ったら true
    /// travel_to: (x, y) へトラベルする / target_grid: (x, y) をターゲットにする
    /// (見えていて狙えるモンスターがいればそのモンスター、いなければその場所)
    /// walk: 方向 (テンキー配置の 1-9、5 を除く) へ 1 歩歩く
    /// いずれもキー配置 (keymap) を通さずに元祖のコマンドを送る
    bool travel_to(int x, int y);
    bool target_grid(int x, int y);
    /// travel_to / target_grid で積んだ座標が、まだゲームに取り出されていないか (確認用)
    bool has_pending_point_intent() const;
    bool walk(int dir);

    /// ステータス画面のダンプ (C コマンドの画面、キャラクタダンプの先頭と同じ内容) を作るか (既定は無効)。
    /// 有効な間はゲームターンが進むたびに画面外の端末へ描いて作り直す
    void set_character_sheet_enabled(bool enabled);

    /// ステータス画面のダンプを返す (無ければ空)
    /// キー: version, width (桁数), text (PackedStringArray、ダンプの各行), lines (Array[Dictionary{
    ///   cols: PackedInt32Array (桁), widths: PackedByteArray (占める桁数 1/2), chars: PackedStringArray,
    ///   colors: PackedByteArray (端末の色の番号)}])。lines は空白以外の文字だけを持つ
    godot::Dictionary get_character_sheet();

    /// 持ち物・装備・メッセージのウィンドウ用のデータを作るか (既定は無効)
    void set_item_windows_enabled(bool enabled);

    /// 持ち物と装備を返す (無ければ空)
    /// キー: version, total_weight, weight_limit (1/10 ポンド単位), total_weight_text, weight_limit_text (端末版と同じ表記),
    ///       pack (Array[Dictionary{slot, label, name, count, weight, weight_text, color, symbol_color, symbol, tval, recharging}]),
    ///       equipment (Array[Dictionary{slot, label, slot_name, can_equip, is_covered, item (上と同じ Dictionary、空なら null)}])
    /// color / symbol_color は端末の色 (get_term_color() で Color にする)
    godot::Dictionary get_inventory();

    /// 直近のメッセージを返す (無ければ空)。キー: version, messages (PackedStringArray、古い順、最大 200 件)
    godot::Dictionary get_messages();

    /// 表示用のゲームイベント (#9295) の受け取りを有効/無効にする。既定は無効
    /// 有効な間、毎フレーム game_events(Array[Dictionary]) シグナルで古い順に渡す。
    /// 各 Dictionary: type (ViewEventType: 1=MELEE 2=PROJECTION 3=DAMAGE 4=DEATH
    ///   5=MOVE 6=TELEPORT 7=APPEAR 8=DISAPPEAR), actor / target ({id, is_player, has_pos, x, y}),
    ///   MELEE: hit, method / DAMAGE: value /
    ///   PROJECTION: attribute, radius, is_beam, is_breath, path (x,y,...), area (x,y,距離,...)
    /// MOVE 系はワールドスナップショットの差から作るので、set_world_snapshot_enabled(true) も要る。
    /// actor.pos が移動先、target.pos が移動元
    void set_game_events_enabled(bool enabled);
    bool is_game_events_enabled() const;

    /// 画面の状態を返す (#9294)
    /// キー: version, state (ScreenState: 0=NO_GAME 1=MAP 2=MAP_WITH_PROMPT 3=TARGETING
    ///       4=OVERLAY_MENU 5=FULLSCREEN_TEXT), input_kind (InputKind の値、不明なら -1),
    ///       icky_depth, prompt (String), has_cursor, cursor_x, cursor_y (TARGETING のときのフロア座標),
    ///       overlay_x, overlay_y, overlay_w, overlay_h (地図の上に重ねている一覧などの範囲。端末の桁・行で、
    ///       1 行目を除く。重ねていなければ overlay_w = 0),
    ///       target_path (PackedInt32Array: x, y, x, y, ... ターゲットの選択中のプレイヤーからカーソルへの射線。
    ///       見るコマンド・場所の指定・それ以外では空), target_path_blocked (最後のマスが記憶している壁などか),
    ///       target_path_creature_index (射線上で最初に見えているクリーチャーのマスの添字。無ければ -1)
    godot::Dictionary get_screen_state();

    /// ワールドスナップショット (観測可能ワールドモデル) の作成を有効/無効にする。既定は無効
    void set_world_snapshot_enabled(bool enabled);
    bool is_world_snapshot_enabled() const;

    /// 最新のワールドスナップショットを Dictionary で返す (無ければ空)
    /// キー: version, floor_version, full (= true), width, height, dungeon_id, dun_level, is_wild_mode,
    ///       floor_kind (ObservedFloorKind の名前: DUNGEON / TOWN / WILDERNESS / WILDERNESS_MAP / QUEST / ARENA / UNKNOWN),
    ///       player_x, player_y, player_light_radius, player_blind, player_hallucinated,
    ///       terrain (PackedInt32Array, 未知は -1), shapes (PackedByteArray, ObservedTerrainShape),
    ///       flags (PackedByteArray, ObservedGridFlag), symbols (PackedByteArray, 1 グリッド 4 バイト),
    ///       object_tvals (PackedByteArray, いちばん上の床アイテムの種別。無い・幻覚中は 0),
    ///       creatures (Array[Dictionary{id, m_idx, x, y, race_id, health, flags, symbol, symbol_color, light_radius}])
    /// グリッドの配列は行優先 (index = y * width + x)。creatures は常に全体
    godot::Dictionary get_world_snapshot();

    /// since_version より後に変わったグリッドだけを返す (#9293)
    /// full = false のときは indices (PackedInt32Array, 行優先の添字) と同じ並びで terrain / shapes /
    /// flags / symbols を持つ。since_version が floor_version より前 (階の移動など) なら
    /// get_world_snapshot() と同じ全体 (full = true) を返す
    godot::Dictionary get_world_snapshot_changes(int64_t since_version);

    /// 全地形の一覧を返す (#9297、見た目の定義を地形のタグで書くため)。ゲーム開始前は空
    /// 各要素: {id, tag, name, shape (ObservedTerrainShape), symbol (定義上の文字), symbol_color,
    ///         traits (PackedStringArray, 見た目に関わる地形フラグの名前)}
    godot::Array get_terrain_catalog();

    /// 全ダンジョンの一覧を返す (#10051、見た目の定義をダンジョンのタグで書くため)。ゲーム開始前は空
    /// 各要素: {id, tag, name, traits (PackedStringArray, 雰囲気に関わるダンジョンのフラグの名前)}
    godot::Array get_dungeon_catalog();

    /// 端末の色 (TERM_COLOR) を Godot の Color にする (ビルボードの文字の色用)
    godot::Color get_term_color(int color_idx) const;

    /// 検証モード: 差分で作った結果をフロア全体から作った結果と毎回突き合わせ、食い違いを printerr する
    void set_world_snapshot_verify(bool verify);
    int64_t get_world_snapshot_verify_mismatches() const;

protected:
    static void _bind_methods();

private:
    /// 地図のタイル層が読み込んだ Original32 の追加画像の状態 (Original32 でなければ nullptr)
    const original_tiles::CatalogState *original32_catalog() const;

    /// 各ターミナルの term_data_godot
    std::array<term_data_godot, HENGBAND_TERM_COUNT> term_data_{};

    /// サブウィンドウ(idx=1〜7)の Node2D ルートノード
    std::array<godot::Node2D *, HENGBAND_TERM_COUNT> sub_window_roots_{};

    /// ゲームスレッド (Phase 7)
    godot::Ref<godot::Thread> game_thread_;
    /// 入力ハンドラへのキャッシュ (停止通知用)
    GodotInputHandler *input_handler_{ nullptr };

    /// 使用するフォント
    godot::Ref<godot::Font> font_;
    int font_size_{ 14 };

    /// player_status_changed シグナル発行用: 最後に確認したスナップショットバージョン
    uint64_t last_status_version_{ 0 };

    /// world_snapshot_changed シグナル発行用: 最後に確認したワールドスナップショットの版
    uint64_t last_world_version_{ 0 };

    /// screen_state_changed シグナル発行用: 最後に確認した画面の状態の版
    uint64_t last_screen_state_version_{ 0 };

    /// inventory_changed / messages_changed シグナル発行用
    uint64_t last_inventory_version_{ 0 };
    uint64_t last_sheet_version_{ 0 };
    uint64_t last_message_version_{ 0 };

    /// タイルセットを読み込む（GDScript から呼び出す）
    /// @param graf_name  ANGBAND_GRAF に設定する値 ("old" / "new" / "ne2")
    bool load_tileset(const godot::String &tileset_path,
        const godot::String &mask_path,
        int cell_w, int cell_h,
        const godot::String &graf_name = godot::String());

    /// Original32 (32×32) のタイルの画像 (original32.png) を読み込んでタイル表示にする (GDScript から呼び出す)
    bool load_original32(const godot::String &image_path);

    /*!
     * @brief 3D 表示で Original32 のタイルを貼るためのテクスチャ配列と並び (GDScript から呼び出す)
     * @return {texture: Texture2DArray, columns: 1 行のタイルの数, page_rows: 1 層のタイルの行数}。
     * Original32 を読み込んでいなければ空。タイルの番号 (スナップショットの tiles 等) は「画像上の行 × columns + 列」
     */
    godot::Dictionary get_original32_atlas();

    /// ターミナルを初期化して term_type フックを設定する
    void setup_terminal(int idx, GodotTerminal *term,
        GodotTileLayer *tiles, int cols, int rows);
};

} // namespace hengband_godot
