/*!
 * @file godot-tile-layer.cpp
 * @brief Godot タイル描画レイヤー実装
 */

#include "main-godot/godot-tile-layer.h"

#include "main-godot/term-color-map.h"
#include "view/actor-readability.h"
#include "view/original-monster-catalog.h"
#include "view/original-symbol-tiles.h"
#include "view/original-tiles.h"

#include <algorithm>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/rect2i.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector2i.hpp>

using namespace godot;
using namespace hengband_godot;

namespace {
/// Original32 のタイルの画像上の大きさ (画素)
constexpr int ORIGINAL32_TILE_SIZE = 32;

/// Original32 の画像を分けるテクスチャ 1 枚あたりのタイルの行数。
/// 画像は追加のモンスター画像まで含めると高さが 2 万画素を超え、Godot のテクスチャの上限 (16384) に収まらない
constexpr int ORIGINAL32_PAGE_ROWS = 256;

/// タイルの上に描く文字の縁取りの太さ (画素)
constexpr int ORIGINAL32_GLYPH_OUTLINE = 2;
}

// ---------------------------------------------------------------------------
// マスク合成
// ---------------------------------------------------------------------------

Ref<Image> GodotTileLayer::apply_mask(Ref<Image> src, Ref<Image> mask)
{
    // src を RGBA8 に変換
    if (src->get_format() != Image::FORMAT_RGBA8) {
        src->convert(Image::FORMAT_RGBA8);
    }
    if (mask->get_format() != Image::FORMAT_RGBA8) {
        mask->convert(Image::FORMAT_RGBA8);
    }

    const int w = src->get_width();
    const int h = src->get_height();
    const int mw = mask->get_width();
    const int mh = mask->get_height();

    // ピクセル単位でアルファ合成:
    //   マスクが白(bright) → 透明, 黒 → 不透明
    //   alpha = 255 - mask_gray
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (x >= mw || y >= mh) {
                break;
            }
            const Color m = mask->get_pixel(x, y);
            // グレースケール輝度 (0.0〜1.0)
            const float gray = m.get_luminance();
            Color p = src->get_pixel(x, y);
            p.a = 1.0f - gray; // 白=透明, 黒=不透明
            src->set_pixel(x, y, p);
        }
    }
    return src;
}

// ---------------------------------------------------------------------------
// GodotTileLayer 実装
// ---------------------------------------------------------------------------

void GodotTileLayer::_ready()
{
    // ピクセルアートタイルにバイリニア補間がかかると色が薄く・グレー混じりになるため
    // ニアレストネイバーフィルタを使用する
    set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
    resize_grid();
}

void GodotTileLayer::_draw()
{
    if (!is_tileset_loaded()) {
        return;
    }

    // グリッドのスナップショットを取得
    std::vector<TileCell> snapshot;
    int snap_cols, snap_rows;
    {
        std::lock_guard<std::mutex> lock(grid_mutex_);
        snapshot = grid_;
        snap_cols = cols_;
        snap_rows = rows_;
    }

    // bigtile モード時は描画先幅を2倍にする (Windows版 tw2 *= 2 相当)
    const int draw_w = bigtile_ ? tile_w_ * 2 : tile_w_;

    for (int y = 0; y < snap_rows; ++y) {
        for (int x = 0; x < snap_cols; ++x) {
            const auto &cell = snapshot[y * snap_cols + x];
            if (!cell.valid) {
                continue;
            }
            if (original32_) {
                draw_original32_cell(x, y, cell, draw_w);
                continue;
            }
            // AF_BIGTILE2 (0xf0) は右半分ダミーセル — 描画スキップ
            if ((cell.fg_row & 0xF0) == 0xF0) {
                continue;
            }
            draw_one_tile(x * tile_w_, y * tile_h_, cell.bg_row, cell.bg_col, draw_w);
            if (cell.fg_row != cell.bg_row || cell.fg_col != cell.bg_col) {
                draw_one_tile(x * tile_w_, y * tile_h_, cell.fg_row, cell.fg_col, draw_w);
            }
        }
    }
}

void GodotTileLayer::draw_one_tile(int dst_x, int dst_y,
    uint8_t row, uint8_t col, int dst_w)
{
    const Rect2 dst(
        static_cast<float>(dst_x),
        static_cast<float>(dst_y),
        static_cast<float>(dst_w),
        static_cast<float>(tile_h_));

    const Rect2 src(
        static_cast<float>(col * cell_w_),
        static_cast<float>(row * cell_h_),
        static_cast<float>(cell_w_),
        static_cast<float>(cell_h_));

    draw_texture_rect_region(texture_, dst, src);
}

