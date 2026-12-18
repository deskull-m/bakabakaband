#include "term/screen-processor.h"
#include "io/input-key-acceptor.h"
#include "locale/japanese.h"
#include "locale/multibyte-char.h"
#include "term/gameterm.h"
#include "term/term-color-types.h"
#include "term/z-term.h"
#include "view/display-messages.h"
#include "view/display-symbol.h"
#include "world/world.h"
#include <algorithm>
#include <memory>

/*
 * Hack -- prevent "accidents" in "screen_save()" or "screen_load()"
 */
static int screen_depth = 0;

/*!
 * @brief メイン画面の全体を消したときの、重ねた画面の深さ (0 なら消していない)
 * @details 画面の状態の判定 (view/screen-state.h) で、重ねた画面が一覧を地図の上に重ねたものか、
 * 画面全体を使う表示 (キャラクター情報など) かを見分けるのに使う。表示の判定にだけ使い、ゲームの進行には使わない
 */
static int main_screen_cleared_depth = 0;

/*!
 * @brief 地図の上に重ねる前 (最初の screen_save()) のメイン画面 (set_main_screen_overlay_tracking() が有効のときだけ覚える)
 */
static bool main_screen_overlay_tracking = false;
static std::unique_ptr<term_win> main_screen_before_overlay;

/*
 * Move the cursor
 */
void move_cursor(int row, int col)
{
    term_gotoxy(col, row);
}

/*
 * Flush all input chars.  Actually, remember the flush,
 * and do a "special flush" before the next "inkey()".
 *
 * This is not only more efficient, but also necessary to make sure
 * that various "inkey()" codes are not "lost" along the way.
 */
void flush(void)
{
    inkey_xtra = true;
}

/*
 * Save the screen, and increase the "icky" depth.
 *
 * This function must match exactly one call to "screen_load()".
 */
void screen_save()
{
    msg_erase();

    term_save();

    auto &world = AngbandWorld::get_instance();
    world.character_icky_depth++;
    screen_depth++;

    // 最初に重ねる直前のメイン画面 (地図) を覚えておき、重ねた部分の範囲を求められるようにする
    if (main_screen_overlay_tracking && (world.character_icky_depth == 1) && (game_term != nullptr) && (game_term == angband_terms[0])) {
        main_screen_before_overlay = game_term->scr->clone();
    }

    // 新しく重ねた画面はまだ消していない (同じ深さで以前に消した印は、閉じた画面のもの)
    if (main_screen_cleared_depth >= world.character_icky_depth) {
        main_screen_cleared_depth = 0;
    }
}

/*
 * Load the screen, and decrease the "icky" depth.
 *
 * This function must match exactly one call to "screen_save()".
 */
void screen_load(ScreenLoadOptType opt)
{
    msg_erase();
    auto &world = AngbandWorld::get_instance();
    switch (opt) {
    case ScreenLoadOptType::ONE:
        term_load(false);
        world.character_icky_depth--;
        screen_depth--;
        break;
    case ScreenLoadOptType::ALL:
        term_load(true);
        world.character_icky_depth -= static_cast<byte>(screen_depth);
        screen_depth = 0;
        break;
    default:
        break;
    }

    // 消した画面を閉じたら、消した印も外す
    if (main_screen_cleared_depth > world.character_icky_depth) {
        main_screen_cleared_depth = 0;
    }

    if (world.character_icky_depth == 0) {
        main_screen_before_overlay.reset();
    }
}

void set_main_screen_overlay_tracking(bool enabled)
{
    main_screen_overlay_tracking = enabled;
    if (!enabled) {
        main_screen_before_overlay.reset();
    }
}

