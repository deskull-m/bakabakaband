/*!
 * @file hengband-gdextension.cpp
 * @brief Hengband GDExtension 実装 + エントリポイント
 */

#include "main-godot/hengband-gdextension.h"
#include "main-godot/godot-audio-manager.h"
#include "main-godot/godot-character-sheet.h"
#include "main-godot/godot-game-events.h"
#include "main-godot/godot-init.h"
#include "main-godot/godot-input-handler.h"
#include "main-godot/godot-player-items.h"
#include "main-godot/godot-player-status.h"
#include "main-godot/godot-screen-state.h"
#include "main-godot/godot-term-hooks.h"
#include "main-godot/godot-terminal.h"
#include "main-godot/godot-tile-layer.h"
#include "main-godot/godot-world-snapshot.h"
#include "main-godot/save-file-scanner.h"
#include "main-godot/term-color-map.h"

#include "game-option/special-options.h"
#include "io/input-intent.h"
#include "locale/character-encoding.h"
#include "player-info/class-info.h"
#include "player-info/race-types.h"
#include "player/player-personality-types.h"
#include "player/player-personality.h"
#include "player/race-info-table.h"
#include "system/angband-version.h"
#include "system/system-variables.h"

#include "term/gameterm.h"
#include "term/z-term.h"
#include "view/observable-world.h"
#include "view/original-monster-catalog.h"
#include "view/original-tiles.h"

#include <godot_cpp/classes/config_file.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/core/defs.hpp>
#include <godot_cpp/godot.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/string_name.hpp>

#include <algorithm>
#include <filesystem>
#include <string>

#ifdef _WIN32
#include <windows.h>