void GodotTileLayer::draw_original32_tile(const Rect2 &dst, int column, int row)
{
    const auto page = static_cast<size_t>(row / ORIGINAL32_PAGE_ROWS);
    if ((column < 0) || (row < 0) || (page >= original32_pages_.size())) {
        return;
    }
    const auto &texture = original32_pages_[page];
    const auto source_y = (row % ORIGINAL32_PAGE_ROWS) * ORIGINAL32_TILE_SIZE;
    const auto source_x = column * ORIGINAL32_TILE_SIZE;
    if ((source_x + ORIGINAL32_TILE_SIZE > texture->get_width()) || (source_y + ORIGINAL32_TILE_SIZE > texture->get_height())) {
        return;
    }
    const Rect2 src(static_cast<float>(source_x), static_cast<float>(source_y), static_cast<float>(ORIGINAL32_TILE_SIZE), static_cast<float>(ORIGINAL32_TILE_SIZE));
    draw_texture_rect_region(texture, dst, src);
}

/*!
 * @details 端末版 (X11 の game_term_pict_original32_x11()) と同じ順で描く。
 * 黒で塗ってから背景 (地形) のタイルを描き、前景がモンスターの追加画像か、文字でなく背景と違う記号ならそのタイルを重ねる。
 * 前景が文字の記号なら、タイルの代わりに実際のフォントで縁取り付きの文字を描く
 */
void GodotTileLayer::draw_original32_cell(int x, int y, const TileCell &cell, int dst_w)
{
    const DisplaySymbol foreground(cell.fg_attr, cell.fg_char);
    const DisplaySymbol background(cell.bg_attr, cell.bg_char);
    // 2 倍幅のタイルの右半分は、左半分のセルで描いている
    if (original_tiles::is_bigtile_continuation(foreground)) {
        return;
    }

    const Rect2 dst(static_cast<float>(x * tile_w_), static_cast<float>(y * tile_h_), static_cast<float>(dst_w), static_cast<float>(tile_h_));
    draw_rect(dst, Color(0, 0, 0));
    if (const auto source = original_tiles::tile_source(background, original32_catalog_)) {
        draw_original32_tile(dst, source->column, source->row);
    }

    const auto is_catalog_monster = original32_catalog_.monster_catalog_available && original_tiles::decode_monster_catalog_tile(foreground).has_value();
    const auto glyph_color = is_catalog_monster ? tl::optional<int>{} : original_tiles::decode_glyph_color(foreground);
    if (is_catalog_monster || (!glyph_color && (foreground != background))) {
        if (const auto source = original_tiles::tile_source(foreground, original32_catalog_)) {
            draw_original32_tile(dst, source->column, source->row);
        }
    }

    if (!glyph_color || !glyph_font_.is_valid()) {
        return;
    }

    const auto text = String::chr(static_cast<char32_t>(static_cast<unsigned char>(cell.fg_char) & 0x7f));
    const auto ascent = static_cast<float>(glyph_font_->get_ascent(glyph_font_size_));
    const auto descent = static_cast<float>(glyph_font_->get_descent(glyph_font_size_));
    const Vector2 pos(dst.position.x, dst.position.y + (dst.size.y - (ascent + descent)) / 2.0f + ascent);
    draw_string_outline(glyph_font_, pos, text, HORIZONTAL_ALIGNMENT_CENTER, dst.size.x, glyph_font_size_, ORIGINAL32_GLYPH_OUTLINE, Color(0, 0, 0));
    draw_string(glyph_font_, pos, text, HORIZONTAL_ALIGNMENT_CENTER, dst.size.x, glyph_font_size_, term_color_to_godot(static_cast<uint8_t>(*glyph_color)));
}

