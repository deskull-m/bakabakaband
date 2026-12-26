/*!
 * @file original-player-tiles.h
 * @brief 元のタイルでのプレイヤーのタイルの選び方
 */

#pragma once

#include "player-info/class-types.h"
#include "player/player-sex.h"
#include "util/enum-converter.h"
#include "view/display-symbol.h"
#include <tl/optional.hpp>

class CreatureEntity;

namespace original_tiles {
constexpr auto PLAYER_ROW = 103;
constexpr auto PLAYER_BASE_ROW = 295;
// Original32 の PNG が持つプレイヤー画像は変愚本家の 29 職業 × 男女 2 種ぶん。
// bakabakaband は職業 (41) と性別 (SEX_NONE 追加で 5) を増やしているが、PNG のレイアウトは
// 本家のまま固定なので、カタログの寸法は本家の値で固定し、増えた職業・性別は画像なし (ASCII) に落とす。
constexpr auto PLAYER_CATALOG_CLASSES = 29;
constexpr auto PLAYER_CATALOG_SEXES = 2;
constexpr auto PLAYER_ICONS = PLAYER_CATALOG_CLASSES * PLAYER_CATALOG_SEXES;
constexpr auto PLAYER_COLORS = 16;
constexpr auto PLAYER_TILES = PLAYER_ICONS * PLAYER_COLORS;
static_assert(PLAYER_ICONS == 58);
static_assert(PLAYER_ROW + (PLAYER_TILES + 127) / 128 <= 0x70);
int player_tile_index(PlayerClassType player_class, player_sex sex);
DisplaySymbol player_tile_symbol(int icon, int color);
tl::optional<int> decode_player_tile(DisplaySymbol symbol);
DisplaySymbol player_symbol(const CreatureEntity &player, DisplaySymbol fallback);
}
