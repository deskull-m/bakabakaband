/*!
 * @file main-win-term-hook.cpp
 * @brief セル描画以外のターミナルフック
 */

#include "main-win/main-win-term-hook.h"
#include "core/visuals-reseter.h"
#include "game-option/runtime-arguments.h"
#include "game-option/special-options.h"
#include "io/screen-util.h"
#include "locale/language-switcher.h"
#include "main-win/main-win-bg.h"
#include "main-win/main-win-music.h"
#include "main-win/main-win-sound.h"
#include "main-win/main-win-state.h"
#include "main-win/main-win-term-window.h"
#include "main-win/main-win-term.h"
#include "main-win/main-win-wndproc.h"
#include "system/player-type-definition.h"
#include "term/gameterm.h"
#include "term/term-color-types.h"
#include "term/z-util.h"
#include "util/angband-files.h"
#include "util/enum-converter.h"
#include "util/png-displayer.h"
#include "view/map-tile-layout.h"
#include "view/original-tiles.h"
#include "world/world.h"

/*!
 * @brief Windows版ユーザ設定項目実装部(実装必須) /Interact with the User
 */
static errr term_user_win(int n)
{
    (void)n;
    return 0;
}

/*!
 * @brief ゲームの色テーブルから、描画に使う色を作る
 */
void refresh_color_table()
{
    AngbandTermColors::get_instance().refresh();
}

/*!
 * @brief グラフィクスのモード変更
 */
void change_graphics_mode(GraphicsMode mode)
{
    GraphicsMode ret = Graphics::get_instance().change_graphics(mode);
    if (ret != mode) {
        plog(_("グラフィクスを初期化できません!", "Cannot initialize graphics!"));
    }
    arg_graphics = static_cast<byte>(ret);
    use_graphics = (arg_graphics > 0);
    if (ret == GraphicsMode::ORIGINAL_TERRAIN && original_tiles::double_map_size) {
        arg_bigtile = use_bigtile = true;
    }
}

/*!
 * @brief React to global changes
 */
static errr term_request_win_react(CreatureEntity &creature)
{
    refresh_color_table();

    const byte current_mode = static_cast<byte>(Graphics::get_instance().get_mode());
    const auto was_zoomed = current_mode == enum2i(GraphicsMode::ORIGINAL_TERRAIN) && original_tiles::double_map_size && use_bigtile;
    if (current_mode != arg_graphics) {
        change_graphics_mode(static_cast<GraphicsMode>(arg_graphics));
        reset_visuals(creature);
    }
    const auto now_zoomed = Graphics::get_instance().get_mode() == GraphicsMode::ORIGINAL_TERRAIN && original_tiles::double_map_size && use_bigtile;
    if (was_zoomed != now_zoomed && AngbandWorld::get_instance().character_dungeon) {
        auto *previous = game_term;
        term_activate(&data[0].t);
        resize_map();
        term_activate(previous);
    }

    for (int i = 0; i < MAX_TERM_DATA; i++) {
        term_data *td = &data[i];
        if ((td->cols != td->t.wid) || (td->rows != td->t.hgt)) {
            rebuild_term(td);
        }
    }

    return 0;
}

/*!
 * @brief Hack -- clear the screen
 * @details
 * Make this more efficient
 */
static errr term_request_win_clear()
{
    term_data *td = (term_data *)(game_term->data);

    RECT rc;
    GetClientRect(td->w, &rc);

    HDC hdc = td->get_hdc();
    SetBkColor(hdc, RGB(0, 0, 0));
    SelectObject(hdc, td->font_id);
    ExtTextOut(hdc, 0, 0, ETO_OPAQUE, &rc, NULL, 0, NULL);

    auto &wallpaper = AngbandWallpaper::get_instance();
    if (wallpaper.get_mode() != BackgroundMode::NONE) {
        rc.left = 0;
        rc.top = 0;
        wallpaper.draw(hdc, rc);
    }

    if (td == &data[0]) {
        draw_png_images(hdc, rc);
    }

    td->refresh();
    return 0;
}