/// UTF-8 std::string → Windows UTF-16 wstring
static std::wstring utf8_to_wstring(const std::string &utf8)
{
    if (utf8.empty()) {
        return {};
    }
    const int wlen = ::MultiByteToWideChar(
        CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (wlen <= 1) {
        return {};
    }
    std::wstring result(wlen - 1, L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, result.data(), wlen);
    return result;
}

/// Windows UTF-16 wstring → UTF-8 std::string
static std::string wstring_to_utf8(const std::wstring &wstr)
{
    if (wstr.empty()) {
        return {};
    }
    const int len = ::WideCharToMultiByte(
        CP_UTF8, 0, wstr.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) {
        return {};
    }
    std::string result(len - 1, '\0');
    ::WideCharToMultiByte(
        CP_UTF8, 0, wstr.c_str(), -1, result.data(), len, nullptr, nullptr);
    return result;
}

/// Godot String (UTF-8) → std::filesystem::path (Windows では wstring 経由)
static std::filesystem::path godot_string_to_path(const godot::String &s)
{
    const std::string utf8 = s.utf8().get_data();
    if (utf8.empty()) {
        return {};
    }
    return std::filesystem::path(utf8_to_wstring(utf8));
}

/// std::filesystem::path → Godot String
/// Windows: wchar_t* コンストラクタが UTF-16 として正しく処理される
static godot::String path_to_godot_string(const std::filesystem::path &p)
{
    return godot::String(p.wstring().c_str());
}
#else
static std::filesystem::path godot_string_to_path(const godot::String &s)
{
    return std::filesystem::path(s.utf8().get_data());
}
static godot::String path_to_godot_string(const std::filesystem::path &p)
{
    const auto u8 = p.u8string();
    return godot::String::utf8(reinterpret_cast<const char *>(u8.c_str()));
}
#endif

using namespace godot;
using namespace hengband_godot;

// ---------------------------------------------------------------------------
// HengbandGame 実装
// ---------------------------------------------------------------------------

void HengbandGame::_ready()
{
    // 全ターミナルをプレースホルダとして事前初期化する。
    // angband_terms[0..7] が有効なポインタを持つようにしつつ、
    // terminal/tile_layer は nullptr のままにしておく。
    // 実際のノードは GDScript から register_terminal() で登録される。
    for (int i = 0; i < HENGBAND_TERM_COUNT; ++i) {
        setup_terminal(i, nullptr, nullptr, 80, 24);
    }

    // InputHandler を取得して TerminalRequest::EVENT に登録
    input_handler_ = Object::cast_to<GodotInputHandler>(
        get_node_or_null(NodePath("InputHandler")));
    if (input_handler_) {
        set_input_handler(input_handler_);
    }

    // term_data 配列を TerminalRequest::REACT / resize_hook に登録
    set_term_data_array(term_data_.data(), HENGBAND_TERM_COUNT);
}

/// ゲーム内部のシステム文字コード (JP ビルドでは UTF-8) の
/// std::string を Godot 用 UTF-8 String に変換する。
/// 端末描画 (term_text_godot) と同じく sys_to_utf8 を経由する
/// (内部の文字コードが UTF-8 なので実質そのまま通すが、不正な並びは置き換わる)。
static godot::String sys_string_to_godot(const std::string &s)
{
#ifdef JP
    const auto utf8 = sys_to_utf8(s);
    return godot::String::utf8(utf8 ? utf8->c_str() : s.c_str());
#else
    return godot::String::utf8(s.c_str());
#endif
}

/// GodotPlayerStatusSnapshot の各フィールドを Dictionary に変換するヘルパー
/// 地形・ダンジョンのフラグの名前 (ASCII) を PackedStringArray にする
static godot::PackedStringArray to_packed_string_array(const std::vector<std::string_view> &names)
{
    godot::PackedStringArray array;
    for (const auto name : names) {
        array.push_back(godot::String::utf8(name.data(), static_cast<int>(name.size())));
    }
    return array;
}

static godot::Dictionary snapshot_to_dict(const GodotPlayerStatusSnapshot &s)
{
    godot::Dictionary d;
    d["hp"] = s.chp;
    d["max_hp"] = s.mhp;
    d["sp"] = s.current_mp;
    d["max_sp"] = s.max_mp;
    d["level"] = s.level;
    d["dun_level"] = s.dun_level;
    d["gold"] = static_cast<int64_t>(s.gold);
    d["exp"] = static_cast<int64_t>(s.exp);
    d["max_exp"] = static_cast<int64_t>(s.max_exp);
    d["speed"] = s.speed;
    d["ac"] = s.display_ac;
    d["name"] = sys_string_to_godot(s.name);
    d["race"] = sys_string_to_godot(s.race_name);
    d["class"] = sys_string_to_godot(s.class_name);
    // 能力値 (0=STR, 1=INT, 2=WIS, 3=DEX, 4=CON, 5=CHR)
    static const char *const STAT_KEYS[6] = { "str", "int", "wis", "dex", "con", "chr" };
    for (int i = 0; i < 6; ++i) {
        d[godot::String("stat_") + STAT_KEYS[i]] = s.stat_use[i];
        d[godot::String("stat_top_") + STAT_KEYS[i]] = s.stat_top[i];
    }
    return d;
}

namespace {
godot::Dictionary view_event_actor_to_dict(const ViewEventActor &actor)
{
    godot::Dictionary d;
    d["id"] = static_cast<int64_t>(actor.id);
    d["is_player"] = actor.is_player;
    d["has_pos"] = actor.has_pos;
    d["x"] = actor.pos.x;
    d["y"] = actor.pos.y;
    return d;
}

godot::Dictionary view_event_to_dict(const ViewEvent &event)
{
    godot::Dictionary d;
    d["type"] = static_cast<int>(event.type);
    d["actor"] = view_event_actor_to_dict(event.actor);
    d["target"] = view_event_actor_to_dict(event.target);
    switch (event.type) {
    case ViewEventType::MELEE:
        d["hit"] = event.hit;
        d["method"] = event.method;
        break;
    case ViewEventType::DAMAGE:
        d["value"] = event.value;
        break;
    case ViewEventType::PROJECTION: {
        d["attribute"] = event.attribute;
        d["radius"] = event.radius;
        d["is_beam"] = event.is_beam;
        d["is_breath"] = event.is_breath;
        godot::PackedInt32Array path;
        for (const auto &pos : event.path) {
            path.push_back(pos.x);
            path.push_back(pos.y);
        }
        d["path"] = path; // x, y, x, y, ...
        godot::PackedInt32Array area;
        for (const auto &[dist, pos] : event.area) {
            area.push_back(pos.x);
            area.push_back(pos.y);
            area.push_back(dist);
        }
        d["area"] = area; // x, y, 中心からの距離, ...
        break;
    }
    default:
        break;
    }
    return d;
}
}

void HengbandGame::_process(double delta)
{
    (void)delta;
    // ゲームスレッドがステータスを更新したら player_status_changed シグナルを発行する
    const auto snap = player_status_get_snapshot();
    if (snap.is_valid && snap.version != last_status_version_) {
        last_status_version_ = snap.version;
        emit_signal("player_status_changed", snapshot_to_dict(snap));
    }

    // ワールドスナップショットは中身をコピーせず版だけを見る
    const auto world_version = world_snapshot_get_version();
    if (world_version != last_world_version_) {
        last_world_version_ = world_version;
        emit_signal("world_snapshot_changed", static_cast<int64_t>(world_version));
    }

    // 表示用のゲームイベントはフレームごとにまとめて渡す (#9295)
    if (game_events_is_enabled()) {
        const auto events = game_events_drain();
        if (!events.empty()) {
            godot::Array array;
            for (const auto &event : events) {
                array.push_back(view_event_to_dict(event));
            }
            emit_signal("game_events", array);
        }
    }

    // ステータス画面のダンプ
    const auto sheet_version = character_sheet_get_version();
    if (sheet_version != last_sheet_version_) {
        last_sheet_version_ = sheet_version;
        emit_signal("character_sheet_changed", static_cast<int64_t>(sheet_version));
    }

    // 持ち物・装備・メッセージのウィンドウ用
    const auto inventory_version = player_inventory_get_version();
    if (inventory_version != last_inventory_version_) {
        last_inventory_version_ = inventory_version;
        emit_signal("inventory_changed", static_cast<int64_t>(inventory_version));
    }
    const auto message_version = player_messages_get_version();
    if (message_version != last_message_version_) {
        last_message_version_ = message_version;
        emit_signal("messages_changed", static_cast<int64_t>(message_version));
    }

    const auto screen_version = screen_state_get_version();
    if (screen_version != last_screen_state_version_) {
        last_screen_state_version_ = screen_version;
        emit_signal("screen_state_changed", get_screen_state());
    }
}

namespace {
/// コマンドを受け付ける画面か (地図を見ていて、プロンプトに答えている最中でない)
bool is_accepting_command()
{
    const auto state = screen_state_get();
    return (state.info.state == ScreenState::MAP) && (!state.info.input_kind || (*state.info.input_kind == InputKind::COMMAND));
}

/// キー配置 (keymap) を通さずにコマンドを送る ('\\' の後の 1 文字はキー配置で変換されない)
void inject_raw_command(GodotInputHandler *input_handler, std::initializer_list<int> keys)
{
    input_handler->inject_key('\\');
    for (const auto key : keys) {
        input_handler->inject_key(key);
    }
}
}

bool HengbandGame::travel_to(int x, int y)
{
    if (!input_handler_ || !is_accepting_command()) {
        return false;
    }

    push_point_intent(PointIntentPurpose::POINT, { y, x });
    inject_raw_command(input_handler_, { '`' });
    return true;
}

bool HengbandGame::target_grid(int x, int y)
{
    if (!input_handler_ || !is_accepting_command()) {
        return false;
    }

    push_point_intent(PointIntentPurpose::TARGET, { y, x });
    inject_raw_command(input_handler_, { '*' });
    return true;
}

bool HengbandGame::has_pending_point_intent() const
{
    return has_point_intent();
}

bool HengbandGame::walk(int dir)
{
    if (!input_handler_ || !is_accepting_command() || (dir < 1) || (dir > 9) || (dir == 5)) {
        return false;
    }

    inject_raw_command(input_handler_, { ';', '0' + dir });
    return true;
}

namespace {
godot::Dictionary observed_item_to_dict(const ObservedItem &item)
{
    godot::Dictionary d;
    d["slot"] = item.slot;
    d["label"] = godot::String::chr(static_cast<char32_t>(item.label));
    d["name"] = godot::String::utf8(item.name.c_str());
    d["count"] = item.count;
    d["weight"] = item.weight;
    d["weight_text"] = godot::String::utf8(item.weight_text.c_str());
    d["color"] = item.color;
    d["symbol_color"] = item.symbol_color;
    d["symbol"] = item.symbol_char != 0 ? godot::String::chr(static_cast<char32_t>(static_cast<unsigned char>(item.symbol_char))) : godot::String();
    d["tval"] = item.tval;
    d["recharging"] = item.recharging;
    return d;
}
}

void HengbandGame::set_character_sheet_enabled(bool enabled)
{
    character_sheet_set_enabled(enabled);
}

godot::Dictionary HengbandGame::get_character_sheet()
{
    const auto sheet = character_sheet_get();
    godot::Dictionary d;
    if (!sheet.lines) {
        return d;
    }

    godot::Array lines;
    godot::PackedStringArray texts;
    for (const auto &line : *sheet.lines) {
        godot::PackedInt32Array cols;
        godot::PackedByteArray widths;
        godot::PackedStringArray chars;
        godot::PackedByteArray colors;
        for (const auto &cell : line.cells) {
            cols.push_back(cell.col);
            widths.push_back(static_cast<uint8_t>(cell.width));
            chars.push_back(godot::String::utf8(cell.text.c_str()));
            colors.push_back(cell.color);
        }
        godot::Dictionary l;
        l["cols"] = cols;
        l["widths"] = widths;
        l["chars"] = chars;
        l["colors"] = colors;
        lines.push_back(l);
        texts.push_back(godot::String::utf8(line.text.c_str()));
    }

    d["version"] = static_cast<int64_t>(sheet.version);
    d["width"] = 80;
    d["lines"] = lines;
    d["text"] = texts;
    return d;
}

void HengbandGame::set_item_windows_enabled(bool enabled)
{
    player_items_set_enabled(enabled);
}

godot::Dictionary HengbandGame::get_inventory()
{
    const auto snapshot = player_inventory_get();
    godot::Dictionary d;
    if (!snapshot.inventory) {
        return d;
    }

    const auto &inventory = *snapshot.inventory;
    godot::Array pack;
    for (const auto &item : inventory.pack) {
        pack.push_back(observed_item_to_dict(item));
    }
    godot::Array equipment;
    for (const auto &slot : inventory.equipment) {
        godot::Dictionary e;
        e["slot"] = slot.slot;
        e["label"] = godot::String::chr(static_cast<char32_t>(slot.label));
        e["slot_name"] = godot::String::utf8(slot.slot_name.c_str());
        e["can_equip"] = slot.can_equip;
        e["is_covered"] = slot.is_covered;
        e["item"] = slot.has_item ? godot::Variant(observed_item_to_dict(slot.item)) : godot::Variant();
        equipment.push_back(e);
    }

    d["version"] = static_cast<int64_t>(snapshot.version);
    d["pack"] = pack;
    d["equipment"] = equipment;
    d["total_weight"] = inventory.total_weight;
    d["weight_limit"] = inventory.weight_limit;
    d["total_weight_text"] = godot::String::utf8(inventory.total_weight_text.c_str());
    d["weight_limit_text"] = godot::String::utf8(inventory.weight_limit_text.c_str());
    return d;
}

godot::Dictionary HengbandGame::get_messages()
{
    const auto snapshot = player_messages_get();
    godot::Dictionary d;
    if (!snapshot.messages) {
        return d;
    }

    godot::PackedStringArray messages;
    for (const auto &message : *snapshot.messages) {
        messages.push_back(godot::String::utf8(message.c_str()));
    }
    d["version"] = static_cast<int64_t>(snapshot.version);
    d["messages"] = messages;
    return d;
}

void HengbandGame::set_game_events_enabled(bool enabled)
{
    game_events_set_enabled(enabled);
}

bool HengbandGame::is_game_events_enabled() const
{
    return game_events_is_enabled();
}

godot::Dictionary HengbandGame::get_screen_state()
{
    const auto state = screen_state_get();
    godot::Dictionary d;
    d["version"] = static_cast<int64_t>(state.version);
    d["state"] = static_cast<int>(state.info.state);
    d["input_kind"] = state.info.input_kind ? static_cast<int>(*state.info.input_kind) : -1;
    d["icky_depth"] = state.icky_depth;
    d["prompt"] = godot::String::utf8(state.prompt.c_str());
    d["has_cursor"] = state.info.cursor_pos.has_value();
    d["cursor_x"] = state.info.cursor_pos ? state.info.cursor_pos->x : -1;
    d["cursor_y"] = state.info.cursor_pos ? state.info.cursor_pos->y : -1;
    d["map_col0"] = state.map_panel.map_col0;
    d["panel_col_min"] = state.map_panel.panel_col_min;
    d["panel_row_prt"] = state.map_panel.panel_row_prt;
    d["bigtile"] = state.map_panel.bigtile;
    // 地図の上に重ねている一覧などの範囲 (端末の桁・行)。重ねていなければ overlay_w = 0
    const auto overlay = state.overlay_region.value_or(ScreenRegion{});
    d["overlay_x"] = overlay.x;
    d["overlay_y"] = overlay.y;
    d["overlay_w"] = overlay.w;
    d["overlay_h"] = overlay.h;
    // ターゲットの選択中の射線 (x, y, x, y, ...)。止まる位置の手掛かりも渡す
    godot::PackedInt32Array path;
    if (state.target_path) {
        for (const auto &pos : state.target_path->grids) {
            path.push_back(pos.x);
            path.push_back(pos.y);
        }
    }
    d["target_path"] = path;
    d["target_path_blocked"] = state.target_path && state.target_path->blocked;
    d["target_path_creature_index"] = (state.target_path && state.target_path->creature_index) ? *state.target_path->creature_index : -1;
    return d;
}

void HengbandGame::set_world_snapshot_enabled(bool enabled)
{
    world_snapshot_set_enabled(enabled);
}

bool HengbandGame::is_world_snapshot_enabled() const
{
    return world_snapshot_is_enabled();
}

namespace {
/*!
 * @brief 表示シンボルに当たる Original32 のタイルの番号 (画像上の行 × 列数 + 列)
 * @details Original32 を使っていない・タイルの無い記号・文字で描く記号なら -1。
 * 文字で描く記号の扱いは 2D の地図 (GodotTileLayer::draw_original32_cell()) と同じ
 */
int original32_tile_index(const original_tiles::CatalogState *catalog, DisplaySymbol symbol)
{
    if (!catalog || !original_tiles::is_enabled()) {
        return -1;
    }
    const auto is_catalog_monster = catalog->monster_catalog_available && original_tiles::decode_monster_catalog_tile(symbol).has_value();
    if (!is_catalog_monster && original_tiles::decode_glyph_color(symbol)) {
        return -1;
    }
    const auto source = original_tiles::tile_source(symbol, *catalog);
    if (!source) {
        return -1;
    }
    return source->row * original_tiles::COLUMNS + source->column;
}

/// グリッドの前景 (クリーチャー・プレイヤーがいればその姿) の Original32 のタイルの番号
int original32_foreground_tile_index(const original_tiles::CatalogState *catalog, const ObservableWorld &world, const Pos2D &pos)
{
    if ((pos.y < 0) || (pos.y >= world.height) || (pos.x < 0) || (pos.x >= world.width)) {
        return -1;
    }
    const auto &grid = world.get_grid(pos);
    return original32_tile_index(catalog, DisplaySymbol(grid.fg_color, static_cast<char>(grid.fg_char)));
}

godot::Dictionary observed_creature_to_dict(const ObservedCreature &creature, int tile)
{
    godot::Dictionary d;
    d["id"] = static_cast<int64_t>(creature.display_id);
    d["m_idx"] = creature.m_idx;
    d["x"] = creature.pos.x;
    d["y"] = creature.pos.y;
    d["race_id"] = creature.race_id;
    d["health"] = static_cast<int>(creature.health);
    d["flags"] = static_cast<int>(creature.flags);
    d["symbol"] = creature.symbol_char != 0 ? godot::String::chr(static_cast<char32_t>(static_cast<unsigned char>(creature.symbol_char))) : godot::String();
    d["symbol_color"] = creature.symbol_color;
    d["light_radius"] = creature.light_radius;
    d["tile"] = tile;
    return d;
}

/*!
 * @brief グリッドの観測結果を詰めた配列を作る
 * @param indices 詰めるグリッドの添字。nullptr なら全グリッド
 */
void pack_observed_grids(godot::Dictionary &d, const original_tiles::CatalogState *catalog, const ObservableWorld &world, const std::vector<int32_t> *indices)
{
    const auto count = indices ? static_cast<int64_t>(indices->size()) : static_cast<int64_t>(world.grids.size());
    godot::PackedInt32Array terrain;
    godot::PackedByteArray shapes;
    godot::PackedByteArray flags;
    godot::PackedByteArray symbols; // 1 グリッドあたり fg_color, fg_char, bg_color, bg_char の 4 バイト
    godot::PackedByteArray object_tvals;
    godot::PackedByteArray object_symbols; // 1 グリッドあたり床アイテムの color, char の 2 バイト (無ければ 0)
    // Original32 のタイルを使っているときだけ: 1 グリッドあたり背景 (地形)・床アイテムのタイルの番号 (無ければ -1)
    const auto with_tiles = (catalog != nullptr) && original_tiles::is_enabled();
    godot::PackedInt32Array tiles;
    if (with_tiles) {
        tiles.resize(count * 2);
    }
    terrain.resize(count);
    object_tvals.resize(count);
    object_symbols.resize(count * 2);
    shapes.resize(count);
    flags.resize(count);
    symbols.resize(count * 4);
    for (int64_t i = 0; i < count; ++i) {
        const auto index = indices ? static_cast<size_t>((*indices)[static_cast<size_t>(i)]) : static_cast<size_t>(i);
        const auto &grid = world.grids[index];
        terrain.set(i, grid.terrain_id);
        shapes.set(i, static_cast<uint8_t>(grid.shape));
        flags.set(i, grid.flags);
        symbols.set(i * 4, grid.fg_color);
        symbols.set(i * 4 + 1, grid.fg_char);
        symbols.set(i * 4 + 2, grid.bg_color);
        symbols.set(i * 4 + 3, grid.bg_char);
        object_tvals.set(i, grid.object_tval);
        object_symbols.set(i * 2, grid.object_color);
        object_symbols.set(i * 2 + 1, grid.object_char);
        if (with_tiles) {
            tiles.set(i * 2, original32_tile_index(catalog, DisplaySymbol(grid.bg_color, static_cast<char>(grid.bg_char))));
            const auto has_object = grid.object_char != 0;
            tiles.set(i * 2 + 1, has_object ? original32_tile_index(catalog, DisplaySymbol(grid.object_color, static_cast<char>(grid.object_char))) : -1);
        }
    }
    if (with_tiles) {
        d["tiles"] = tiles;
    }

    d["terrain"] = terrain;
    d["object_tvals"] = object_tvals;
    d["object_symbols"] = object_symbols;
    d["shapes"] = shapes;
    d["flags"] = flags;
    d["symbols"] = symbols;
}

/*!
 * @param catalog Original32 の追加画像の状態 (Godot のメインスレッドが持つもの)。Original32 でなければ nullptr
 */
godot::Dictionary make_world_snapshot_dict(const GodotWorldSnapshot &snapshot, const original_tiles::CatalogState *catalog, const std::vector<int32_t> *indices)
{
    const auto &world = *snapshot.world;
    godot::Dictionary d;
    d["version"] = static_cast<int64_t>(snapshot.version);
    d["floor_version"] = static_cast<int64_t>(snapshot.floor_version);
    d["full"] = indices == nullptr;
    d["width"] = world.width;
    d["height"] = world.height;
    d["dungeon_id"] = world.dungeon_id;
    d["dun_level"] = world.dun_level;
    d["is_wild_mode"] = world.is_wild_mode;
    const auto floor_kind = describe_observed_floor_kind(world.floor_kind);
    d["floor_kind"] = godot::String::utf8(floor_kind.data(), static_cast<int>(floor_kind.size()));
    d["player_x"] = world.player_pos.x;
    d["player_y"] = world.player_pos.y;
    d["player_light_radius"] = world.player_light_radius;
    d["player_blind"] = world.player_blind;
    d["player_hallucinated"] = world.player_hallucinated;
    if (indices) {
        godot::PackedInt32Array packed_indices;
        packed_indices.resize(static_cast<int64_t>(indices->size()));
        for (size_t i = 0; i < indices->size(); ++i) {
            packed_indices.set(static_cast<int64_t>(i), (*indices)[i]);
        }
        d["indices"] = packed_indices;
    }
    pack_observed_grids(d, catalog, world, indices);

    godot::Array creatures;
    for (const auto &creature : world.creatures) {
        creatures.push_back(observed_creature_to_dict(creature, original32_foreground_tile_index(catalog, world, creature.pos)));
    }
    d["creatures"] = creatures;
    d["player_tile"] = original32_foreground_tile_index(catalog, world, world.player_pos);
    return d;
}
}

godot::Dictionary HengbandGame::get_player_status()
{
    const auto snap = player_status_get_snapshot();
    if (!snap.is_valid) {
        return godot::Dictionary();
    }
    return snapshot_to_dict(snap);
}

const original_tiles::CatalogState *HengbandGame::original32_catalog() const
{
    const auto *tiles = term_data_[0].tile_layer;
    return tiles ? tiles->get_original32_catalog() : nullptr;
}

godot::Dictionary HengbandGame::get_world_snapshot()
{
    const auto snapshot = world_snapshot_get();
    if (!snapshot.world) {
        return godot::Dictionary();
    }

    return make_world_snapshot_dict(snapshot, original32_catalog(), nullptr);
}

godot::Dictionary HengbandGame::get_world_snapshot_changes(int64_t since_version)
{
    const auto snapshot = world_snapshot_get();
    if (!snapshot.world) {
        return godot::Dictionary();
    }

    // 基準の版がフロアを作り直す前なら、差分ではなく全体を返す
    if ((since_version <= 0) || (static_cast<uint64_t>(since_version) < snapshot.floor_version)) {
        return make_world_snapshot_dict(snapshot, original32_catalog(), nullptr);
    }

    std::vector<int32_t> indices;
    const auto &grid_versions = *snapshot.grid_versions;
    for (size_t i = 0; i < grid_versions.size(); ++i) {
        if (grid_versions[i] > static_cast<uint64_t>(since_version)) {
            indices.push_back(static_cast<int32_t>(i));
        }
    }

    return make_world_snapshot_dict(snapshot, original32_catalog(), &indices);
}

godot::Dictionary HengbandGame::get_original32_atlas()
{
    godot::Dictionary d;
    auto *tiles = term_data_[0].tile_layer;
    if (!tiles || !tiles->is_original32()) {
        return d;
    }
    const auto texture = tiles->get_original32_texture_array();
    if (!texture.is_valid()) {
        return d;
    }
    d["texture"] = texture;
    d["columns"] = original_tiles::COLUMNS;
    d["page_rows"] = GodotTileLayer::get_original32_page_rows();
    return d;
}

godot::Color HengbandGame::get_term_color(int color_idx) const
{
    return term_color_to_godot(static_cast<uint8_t>(color_idx & 0x7F));
}

godot::Array HengbandGame::get_terrain_catalog()
{
    godot::Array array;
    if (!is_game_started()) {
        return array;
    }

    for (const auto &entry : build_terrain_catalog()) {
        godot::Dictionary d;
        d["id"] = entry.id;
        d["tag"] = godot::String::utf8(entry.tag.c_str());
        d["name"] = sys_string_to_godot(entry.name);
        d["shape"] = static_cast<int>(entry.shape);
        d["symbol"] = entry.symbol_char != 0 ? godot::String::chr(static_cast<char32_t>(static_cast<unsigned char>(entry.symbol_char))) : godot::String();
        d["symbol_color"] = entry.symbol_color;
        d["traits"] = to_packed_string_array(entry.traits);
        array.push_back(d);
    }
    return array;
}

godot::Array HengbandGame::get_dungeon_catalog()
{
    godot::Array array;
    if (!is_game_started()) {
        return array;
    }

    for (const auto &entry : build_dungeon_catalog()) {
        godot::Dictionary d;
        d["id"] = entry.id;
        d["tag"] = godot::String::utf8(entry.tag.c_str());
        d["name"] = sys_string_to_godot(entry.name);
        d["traits"] = to_packed_string_array(entry.traits);
        array.push_back(d);
    }
    return array;
}

void HengbandGame::set_world_snapshot_verify(bool verify)
{
    world_snapshot_set_verify(verify);
}

int64_t HengbandGame::get_world_snapshot_verify_mismatches() const
{
    return static_cast<int64_t>(world_snapshot_get_verify_mismatches());
}

void HengbandGame::_notification(int p_what)
{
    // WM_CLOSE_REQUEST ではゲームスレッドを強制停止しない。
    // main.gd 側がキューに Ctrl+X を注入して Hengband にセーブ＆終了させ、
    // godot_quit_aux が tree->quit() を呼ぶことで自然終了する。

    if (p_what == NOTIFICATION_EXIT_TREE) {
        // ノードがシーンツリーから取り除かれる直前にスレッドを安全に終了させる。
        // 通常は godot_quit_aux → tree->quit() の流れでゲームスレッドが
        // 既に終了しているため、ここでは即座に返る。
        if (input_handler_) {
            input_handler_->request_stop();
        }
        if (game_thread_.is_valid() && game_thread_->is_started()) {
            game_thread_->wait_to_finish();
        }
        // スレッド停止後に全ターミナル参照を無効化する。
        // LayoutRoot / TerminalPane は HengbandGame より後に解放されるが、
        // ゲームスレッドが停止しているため queue_redraw 等の呼び出しは発生しない。
        for (auto &td : term_data_) {
            td.terminal = nullptr;
            td.tile_layer = nullptr;
        }
        for (auto &root : sub_window_roots_) {
            root = nullptr;
        }
    }
}

bool HengbandGame::is_japanese()
{
#ifdef JP
    return true;
#else
    return false;
#endif
}

godot::String HengbandGame::get_version_string()
{
    return sys_string_to_godot(AngbandVersion{}.build_expression(VersionExpression::FULL));
}

bool HengbandGame::is_game_started() const
{
    return game_thread_.is_valid() && game_thread_->is_started();
}

void HengbandGame::start_game(const String &lib_path, const String &save_path)
{
    if (game_thread_.is_valid() && game_thread_->is_started()) {
        return; // 既に起動中
    }

    // lib_path が空の場合は実行ファイルの隣の lib/ を使う
    String resolved_lib;
    if (lib_path.is_empty()) {
        const String exe = OS::get_singleton()->get_executable_path();
        resolved_lib = exe.get_base_dir().path_join("lib");
    } else {
        resolved_lib = lib_path;
    }

    game_thread_.instantiate();
    game_thread_->start(
        Callable(this, "_game_thread_func").bind(resolved_lib, save_path),
        Thread::PRIORITY_NORMAL);
}

/// ゲームスレッド本体 (Godot Thread から呼ばれる)
void HengbandGame::_game_thread_func(String lib_path, String save_path)
{
    const auto lib_fs = godot_string_to_path(lib_path);
    const auto save_fs = godot_string_to_path(save_path);
    run_game_thread(lib_fs, save_fs);
}

void HengbandGame::set_game_font(const Ref<Font> &font, int size)
{
    font_ = font;
    font_size_ = size;
    // 既に _ready() で初期化済みのターミナルにも反映する
    for (auto &td : term_data_) {
        if (td.terminal && font_.is_valid()) {
            td.terminal->set_terminal_font(font_, font_size_);
        }
    }

    // タイルモードが有効な場合、フォント変更後のセルサイズをタイルレイヤーに反映する
    auto *tiles = term_data_[0].tile_layer;
    auto *term0 = term_data_[0].terminal;
    if (use_graphics && tiles && term0) {
        const int tw = term0->get_cell_width();
        const int th = term0->get_cell_height();
        if (tw > 0 && th > 0) {
            tiles->set_tile_size(tw, th);
        }
    }
    // Original32 のタイルの上に描く文字も端末と同じフォントにする
    if (tiles && font_.is_valid()) {
        tiles->set_glyph_font(font_, font_size_);
    }
}

void HengbandGame::set_bigtile_enabled(bool enabled)
{
    auto *tiles = term_data_[0].tile_layer;
    if (tiles) {
        tiles->set_bigtile(enabled);
    }
    apply_bigtile_mode(enabled);
}

void HengbandGame::set_tile_rendering_enabled(bool enabled)
{
    auto &td0 = term_data_[0];
    if (td0.tile_layer) {
        if (!enabled) {
            td0.tile_layer->clear_all();
        }
        td0.tile_layer->set_visible(enabled);
    }
    // use_graphics / ANGBAND_GRAF / higher_pict / reset_visuals を一括設定
    apply_tile_mode(enabled);
}

bool HengbandGame::load_tileset(const String &tileset_path,
    const String &mask_path,
    int cell_w, int cell_h,
    const String &graf_name)
{
    // メインターミナルの TileLayer にタイルセットを読み込む
    // tile_w / tile_h はフォントサイズに合わせる（cell_w と同じ値でよい）
    auto *tiles = term_data_[0].tile_layer;
    if (!tiles) {
        return false;
    }
    // 描画先サイズはフォントが決定するターミナルのセルサイズに合わせる
    const auto *term = term_data_[0].terminal;
    const int tile_w = (term && term->get_cell_width() > 0) ? term->get_cell_width() : cell_w;
    const int tile_h = (term && term->get_cell_height() > 0) ? term->get_cell_height() : cell_h;

    const bool ok = tiles->load_tileset(
        tileset_path.utf8().get_data(),
        mask_path.utf8().get_data(),
        cell_w, cell_h, tile_w, tile_h);

    if (ok) {
        // 旧タイルセットの描画バッファを先にクリアする。
        // テクスチャ差し替え後に古い座標データで queue_redraw が走ると
        // 旧座標 × 新テクスチャで黒く描画されてしまうため。
        tiles->clear_all();
        tiles->set_visible(true);
        // graf_name 未指定の場合は "old" (8x8) をデフォルトとする。
        // utf8().get_data() は一時 CharString を指すため、std::string に格納して
        // 呼び出し中はポインタが有効であることを保証する。
        const std::string gname = graf_name.is_empty() ? "old" : graf_name.utf8().get_data();
        apply_tile_mode(true, gname.c_str());
    }
    return ok;
}

bool HengbandGame::load_original32(const String &image_path)
{
    auto *tiles = term_data_[0].tile_layer;
    if (!tiles) {
        return false;
    }

    // 描画先の大きさは 8×8 / 16×16 と同じく端末のセルの大きさに合わせる
    if (const auto *term = term_data_[0].terminal; term && (term->get_cell_width() > 0) && (term->get_cell_height() > 0)) {
        tiles->set_tile_size(term->get_cell_width(), term->get_cell_height());
    }
    if (!tiles->load_original32(image_path.utf8().get_data())) {
        return false;
    }
    // 追加画像の状態は地図の記号を作るゲームスレッドで公開する (apply_tile_mode() の通知で反映される)
    request_original32_catalog(*tiles->get_original32_catalog());

    if (font_.is_valid()) {
        tiles->set_glyph_font(font_, font_size_);
    }
    tiles->clear_all();
    tiles->set_visible(true);
    apply_tile_mode(true, "original32");
    return true;
}

void HengbandGame::setup_terminal(int idx, GodotTerminal *term,
    GodotTileLayer *tiles, int cols, int rows)
{
    auto &td = term_data_[idx];
    td.terminal = term;
    td.tile_layer = tiles;
    td.cols = cols;
    td.rows = rows;

    if (term) {
        term->set_grid_size(cols, rows);
    }
    if (tiles) {
        tiles->set_grid_size(cols, rows);
    }

    term_type *t = &td.t;
    term_init(t, cols, rows, 256);
    t->soft_cursor = true;
    t->attr_blank = 1; // TERM_WHITE
    t->char_blank = ' ';
    t->init_hook = term_init_godot;
    t->nuke_hook = term_nuke_godot;
    t->text_hook = term_text_godot;
    t->wipe_hook = term_wipe_godot;
    t->curs_hook = term_curs_godot;
    t->pict_hook = term_pict_godot;
    t->request_hook = term_request_godot;
    t->resize_hook = term_resize_hook_godot;
    t->data = static_cast<vptr>(&td);

    if (idx < HENGBAND_TERM_COUNT) {
        angband_terms[idx] = t;
    }
}

void HengbandGame::set_sub_window_visible(int idx, bool visible)
{
    if (idx < 0 || idx >= HENGBAND_TERM_COUNT) {
        return;
    }
    auto *root = sub_window_roots_[idx];
    if (root) {
        root->set_visible(visible);
    }
    // TileLayer も同期
    auto *tiles = term_data_[idx].tile_layer;
    if (tiles) {
        tiles->set_visible(visible);
    }
}

void HengbandGame::register_terminal(int idx, Object *term_obj, Object *tile_obj)
{
    if (idx < 0 || idx >= HENGBAND_TERM_COUNT) {
        return;
    }
    auto *term = Object::cast_to<GodotTerminal>(term_obj);
    auto *tiles = Object::cast_to<GodotTileLayer>(tile_obj);
    if (!term) {
        return;
    }

    auto &td = term_data_[idx];
    td.terminal = term;
    td.tile_layer = tiles;
    sub_window_roots_[idx] = term;

    // 既存のグリッドサイズでノードを初期化する
    term->set_grid_size(td.cols, td.rows);
    if (tiles) {
        tiles->set_grid_size(td.cols, td.rows);
    }

    // フォントを適用する
    if (font_.is_valid()) {
        term->set_terminal_font(font_, font_size_);
    }

    // メインターミナルはアクティブにする
    if (idx == 0) {
        term_activate(&td.t);
    }
}

void HengbandGame::unregister_terminal(int idx)
{
    if (idx <= 0 || idx >= HENGBAND_TERM_COUNT) {
        return; // idx=0 (メイン) は解除しない
    }
    auto &td = term_data_[idx];
    td.terminal = nullptr;
    td.tile_layer = nullptr;
    sub_window_roots_[idx] = nullptr;
}

void HengbandGame::set_sub_window_size(int idx, int cols, int rows)
{
    if (idx < 0 || idx >= HENGBAND_TERM_COUNT) {
        return;
    }
    auto &td = term_data_[idx];
    if (cols <= 0 || rows <= 0) {
        return;
    }
    td.cols = cols;
    td.rows = rows;
    if (td.terminal) {
        td.terminal->set_grid_size(cols, rows);
    }
    if (td.tile_layer) {
        td.tile_layer->set_grid_size(cols, rows);
    }
    // z-term 側の配列はゲームスレッドが読み書きしているので、ゲーム中はゲームスレッドに頼む
    if (is_game_started()) {
        request_term_resize(&td.t, cols, rows);
        return;
    }
    term_type *saved = game_term;
    term_activate(&td.t);
    term_resize(cols, rows);
    if (saved) {
        term_activate(saved);
    }
}

void HengbandGame::save_window_layout(const String &path)
{
    Ref<ConfigFile> cfg;
    cfg.instantiate();

    for (int i = 0; i < HENGBAND_TERM_COUNT; ++i) {
        const std::string section = "window" + std::to_string(i);
        const String sec(section.c_str());

        auto *root = sub_window_roots_[i];
        cfg->set_value(sec, "visible", root ? root->is_visible() : (i == 0));
        cfg->set_value(sec, "cols", term_data_[i].cols);
        cfg->set_value(sec, "rows", term_data_[i].rows);
    }
    cfg->save(path);
}

void HengbandGame::load_window_layout(const String &path)
{
    Ref<ConfigFile> cfg;
    cfg.instantiate();
    if (cfg->load(path) != Error::OK) {
        return;
    }

    for (int i = 0; i < HENGBAND_TERM_COUNT; ++i) {
        const std::string section = "window" + std::to_string(i);
        const String sec(section.c_str());

        const bool visible = cfg->get_value(sec, "visible", i == 0);
        const int cols = cfg->get_value(sec, "cols", 80);
        const int rows = cfg->get_value(sec, "rows", 24);
        const int pos_x = cfg->get_value(sec, "pos_x", 0);
        const int pos_y = cfg->get_value(sec, "pos_y", 0);

        set_sub_window_visible(i, visible);
        if (cols > 0 && rows > 0) {
            set_sub_window_size(i, cols, rows);
        }
        auto *root = sub_window_roots_[i];
        if (root) {
            root->set_position(Vector2(static_cast<float>(pos_x),
                static_cast<float>(pos_y)));
        }
    }
}

void HengbandGame::fit_term_to_viewport(const Vector2i &viewport_size)
{
    auto *term0 = term_data_[0].terminal;
    if (!term0) {
        return;
    }
    const int cell_w = term0->get_cell_width();
    const int cell_h = term0->get_cell_height();
    if (cell_w <= 0 || cell_h <= 0) {
        return;
    }
    const int cols = std::max(10, viewport_size.x / cell_w);
    int rows = std::max(3, viewport_size.y / cell_h);
#ifdef GODOT_RICH_UI
    // 底部ステータス行 (ROW_SPEED=-1, ROW_DUNGEON=-2, ROW_DAY=-3) を
    // Godot StatusPanel に移したため terminal 0 の行数を 3 行削減する。
    // これによりマップ描画領域が拡大する。
    static constexpr int GODOT_RICH_UI_BOTTOM_ROWS = 3;
    rows = std::max(3, rows - GODOT_RICH_UI_BOTTOM_ROWS);
#endif
    set_sub_window_size(0, cols, rows);
}

namespace {
/// セーブデータに書かれた文字列を Godot の String にする。
/// セーブデータは書いたゲームのシステムの文字コード (EUC-JP / Shift_JIS / ASCII) で書かれ、
/// どれかはセーブデータに記録されている (CharacterSummary::character_encoding)。
/// 通常のローダ (load-util.cpp の rd_string()) と同じく、記録の文字コードからこのゲームの
/// システムの文字コードへ直してから UTF-8 にする (Windows の日本語版で Unix の EUC-JP のセーブデータを読む場合など)。
godot::String save_string_to_godot(const std::string &s, uint8_t encoding)
{
#ifdef JP
    // 記録の文字コード (旧版の EUC-JP / Shift_JIS、または UTF-8) から内部の文字コード (UTF-8) へ直す。
    // 読めないバイトは '?' に置き換える (ローダの rd_string() と同じ)。
    const auto sys_str = legacy_to_sys_replacing_invalid(s, static_cast<CharacterEncoding>(encoding));
    return sys_string_to_godot(sys_str);
#else
    (void)encoding;
    return godot::String::utf8(s.c_str());
#endif
}

/// 種族・職業・性格の名前 (範囲外なら空)
godot::String race_title(int prace)
{
    if ((prace < 0) || (prace >= MAX_RACES)) {
        return {};
    }

    return sys_string_to_godot(race_info[prace].title.string());
}

godot::String class_title(int pclass)
{
    const auto it = class_info.find(static_cast<PlayerClassType>(pclass));
    if ((pclass < 0) || (it == class_info.end())) {
        return {};
    }

    return sys_string_to_godot(it->second.title.string());
}

godot::String personality_title(int ppersonality)
{
    if ((ppersonality < 0) || (ppersonality >= MAX_PERSONALITIES)) {
        return {};
    }

    return sys_string_to_godot(personality_info[ppersonality].title.string());
}
}

Array HengbandGame::scan_save_files(const String &lib_path)
{
    const auto lib_fs = godot_string_to_path(lib_path);
    const auto save_dir = lib_fs / "save";

    const auto summaries = hengband_godot::scan_save_files(save_dir);

    Array result;
    for (const auto &s : summaries) {
        Dictionary d;
        d["path"] = path_to_godot_string(s.path); // wstring → Godot String
        // 名前はセーブデータから読む。読めなかったときはファイル名を出す
        d["name"] = s.char_name.empty() ? path_to_godot_string(s.path.stem()) : save_string_to_godot(s.char_name, s.character_encoding);
        d["file"] = path_to_godot_string(s.path.filename());
        d["level"] = s.level;
        d["prace"] = s.prace;
        d["pclass"] = s.pclass;
        d["ppersonality"] = s.ppersonality;
        d["race"] = race_title(s.prace);
        d["class"] = class_title(s.pclass);
        d["personality"] = personality_title(s.ppersonality);
        d["play_time"] = s.play_time_sec;
        d["savefile_version"] = static_cast<int64_t>(s.savefile_version);
        result.append(d);
    }
    return result;
}

void HengbandGame::_bind_methods()
{
    ClassDB::bind_method(D_METHOD("start_game", "lib_path", "save_path"), &HengbandGame::start_game);
    ClassDB::bind_method(D_METHOD("set_game_font", "font", "size"),
        &HengbandGame::set_game_font);
    ClassDB::bind_method(
        D_METHOD("load_tileset", "tileset_path", "mask_path", "cell_w", "cell_h", "graf_name"),
        &HengbandGame::load_tileset);
    ClassDB::bind_method(D_METHOD("load_original32", "image_path"), &HengbandGame::load_original32);
    ClassDB::bind_method(D_METHOD("get_original32_atlas"), &HengbandGame::get_original32_atlas);
    ClassDB::bind_method(
        D_METHOD("set_sub_window_visible", "idx", "visible"),
        &HengbandGame::set_sub_window_visible);
    ClassDB::bind_method(
        D_METHOD("set_sub_window_size", "idx", "cols", "rows"),
        &HengbandGame::set_sub_window_size);
    ClassDB::bind_method(
        D_METHOD("save_window_layout", "path"),
        &HengbandGame::save_window_layout);
    ClassDB::bind_method(
        D_METHOD("load_window_layout", "path"),
        &HengbandGame::load_window_layout);
    ClassDB::bind_method(
        D_METHOD("fit_term_to_viewport", "viewport_size"),
        &HengbandGame::fit_term_to_viewport);
    ClassDB::bind_method(
        D_METHOD("scan_save_files", "lib_path"),
        &HengbandGame::scan_save_files);
    ClassDB::bind_method(
        D_METHOD("set_tile_rendering_enabled", "enabled"),
        &HengbandGame::set_tile_rendering_enabled);
    ClassDB::bind_method(
        D_METHOD("set_bigtile_enabled", "enabled"),
        &HengbandGame::set_bigtile_enabled);
    ClassDB::bind_method(D_METHOD("is_game_started"), &HengbandGame::is_game_started);
    ClassDB::bind_static_method("HengbandGame", D_METHOD("is_japanese"), &HengbandGame::is_japanese);
    ClassDB::bind_static_method("HengbandGame", D_METHOD("get_version_string"), &HengbandGame::get_version_string);
    ClassDB::bind_method(
        D_METHOD("_game_thread_func", "lib_path", "save_path"),
        &HengbandGame::_game_thread_func);
    ClassDB::bind_method(
        D_METHOD("register_terminal", "idx", "term_obj", "tile_obj"),
        &HengbandGame::register_terminal);
    ClassDB::bind_method(
        D_METHOD("unregister_terminal", "idx"),
        &HengbandGame::unregister_terminal);
    ClassDB::bind_method(
        D_METHOD("get_player_status"),
        &HengbandGame::get_player_status);

    // シグナル: ゲームターン更新時にプレイヤーステータスを通知する
    // 引数: status (Dictionary) - get_player_status() と同じキー構成
    ADD_SIGNAL(MethodInfo("player_status_changed",
        PropertyInfo(Variant::DICTIONARY, "status")));

    // 座標・方向で指定する入力 (#9296)
    ClassDB::bind_method(D_METHOD("travel_to", "x", "y"), &HengbandGame::travel_to);
    ClassDB::bind_method(D_METHOD("target_grid", "x", "y"), &HengbandGame::target_grid);
    ClassDB::bind_method(D_METHOD("walk", "dir"), &HengbandGame::walk);
    ClassDB::bind_method(D_METHOD("has_pending_point_intent"), &HengbandGame::has_pending_point_intent);

    // ステータス画面のダンプ (C コマンドの画面)
    ClassDB::bind_method(D_METHOD("set_character_sheet_enabled", "enabled"), &HengbandGame::set_character_sheet_enabled);
    ClassDB::bind_method(D_METHOD("get_character_sheet"), &HengbandGame::get_character_sheet);
    ADD_SIGNAL(MethodInfo("character_sheet_changed", PropertyInfo(Variant::INT, "version")));

    // 持ち物・装備・メッセージのウィンドウ
    ClassDB::bind_method(D_METHOD("set_item_windows_enabled", "enabled"), &HengbandGame::set_item_windows_enabled);
    ClassDB::bind_method(D_METHOD("get_inventory"), &HengbandGame::get_inventory);
    ClassDB::bind_method(D_METHOD("get_messages"), &HengbandGame::get_messages);
    // シグナル: 持ち物・装備が変わった / メッセージが増えた (有効時のみ)
    ADD_SIGNAL(MethodInfo("inventory_changed", PropertyInfo(Variant::INT, "version")));
    ADD_SIGNAL(MethodInfo("messages_changed", PropertyInfo(Variant::INT, "version")));

    // 表示用のゲームイベント (#9295)
    ClassDB::bind_method(
        D_METHOD("set_game_events_enabled", "enabled"),
        &HengbandGame::set_game_events_enabled);
    ClassDB::bind_method(
        D_METHOD("is_game_events_enabled"),
        &HengbandGame::is_game_events_enabled);
    // シグナル: そのフレームまでに起きた表示用のゲームイベント (有効時のみ)
    // 引数: events (Array[Dictionary]) - 古い順
    ADD_SIGNAL(MethodInfo("game_events",
        PropertyInfo(Variant::ARRAY, "events")));

    // 画面の状態 (#9294)
    ClassDB::bind_method(
        D_METHOD("get_screen_state"),
        &HengbandGame::get_screen_state);
    // シグナル: 画面の状態 (地図・プロンプト・ターゲット選択・メニュー・全画面) が変わった
    // 引数: state (Dictionary) - get_screen_state() と同じキー構成
    ADD_SIGNAL(MethodInfo("screen_state_changed",
        PropertyInfo(Variant::DICTIONARY, "state")));

    // ワールドスナップショット (観測可能ワールドモデル、#9292)
    ClassDB::bind_method(
        D_METHOD("set_world_snapshot_enabled", "enabled"),
        &HengbandGame::set_world_snapshot_enabled);
    ClassDB::bind_method(
        D_METHOD("is_world_snapshot_enabled"),
        &HengbandGame::is_world_snapshot_enabled);
    ClassDB::bind_method(
        D_METHOD("get_world_snapshot"),
        &HengbandGame::get_world_snapshot);
    ClassDB::bind_method(
        D_METHOD("get_terrain_catalog"),
        &HengbandGame::get_terrain_catalog);
    ClassDB::bind_method(
        D_METHOD("get_dungeon_catalog"),
        &HengbandGame::get_dungeon_catalog);
    ClassDB::bind_method(
        D_METHOD("get_term_color", "color_idx"),
        &HengbandGame::get_term_color);
    ClassDB::bind_method(
        D_METHOD("get_world_snapshot_changes", "since_version"),
        &HengbandGame::get_world_snapshot_changes);
    ClassDB::bind_method(
        D_METHOD("set_world_snapshot_verify", "verify"),
        &HengbandGame::set_world_snapshot_verify);
    ClassDB::bind_method(
        D_METHOD("get_world_snapshot_verify_mismatches"),
        &HengbandGame::get_world_snapshot_verify_mismatches);

    // シグナル: ワールドスナップショットが更新された (有効時のみ)
    // 引数: version (int) - get_world_snapshot() の "version" と同じ値
    ADD_SIGNAL(MethodInfo("world_snapshot_changed",
        PropertyInfo(Variant::INT, "version")));
}

// ---------------------------------------------------------------------------
// GDExtension エントリポイント
// ---------------------------------------------------------------------------

void initialize_hengband_module(ModuleInitializationLevel p_level)
{
    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
        return;
    }
    ClassDB::register_class<GodotTerminal>();
    ClassDB::register_class<GodotTileLayer>();
    ClassDB::register_class<GodotInputHandler>();
    ClassDB::register_class<GodotAudioManager>();
    ClassDB::register_class<HengbandGame>();
}

void uninitialize_hengband_module(ModuleInitializationLevel p_level)
{
    if (p_level != MODULE_INITIALIZATION_LEVEL_SCENE) {
        return;
    }
}

extern "C" {

GDExtensionBool GDE_EXPORT hengband_gdextension_init(
    GDExtensionInterfaceGetProcAddress p_get_proc_address,
    const GDExtensionClassLibraryPtr p_library,
    GDExtensionInitialization *r_initialization)
{
    godot::GDExtensionBinding::InitObject init_obj(p_get_proc_address, p_library, r_initialization);
    init_obj.register_initializer(initialize_hengband_module);
    init_obj.register_terminator(uninitialize_hengband_module);
    init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
    return init_obj.init();
}

} // extern "C"
