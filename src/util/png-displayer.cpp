/*!
 * @file png-displayer.cpp
 * @brief PNG画像表示機能の実装
 */

#include "util/png-displayer.h"

#if defined(WINDOWS) && defined(USE_GODOT)

// Godot (GDExtension) ビルドではネイティブ Windows ウィンドウ (HWND) を持たず、
// main-win.cpp (get_main_window_hwnd 等) もリンクから除外されるため、GDI+ による
// 直接描画は提供できない。タイトル等の画像表示は Godot 側のシーンが担うので、
// ここでは no-op スタブを提供してリンクエラーを回避する。
bool register_png_image(const std::string &, PngVAlign, PngHAlign, int, int)
{
    return false;
}

void unregister_png_image(const std::string &)
{
}

bool has_png_images()
{
    return false;
}

void draw_png_images(HDC__ *, const tagRECT &)
{
}

#elif defined(WINDOWS)
#include "main-win/main-win-utils.h"
#include "term/z-term.h"
#include <gdiplus.h>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <windows.h>

#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

using namespace Gdiplus;

// 画像情報構造体
struct PngImageInfo {
    std::shared_ptr<Bitmap> image;
    PngVAlign v_align;
    PngHAlign h_align;
    int x_offset;
    int y_offset;
};

// GDI+初期化状態
static ULONG_PTR g_gdiplusToken = 0;
static bool g_gdiplus_initialized = false;

// 登録されている画像のマップ（ファイルパス -> 画像情報）
static std::map<std::string, PngImageInfo> g_registered_images;

/*!
 * @brief GDI+を初期化する
 */
static void ensure_gdiplus_initialized()
{
    if (!g_gdiplus_initialized) {
        GdiplusStartupInput gdiplusStartupInput;
        if (GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, nullptr) == Ok) {
            g_gdiplus_initialized = true;
        }
    }
}

/*!
 * @brief 画像の左端の座標を求める
 */
static int calc_image_x(const PngImageInfo &info, int client_width, int image_width)
{
    switch (info.h_align) {
    case PngHAlign::CENTER:
        return (client_width - image_width) / 2 + info.x_offset;
    case PngHAlign::RIGHT:
        return client_width - image_width + info.x_offset;
    case PngHAlign::LEFT:
        break;
    }
    return info.x_offset;
}

/*!
 * @brief 画像の上端の座標を求める
 */
static int calc_image_y(const PngImageInfo &info, int client_height, int image_height)
{
    switch (info.v_align) {
    case PngVAlign::CENTER:
        return (client_height - image_height) / 2 + info.y_offset;
    case PngVAlign::BOTTOM:
        return client_height - image_height + info.y_offset;
    case PngVAlign::TOP:
        break;
    }
    return info.y_offset;
}

/*!
 * @brief PNG画像を、メインウィンドウの文字の背景として登録する
 * @param png_file_path 表示するPNGファイルのパス
 * @param v_align 縦方向の配置（デフォルト：中央）
 * @param h_align 横方向の配置（デフォルト：中央）
 * @param x_offset 横方向のオフセット（ピクセル、デフォルト：0）
 * @param y_offset 縦方向のオフセット（ピクセル、デフォルト：0）
 * @return 成功した場合true、失敗した場合false
 */
bool register_png_image(const std::string &png_file_path,
    PngVAlign v_align,
    PngHAlign h_align,
    int x_offset,
    int y_offset)
{
    if (!get_main_window_hwnd()) {
        // ウィンドウがまだ作成されていない場合
        return false;
    }

    // GDI+を初期化
    ensure_gdiplus_initialized();
    if (!g_gdiplus_initialized) {
        return false;
    }

    // PNG画像を読み込み
    int size_needed = MultiByteToWideChar(CP_UTF8, 0, png_file_path.c_str(), -1, nullptr, 0);
    if (size_needed <= 0) {
        return false;
    }

    std::wstring wstr_path(size_needed, 0);
    MultiByteToWideChar(CP_UTF8, 0, png_file_path.c_str(), -1, &wstr_path[0], size_needed);

    auto image = std::make_shared<Bitmap>(wstr_path.c_str());
    if (image->GetLastStatus() != Ok) {
        return false;
    }

    g_registered_images[png_file_path] = { std::move(image), v_align, h_align, x_offset, y_offset };
    term_redraw();
    return true;
}

/*!
 * @brief PNG画像の登録を解除する
 * @param png_file_path 削除するPNGファイルのパス
 */
void unregister_png_image(const std::string &png_file_path)
{
    if (g_registered_images.erase(png_file_path) > 0) {
        term_redraw();
    }
}

/*!
 * @brief 登録されているPNG画像があるかを返す
 */
bool has_png_images()
{
    return !g_registered_images.empty();
}

/*!
 * @brief 登録されている全てのPNG画像のうち、指定した範囲に入る部分を描く
 * @param hdc 描画先 (メインウィンドウのオフスクリーン)
 * @param rect 描く範囲
 */
void draw_png_images(HDC hdc, const RECT &rect)
{
    if (g_registered_images.empty()) {
        return;
    }

    RECT client{};
    GetClientRect(get_main_window_hwnd(), &client);

    Graphics graphics(hdc);
    graphics.SetClip(Rect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top));
    for (const auto &[path, info] : g_registered_images) {
        const auto width = static_cast<int>(info.image->GetWidth());
        const auto height = static_cast<int>(info.image->GetHeight());
        const auto x = calc_image_x(info, client.right, width);
        const auto y = calc_image_y(info, client.bottom, height);
        graphics.DrawImage(info.image.get(), x, y, width, height);
    }
}

#endif // WINDOWS