tl::optional<ScreenRegion> calc_screen_overlay_region(const term_win &base, const term_win &current, int first_row)
{
    if ((base.a.size() != current.a.size()) || base.a.empty() || (base.a[0].size() != current.a[0].size())) {
        return tl::nullopt;
    }

    const auto height = static_cast<int>(current.a.size());
    const auto width = static_cast<int>(current.a[0].size());
    auto min_x = width;
    auto min_y = height;
    auto max_x = -1;
    auto max_y = -1;
    for (auto y = std::max(0, first_row); y < height; y++) {
        for (auto x = 0; x < width; x++) {
            if ((base.a[y][x] == current.a[y][x]) && (base.c[y][x] == current.c[y][x])) {
                continue;
            }

            min_x = std::min(min_x, x);
            min_y = std::min(min_y, y);
            max_x = std::max(max_x, x);
            max_y = std::max(max_y, y);
        }
    }

    if (max_x < 0) {
        return tl::nullopt;
    }

    return ScreenRegion{ min_x, min_y, max_x - min_x + 1, max_y - min_y + 1 };
}

tl::optional<ScreenRegion> calc_main_screen_overlay_region()
{
    if (!main_screen_before_overlay || (AngbandWorld::get_instance().character_icky_depth == 0) || (angband_terms[0] == nullptr)) {
        return tl::nullopt;
    }

    return calc_screen_overlay_region(*main_screen_before_overlay, *angband_terms[0]->scr, 1);
}

void note_main_screen_cleared()
{
    const auto depth = static_cast<int>(AngbandWorld::get_instance().character_icky_depth);
    // 外側の画面で既に消していたら、その深さを保つ (内側を閉じても外側は消えたまま)
    if ((depth > 0) && ((main_screen_cleared_depth == 0) || (depth < main_screen_cleared_depth))) {
        main_screen_cleared_depth = depth;
    }
}

bool is_main_screen_cleared_since_save()
{
    const auto depth = static_cast<int>(AngbandWorld::get_instance().character_icky_depth);
    return (main_screen_cleared_depth > 0) && (depth >= main_screen_cleared_depth);
}

/*
 * Display a string on the screen using an attribute.
 *
 * At the given location, using the given attribute, if allowed,
 * add the given string.  Do not clear the line.
 */
void c_put_str(TERM_COLOR attr, std::string_view sv, TERM_LEN row, TERM_LEN col)
{
    term_putstr(col, row, -1, attr, sv);
}

/*
 * As above, but in "white"
 */
void put_str(std::string_view sv, TERM_LEN row, TERM_LEN col)
{
    term_putstr(col, row, -1, TERM_WHITE, sv);
}

/*
 * Display a string on the screen using an attribute, and clear
 * to the end of the line.
 */
void c_prt(TERM_COLOR attr, std::string_view sv, TERM_LEN row, TERM_LEN col)
{
    term_erase(col, row);
    term_addstr(-1, attr, sv);
}

/*
 * As above, but in "white"
 */
void prt(std::string_view sv, TERM_LEN row, TERM_LEN col)
{
    /* Spawn */
    c_prt(TERM_WHITE, sv, row, col);
}

/*!
 * @brief 画面に表示済みの行の末尾 (x の手前) の 1 文字のマスを取り出す
 * @return 末尾の文字のマス (全角なら 2 マス、半角なら 1 マス)。x が 0 以下なら空
 * @details 全角文字の後半のマスには、c_roff() が属性に 0x20 の印を付けている。
 */
static std::vector<TermCellSymbol> last_cells_of_line(int x, int y)
{
    std::vector<TermCellSymbol> cells;
    if (x <= 0) {
        return cells;
    }

    // 全角文字の判定は属性の印 (0x20) ではなくマスの文字で行う
    const auto cell_before = term_what_cell(x - 1, y);
    const auto is_full_width = cell_before && cell_before->character.is_wide_trail();
    const auto start = is_full_width ? (x - 2) : (x - 1);
    for (auto col = start; col < x; col++) {
        cells.push_back(term_what_cell(col, y).value_or(TermCellSymbol{ 0, TermChar::from_byte(' ') }));
    }

    return cells;
}

