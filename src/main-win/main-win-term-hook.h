#pragma once
/*!
 * @file main-win-term-hook.h
 * @brief セル描画以外のターミナルフック
 */

#include "main-win/graphics-mode.h"

struct term_data;

//! オリジナル地形の倍寸法が、ビッグタイルを強制するか
class OriginalTerrainBigtile {
public:
    /*!
     * @brief グラフィクスのモードと倍寸法を覚える
     * @param mode 変更後のモード
     * @param double_size original_tiles::double_map_size
     */
    OriginalTerrainBigtile(const GraphicsMode mode, const bool double_size)
        : tile_mode(mode)
        , double_map_size(double_size)
    {
    }

    /*!
     * @brief ビッグタイルを強制するか
     * @return オリジナル地形で、倍寸法のとき true
     */
    bool forces_bigtile() const
    {
        return this->tile_mode == GraphicsMode::ORIGINAL_TERRAIN && this->double_map_size;
    }

private:
    GraphicsMode tile_mode;
    bool double_map_size;
};

void refresh_color_table();
void change_graphics_mode(GraphicsMode mode);
void term_data_link(term_data *td);