bool GodotTileLayer::load_original32(const std::string &image_path)
{
    Ref<Image> image = Image::load_from_file(image_path.c_str());
    if (!image.is_valid() || image->is_empty()) {
        return false;
    }
    if (image->get_format() != Image::FORMAT_RGBA8) {
        image->convert(Image::FORMAT_RGBA8);
    }

    const auto width = image->get_width();
    const auto height = image->get_height();
    const auto data = image->get_data();
    const auto *rgba = data.ptr();
    std::vector<uint32_t> pixels(static_cast<size_t>(width) * static_cast<size_t>(height));
    for (size_t i = 0; i < pixels.size(); ++i) {
        pixels[i] = (static_cast<uint32_t>(rgba[i * 4]) << 16) | (static_cast<uint32_t>(rgba[i * 4 + 1]) << 8) | static_cast<uint32_t>(rgba[i * 4 + 2]);
    }

    // 端末版と同じく、追加の画像の有無を決めてからモンスターとプレイヤーの画像を見やすく補正する。
    // 補正できないのは Original32 の画像でないものなので、それまでの表示のままにする。
    // 追加画像の状態はゲームスレッドが地図の記号を作るのに使っているので、ここでは手元で求めるだけにし、
    // ゲームスレッドへは呼出元が request_original32_catalog() で渡す (失敗しても元の状態に触れない)
    auto catalog = original_tiles::detect_catalog_state(width, height);
    if (!original_tiles::make_image_readable(pixels, width, height, catalog)) {
        return false;
    }

    // 透過色 (マゼンタ) は透明にする。アクターやアイテムのタイルはそのまま地形の上に重ねられ、
    // 地形のタイルは先に黒で塗った上に描く。画像全体で透明にするので、地形のタイルにマゼンタの画素が
    // あるとそこは黒く見える (端末版は地形を透過なしで描くのでマゼンタのまま)
    std::vector<Ref<ImageTexture>> pages;
    std::vector<Ref<Image>> page_images;
    const auto page_height = ORIGINAL32_PAGE_ROWS * ORIGINAL32_TILE_SIZE;
    for (auto top = 0; top < height; top += page_height) {
        const auto rows = std::min(page_height, height - top);
        PackedByteArray page_data;
        page_data.resize(static_cast<int64_t>(width) * rows * 4);
        auto *out = page_data.ptrw();
        for (auto y = 0; y < rows; ++y) {
            for (auto x = 0; x < width; ++x) {
                const auto pixel = pixels[static_cast<size_t>(top + y) * width + x] & 0x00ffffffU;
                auto *dst = &out[(static_cast<size_t>(y) * width + x) * 4];
                dst[0] = static_cast<uint8_t>(pixel >> 16);
                dst[1] = static_cast<uint8_t>(pixel >> 8);
                dst[2] = static_cast<uint8_t>(pixel);
                dst[3] = pixel == original_tiles::ACTOR_TRANSPARENT ? 0 : 255;
            }
        }
        const auto page = Image::create_from_data(width, rows, false, Image::FORMAT_RGBA8, page_data);
        pages.push_back(ImageTexture::create_from_image(page));
        page_images.push_back(page);
    }

    original32_pages_ = std::move(pages);
    original32_page_images_ = std::move(page_images);
    original32_catalog_ = std::move(catalog);
    original32_array_.unref();
    original32_ = true;
    cell_w_ = ORIGINAL32_TILE_SIZE;
    cell_h_ = ORIGINAL32_TILE_SIZE;
    call_deferred("queue_redraw");
    return true;
}

int GodotTileLayer::get_original32_page_rows()
{
    return ORIGINAL32_PAGE_ROWS;
}

Ref<Texture2DArray> GodotTileLayer::get_original32_texture_array()
{
    if (!original32_ || original32_page_images_.empty()) {
        return Ref<Texture2DArray>();
    }
    if (original32_array_.is_valid()) {
        return original32_array_;
    }

    // テクスチャ配列の層は全て同じ大きさでなければならないので、最後の (短い) 層は透明で埋める
    const auto width = original32_page_images_.front()->get_width();
    const auto height = ORIGINAL32_PAGE_ROWS * ORIGINAL32_TILE_SIZE;
    TypedArray<Image> layers;
    for (const auto &page : original32_page_images_) {
        if (page->get_height() == height) {
            layers.push_back(page);
            continue;
        }
        const auto padded = Image::create_empty(width, height, false, Image::FORMAT_RGBA8);
        padded->blit_rect(page, Rect2i(0, 0, page->get_width(), page->get_height()), Vector2i(0, 0));
        layers.push_back(padded);
    }

    Ref<Texture2DArray> array;
    array.instantiate();
    if (array->create_from_images(layers) != OK) {
        return Ref<Texture2DArray>();
    }
    original32_array_ = array;
    return original32_array_;
}

void GodotTileLayer::set_glyph_font(const Ref<Font> &font, int font_size)
{
    glyph_font_ = font;
    glyph_font_size_ = font_size;
    call_deferred("queue_redraw");
}