/*!
 * @brief Hack -- make a noise
 */
static errr term_request_win_noise()
{
    MessageBeep(MB_ICONASTERISK);
    return 0;
}

/*!
 * @brief Hack -- make a sound
 */
static errr term_request_win_sound(int v)
{
    if (!use_sound) {
        return 1;
    }
    return AngbandSound::get_instance().play(v, SOUND_VOLUME_TABLE[arg_sound_volume_table_index]);
}

/*!
 * @brief Hack -- play a music
 */
static bool term_request_win_music(int n, int v)
{
    if (!use_music) {
        return false;
    }

    return AngbandMusic::get_instance().play(n, v);
}

/*!
 * @brief Hack -- play a music matches a situation
 */
static bool term_request_win_scene(int v)
{
    // TODO 場面に合った壁紙変更対応
    if (!use_music) {
        return false;
    }

    AngbandMusic::get_instance().play_scene(v);
    return true;
}

/*!
 * @brief Delay for "x" milliseconds
 */
static int term_request_win_delay(int v)
{
    Sleep(v);
    return 0;
}

/*!
 * @brief Do a "special thing"
 * @todo z-termに影響があるのでPlayerTypeの追加は保留
 */
static errr term_request_win(TerminalRequest tr, int value)
{
    switch (tr) {
    case TerminalRequest::NOISE: {
        return term_request_win_noise();
    }
    case TerminalRequest::FRESH: {
        term_data *td = (term_data *)(game_term->data);
        if (td->w) {
            UpdateWindow(td->w);
        }
        return 0;
    }
    case TerminalRequest::MUSIC_BASIC:
    case TerminalRequest::MUSIC_DUNGEON:
    case TerminalRequest::MUSIC_QUEST:
    case TerminalRequest::MUSIC_TOWN:
    case TerminalRequest::MUSIC_MONSTER: {
        return term_request_win_music(enum2i(tr), value) ? 0 : 1;
    }
    case TerminalRequest::MUSIC_MUTE:
        AngbandMusic::get_instance().stop();
        return 0;
    case TerminalRequest::SCENE: {
        return term_request_win_scene(value) ? 0 : 1;
    }
    case TerminalRequest::SOUND: {
        return term_request_win_sound(value);
    }
    case TerminalRequest::BORED: {
        return term_request_win_event(0);
    }
    case TerminalRequest::EVENT: {
        return term_request_win_event(value);
    }
    case TerminalRequest::FLUSH: {
        return term_request_win_flush();
    }
    case TerminalRequest::CLEAR: {
        return term_request_win_clear();
    }
    case TerminalRequest::REACT: {
        return term_request_win_react(PlayerType::get_instance());
    }
    case TerminalRequest::DELAY: {
        return term_request_win_delay(value);
    }
    // このフロントエンドでは扱わない。未対応は 1 を返す。
    case TerminalRequest::SHAPE:
    case TerminalRequest::FROSH:
    case TerminalRequest::ALIVE:
    case TerminalRequest::LEVEL:
        return 1;
    }

    return 1;
}

/*!
 * @brief Create and initialize a "term_data" given a title
 */
void term_data_link(term_data *td)
{
    term_type *t = &td->t;
    term_init(t, td->cols, td->rows, FILE_READ_BUFF_SIZE);
    t->soft_cursor = true;
    t->higher_pict = true;
    t->attr_blank = TERM_WHITE;
    t->char_blank = ' ';
    t->user_hook = term_user_win;
    t->request_hook = term_request_win;
    t->curs_hook = term_curs_win;
    t->bigcurs_hook = term_bigcurs_win;
    t->wipe_hook = term_wipe_win;
    t->text_hook = term_text_win;
    t->pict_hook = term_pict_win;
    t->data = (vptr)(td);
}