static std::vector<TermCellSymbol> c_roff_wrap(int x, int y, int w, std::string_view ch)
{
    if (x >= w) {
        return {};
    }

    std::vector<TermCellSymbol> wrap_chars;
    auto wrap_col = w;

    // 行の末尾 (x の手前) の文字。行末禁則文字 (始め括弧) を行末に残さないための判定に使う。
    const auto last_cells = last_cells_of_line(x, y);
    std::string last_char;
    for (const auto &cell : last_cells) {
        last_char.append(cell.character.view());
    }
    const auto last_is_full_width = last_cells.size() == 2;
    const auto line_ends_with_kinsoku = is_line_end_kinsoku(last_char);

    // 次の行の先頭が行頭禁則文字になるとき、または行末が行末禁則文字になるときは、行末の１文字を次の行へ送る。
    // 半角の始め括弧は下の語単位の折り返しがそのまま次の行へ送るので、全角のときだけここで送る。
    const auto wraps_at_last_char = (((ch.length() == 2) && is_kinsoku(ch)) || line_ends_with_kinsoku) && ((ch.length() == 2) || last_is_full_width);
    if (wraps_at_last_char) {
        wrap_chars = last_cells;
        wrap_col = x - static_cast<int>(last_cells.size());
    } else if (ch.length() == 1) {
        /* 現在が半角文字の場合 */
        for (auto i = 0; i < x; i++) {
            const auto cell = term_what_cell(i, y).value_or(TermCellSymbol{ 0, TermChar::from_byte(' ') });

            if (cell.character == TermChar::from_byte(' ')) {
                wrap_col = i + 1;
                wrap_chars.clear();
            } else if (cell.character.is_wide_lead()) {
                wrap_col = i + 2;
                i++;
                wrap_chars.clear();
            } else {
                wrap_chars.push_back(cell);
            }
        }
    }

    term_erase(wrap_col, y);
    return wrap_chars;
}

/*
 * Print some (colored) text to the screen at the current cursor position,
 * automatically "wrapping" existing text (at spaces) when necessary to
 * avoid placing any text into the last column, and clearing every line
 * before placing any text in that line.  Also, allow "newline" to force
 * a "wrap" to the next line.  Advance the cursor as needed so sequential
 * calls to this function will work correctly.
 *
 * Once this function has been called, the cursor should not be moved
 * until all the related "c_roff()" calls to the window are complete.
 *
 * This function will correctly handle any width up to the maximum legal
 * value of 256, though it works best for a standard 80 character width.
 */
void c_roff(TERM_COLOR a, std::string_view str)
{
    const auto &[wid, hgt] = term_get_size();
    auto [x, y] = term_locate();
    if (y == hgt - 1 && x > wid - 3) {
        return;
    }

    for (auto s = str.begin(); s != str.end(); ++s) {
        const auto is_kanji = is_multibyte_char_at(std::string_view(s, str.end()));

        if (*s == '\n') {
            if (y + 1 < hgt) {
                term_erase(0, y + 1);
            }

            return;
        }

        const auto ch = (is_kanji || isprint(*s)) ? *s : ' ';

        if ((x >= ((is_kanji) ? wid - 2 : wid - 1)) && (ch != ' ')) {
            const auto wrap_chars = c_roff_wrap(x, y, wid, std::string_view(s, std::next(s, is_kanji ? 2 : 1)));

            y++;
            if (y == hgt) {
                return;
            }

            term_erase(0, y);
            for (const auto &[color, wrap_char] : wrap_chars) {
                // 2マス幅の文字は左のマスで文字全体を書く
                if (!wrap_char.is_wide_trail()) {
                    term_addstr(-1, color, wrap_char.view());
                }
            }
            x = wrap_chars.size();
        }

        if (is_kanji) {
            term_addstr(2, a, std::string_view(s, std::next(s, 2)));
            s++;
            x++;
        } else {
            term_addstr(1, a, std::string_view(&ch, 1));
        }

        if (++x > wid) {
            x = wid;
        }
    }
}

/*
 * As above, but in "white"
 */
void roff(std::string_view str)
{
    /* Spawn */
    c_roff(TERM_WHITE, str);
}

/*
 * Clear part of the screen
 */
void clear_from(int row)
{
    for (int y = row; y < game_term->hgt; y++) {
        TermOffsetSetter tos(0, tl::nullopt);
        term_erase(0, y);
    }

    if ((row <= 0) && (game_term == term_screen)) {
        note_main_screen_cleared();
    }
}