bool GodotTileLayer::load_tileset(const std::string &tileset_path,
    const std::string &mask_path,
    int cell_w, int cell_h,
    int tile_w, int tile_h)
{
    cell_w_ = cell_w;
    cell_h_ = cell_h;
    tile_w_ = tile_w;
    tile_h_ = tile_h;

    // タイルセット画像を読み込む
    Ref<Image> img = Image::load_from_file(tileset_path.c_str());
    if (!img.is_valid()) {
        return false;
    }

    // マスクを適用する
    if (!mask_path.empty()) {
        Ref<Image> mask_img = Image::load_from_file(mask_path.c_str());
        if (mask_img.is_valid()) {
            img = apply_mask(img, mask_img);
        }
    } else {
        // マスクなし: RGB → RGBA (α=1.0 で不透明)
        if (img->get_format() != Image::FORMAT_RGBA8) {
            img->convert(Image::FORMAT_RGBA8);
        }
    }

    texture_ = ImageTexture::create_from_image(img);
    if (texture_.is_valid()) {
        original32_ = false;
        original32_pages_.clear();
        original32_page_images_.clear();
        original32_array_.unref();
    }
    return texture_.is_valid();
}

void GodotTileLayer::set_tile_size(int tw, int th)
{
    tile_w_ = tw;
    tile_h_ = th;
    call_deferred("queue_redraw");
}

void GodotTileLayer::set_bigtile(bool enabled)
{
    bigtile_ = enabled;
    call_deferred("queue_redraw");
}

void GodotTileLayer::set_grid_size(int cols, int rows)
{
    if (cols == cols_ && rows == rows_) {
        return;
    }
    cols_ = cols;
    rows_ = rows;
    resize_grid();
    call_deferred("queue_redraw");
}

void GodotTileLayer::draw_tiles(int x, int y, int n,
    const uint8_t *ap, const char *cp,
    const uint8_t *tap, const char *tcp)
{
    {
        std::lock_guard<std::mutex> lock(grid_mutex_);
        for (int i = 0; i < n; ++i) {
            const int col = x + i;
            if (col >= cols_ || y >= rows_) {
                break;
            }
            auto &cell = grid_[cell_idx(col, y)];
            cell.fg_row = ap[i] & 0x7F;
            cell.fg_col = static_cast<uint8_t>(cp[i]) & 0x7F;
            cell.bg_row = tap[i] & 0x7F;
            cell.bg_col = static_cast<uint8_t>(tcp[i]) & 0x7F;
            cell.fg_attr = ap[i];
            cell.fg_char = cp[i];
            cell.bg_attr = tap[i];
            cell.bg_char = tcp[i];
            cell.valid = true;

            // bigtile 時はこのタイルを 2 列幅で描画するため、右隣の継続セルに
            // 残った古いタイルを無効化して二重描画を防ぐ。z-term は右半分セル
            // (AF_BIGTILE2) を pict_hook に送らずスキップするため、ここで明示的に
            // クリアしないと前フレームのタイルが残って崩れる。
            // (同じ呼出内で右隣が実タイルになる非 bigtile バッチでは、次の反復で
            //  上書きされるため安全)
            if (bigtile_) {
                const int cont = col + 1;
                if (cont < cols_) {
                    grid_[cell_idx(cont, y)].valid = false;
                }
            }
        }
    }
    call_deferred("queue_redraw");
}

void GodotTileLayer::wipe_tiles(int x, int y, int n)
{
    {
        std::lock_guard<std::mutex> lock(grid_mutex_);
        for (int i = 0; i < n && (x + i) < cols_; ++i) {
            grid_[cell_idx(x + i, y)].valid = false;
        }
    }
    call_deferred("queue_redraw");
}

void GodotTileLayer::clear_all()
{
    {
        std::lock_guard<std::mutex> lock(grid_mutex_);
        for (auto &cell : grid_) {
            cell.valid = false;
        }
    }
    call_deferred("queue_redraw");
}

void GodotTileLayer::resize_grid()
{
    std::lock_guard<std::mutex> lock(grid_mutex_);
    grid_.assign(static_cast<size_t>(cols_ * rows_), TileCell{});
}

void GodotTileLayer::_bind_methods()
{
    // load_tileset は C++ 側 (HengbandGame) からのみ呼ばれるため bind 不要
    // (std::string は GDExtension 型システム外)
    ClassDB::bind_method(D_METHOD("set_grid_size", "cols", "rows"),
        &GodotTileLayer::set_grid_size);
    ClassDB::bind_method(D_METHOD("clear_all"),
        &GodotTileLayer::clear_all);
    ClassDB::bind_method(D_METHOD("is_tileset_loaded"),
        &GodotTileLayer::is_tileset_loaded);
    ClassDB::bind_method(D_METHOD("get_cell_width"),
        &GodotTileLayer::get_cell_width);
    ClassDB::bind_method(D_METHOD("get_cell_height"),
        &GodotTileLayer::get_cell_height);
}
