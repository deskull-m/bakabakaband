/*!
 * @file terrain-service.cpp
 * @brief 地形定義と表示設定の明暗を、それぞれのリポジトリ経由で作る
 */

#include "system/terrain/terrain-service.h"
#include "grid/lighting-colors-table.h"
#include "system/terrain/terrain-configs.h"
#include "system/terrain/terrain-definition.h"
#include "system/terrain/terrain-list.h"

namespace {
/*!
 * @brief 文字表示の明暗を、標準の文字色から作る
 * @param symbols 作り直すシンボル
 */
void reset_lighting_ascii(TerrainSymbols &symbols)
{
    const auto color_standard = symbols[F_LIT_STANDARD].color;
    const auto character_standard = symbols[F_LIT_STANDARD].character;
    symbols[F_LIT_LITE].color = lighting_colours[color_standard & 0x0f][0];
    symbols[F_LIT_DARK].color = lighting_colours[color_standard & 0x0f][1];
    for (auto i = F_LIT_NS_BEGIN; i < F_LIT_MAX; i++) {
        symbols[i].character = character_standard;
    }
}

/*!
 * @brief タイル表示の明暗を、標準の記号から作る
 * @param symbols 作り直すシンボル
 */
void reset_lighting_graphics(TerrainSymbols &symbols)
{
    const auto color_standard = symbols[F_LIT_STANDARD].color;
    const auto character_standard = symbols[F_LIT_STANDARD].character;
    for (auto i = F_LIT_NS_BEGIN; i < F_LIT_MAX; i++) {
        symbols[i].color = color_standard;
    }

    symbols[F_LIT_LITE].character = character_standard + 2;
    symbols[F_LIT_DARK].character = character_standard + 1;
}

/*!
 * @brief 標準の表示シンボルから、明るいときと暗いときのシンボルを作る
 * @param symbols 作り直すシンボル
 */
void apply_lighting(TerrainSymbols &symbols)
{
    if (symbols[F_LIT_STANDARD].is_ascii_graphics()) {
        reset_lighting_ascii(symbols);
        return;
    }

    reset_lighting_graphics(symbols);
}
}

/*!
 * @brief 定義の表示シンボルの明暗を、標準から作り直す
 * @param terrain_id 地形ID。定義は TerrainList から取る
 * @details 地形 JSON の初期化でだけ呼ぶ。プレイ中に定義を書き換えると、JSON の内容とずれる。
 */
void TerrainService::apply_defined_lighting(short terrain_id)
{
    auto &definition = TerrainList::get_instance().get_terrain(terrain_id);
    apply_lighting(definition.symbol_definitions);
}

/*!
 * @brief 設定した表示シンボルの明暗を、その標準から作り直す
 * @param terrain_id 地形ID。設定は TerrainConfigs から取る
 */
void TerrainService::apply_configured_lighting(short terrain_id)
{
    auto &config = TerrainConfigs::get_instance().get_config(terrain_id);
    apply_lighting(config.get_symbols());
}
