#pragma once

/*!
 * @brief ダンジョンの最深層 / Maximum dungeon level.
 * @details
 * The player can never reach this level
 * in the dungeon, and this value is used for various calculations
 * involving object and monster creation.  It must be at least 100.
 * Setting it below 128 may prevent the creation of some objects.
 */
constexpr int MAX_DEPTH = 128;

/*!
 * @brief 基本的なブロック数単位(垂直方向)
 * Number of grids in each block (vertically) Probably hard-coded to 11
 */
constexpr int BLOCK_HGT = 11;

/*!
 * @brief 基本的なブロック数単位(水平方向)
 * Number of grids in each block (horizontally) Probably hard-coded to 11
 */
constexpr int BLOCK_WID = 11;

/*!
 * @brief 表示上の基本的なブロック単位(垂直方向、PANEL_HGTの倍数で設定すること)
 * Number of grids used to display the dungeon (vertically). Must be a multiple of 11, probably hard-coded to 22.
 */
constexpr int SCREEN_HGT = 3;

/*!
 * @brief 表示上の基本的なブロック単位(水平方向、PANEL_WIDの倍数で設定すること)
 * Number of grids used to display the dungeon (horizontally). Must be a multiple of 33, probably hard-coded to 66.
 */
constexpr int SCREEN_WID = 3;

/*!
 * @brief 表示上のダンジョンの最大垂直サイズ(SCREEN_HGTの3倍が望ましい)
 * Maximum dungeon height in grids, must be a multiple of SCREEN_HGT, probably hard-coded to SCREEN_HGT * 3.
 */
constexpr int MAX_HGT = 242;

/*!
 * @brief 表示上のダンジョンの最大水平サイズ(SCREEN_WIDの3倍が望ましい)
 * Maximum dungeon width in grids, must be a multiple of SCREEN_WID, probably hard-coded to SCREEN_WID * 3.
 */
constexpr int MAX_WID = 242;

/*!
 * @brief ダンジョンフロアの最大縦サイズ
 * @details 街・荒野は MAX_HGT をそのまま使う (lib/edit/towns/ の街マップが
 * ちょうど 242x242 で書かれており、wild.cpp が floor.height = MAX_HGT を直接
 * 代入するため MAX_HGT 自体は下げられない)。一方ダンジョンフロアは広すぎると
 * ランダムクエストの対象やダンジョンの主を探すのが苦痛になるので、
 * level_gen() だけが参照する別の上限をここに持つ。
 * SCREEN_HGT の倍数にすること。
 */
constexpr int MAX_DUNGEON_HGT = 132;

/*!
 * @brief ダンジョンフロアの最大横サイズ
 * @details 意味と制約は MAX_DUNGEON_HGT と同じ。SCREEN_WID の倍数にすること。
 */
constexpr int MAX_DUNGEON_WID = 132;

/*! @brief 汎用ダンジョン最小縦倍率 */
constexpr int MIN_HGT_MULTIPLE = 15;

/*! @brief 汎用ダンジョン最小横倍率 */
constexpr int MIN_WID_MULTIPLE = 15;

/*! @brief 大型ダンジョン生成率(1/N) */
constexpr int LARGE_DUNGEON_RATE = 4;

/*!
 * @brief アリーナ闘技場 (挑戦時) のフロアの横幅
 * @details SCREEN_WID の倍数にすること。闘技場は中央から縦横 15 マスの範囲に作る。
 */
constexpr int ARENA_WID = 33;

/*!
 * @brief アリーナ闘技場 (挑戦時) のフロアの縦幅
 * @details SCREEN_HGT の倍数にすること。
 */
constexpr int ARENA_HGT = 33;

/*!
 * @brief モンスター闘技場 (カジノ) のフロアの横幅
 * @details SCREEN_WID の倍数にすること。左右に厚さ 18 マスの観客席の壁を置くため、
 * 闘技場は中央から左右 32 マスの範囲に作る (間に幅 29 マスの試合場が残る)。
 */
constexpr int MELEE_ARENA_WID = 69;

/*!
 * @brief モンスター闘技場 (カジノ) のフロアの縦幅
 * @details SCREEN_HGT の倍数にすること。闘技場は中央から上下 15 マスの範囲に作る。
 */
constexpr int MELEE_ARENA_HGT = 33;
