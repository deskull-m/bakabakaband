#pragma once

#ifdef WINDOWS
#include <string>

struct HDC__;
struct tagRECT;

/*!
 * @brief 画像の縦方向配置
 */
enum class PngVAlign {
    TOP, //!< 上揃え
    CENTER, //!< 中央揃え
    BOTTOM //!< 下揃え
};

/*!
 * @brief 画像の横方向配置
 */
enum class PngHAlign {
    LEFT, //!< 左揃え
    CENTER, //!< 中央揃え
    RIGHT //!< 右揃え
};

/*!
 * @brief PNG画像を、メインウィンドウの文字の背景として登録する
 * @details 登録したら画面全体を描き直す
 * @param png_file_path 表示するPNGファイルのパス
 * @param v_align 縦方向の配置（デフォルト：中央）
 * @param h_align 横方向の配置（デフォルト：中央）
 * @param x_offset 横方向のオフセット（ピクセル、デフォルト：0）
 * @param y_offset 縦方向のオフセット（ピクセル、デフォルト：0）
 * @return 成功した場合true、失敗した場合false
 */
bool register_png_image(const std::string &png_file_path,
    PngVAlign v_align = PngVAlign::CENTER,
    PngHAlign h_align = PngHAlign::CENTER,
    int x_offset = 0,
    int y_offset = 0);

/*!
 * @brief PNG画像の登録を解除する
 * @details 登録されていれば、画像を消すために画面全体を描き直す
 * @param png_file_path 削除するPNGファイルのパス
 */
void unregister_png_image(const std::string &png_file_path);

/*!
 * @brief 登録されているPNG画像があるかを返す
 */
bool has_png_images();

/*!
 * @brief 登録されている全てのPNG画像のうち、指定した範囲に入る部分を描く
 * @details 文字の背景にするため、背景を塗った後、文字を描く前に呼び出す
 * @param hdc 描画先 (メインウィンドウのオフスクリーン)
 * @param rect 描く範囲
 */
void draw_png_images(HDC__ *hdc, const tagRECT &rect);

#endif // WINDOWS
