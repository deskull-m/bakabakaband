/*!
 * @brief 自動拾いの検索
 * @todo get_string_for_search() は長い、要分割
 */

#include "autopick/autopick-finder.h"
#include "autopick/autopick-dirty-flags.h"
#include "autopick/autopick-entry.h"
#include "autopick/autopick-matcher.h"
#include "autopick/autopick-util.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "floor/floor-object.h"
#include "io/input-context.h"
#include "io/input-key-acceptor.h"
#include "locale/multibyte-char.h"
#include "main/sound-of-music.h"
#include "object/item-use-flags.h"
#include "system/creature-entity.h"
#include "system/item-entity.h"
#include "term/screen-processor.h"
#include "term/term-color-types.h"
#include "util/int-char-converter.h"
#include "util/string-processor.h"
#include <fmt/format.h>

/*!
 * @brief 与えられたアイテムが自動拾いのリストに登録されているかどうかを検索する
 * @param creature クリーチャーへの参照
 * @o_ptr アイテムへの参照ポインタ
 * @return 自動拾いのリストに登録されていたらその登録番号、なかったら-1
 * @details
 * A function for Auto-picker/destroyer
 * Examine whether the object matches to the list of keywords or not.
 */
int find_autopick_list(CreatureEntity &creature, const ItemEntity *o_ptr)
{
    if (o_ptr->bi_key.tval() == ItemKindType::GOLD) {
        return -1;
    }

    const auto item_name = str_tolower(describe_flavor(creature, *o_ptr, (OD_NO_FLAVOR | OD_OMIT_PREFIX | OD_NO_PLURAL | OD_OMIT_LOOT_MARK)));
    for (auto i = 0U; i < autopick_list.size(); i++) {
        const auto &entry = autopick_list[i];
        if (is_autopick_match(creature, o_ptr, entry, item_name)) {
            return i;
        }
    }

    return -1;
}

/*!
 * @brief Choose an item for search
 */
bool get_object_for_search(CreatureEntity &creature, AutopickSearch &as)
{
    constexpr auto q = _("どのアイテムを検索しますか? ", "Enter which item? ");
    constexpr auto s = _("アイテムを持っていない。", "You have nothing to enter.");
    const auto &[item, _] = choose_item(creature, q, s, USE_INVEN | USE_FLOOR | USE_EQUIP);
    if (!item) {
        return false;
    }

    as.item = item;
    const auto item_name = describe_flavor(creature, *as.item, (OD_NO_FLAVOR | OD_OMIT_PREFIX | OD_NO_PLURAL | OD_OMIT_LOOT_MARK));
    as.search_str = fmt::format("<{}>", item_name);
    return true;
}

/*!
 * @brief Prepare for search by destroyed object
 */
bool get_destroyed_object_for_search(CreatureEntity &creature, AutopickSearch &as)
{
    if (!autopick_last_destroyed_object.is_valid()) {
        return false;
    }

    as.item = std::shared_ptr<ItemEntity>(&autopick_last_destroyed_object, [](ItemEntity *) {});
    const auto item_name = describe_flavor(creature, *as.item, (OD_NO_FLAVOR | OD_OMIT_PREFIX | OD_NO_PLURAL | OD_OMIT_LOOT_MARK));
    as.search_str = fmt::format("<{}>", item_name);
    return true;
}

/*!
 * @brief Choose an item or string for search
 * @details
 * Text color
 * TERM_YELLOW : Overwrite mode
 * TERM_WHITE : Insert mode
 */
AutopickSearch get_string_for_search(CreatureEntity &creature, const AutopickSearch &as_initial)
{
    AutopickSearch as = as_initial;
    std::string buf = as.search_str;
    constexpr auto max_search_length = 80; // 入力できる表示幅の上限
    uint8_t color = TERM_YELLOW;
    if (as.item) {
        color = TERM_L_GREEN;
    }

    const std::string prompt(_("検索(^I:持ち物 ^L:破壊された物): ", "Search key(^I:inven ^L:destroyed): "));
    const auto col = static_cast<int>(str_display_width(prompt));
    prt(prompt, 0, 0);
    const InputContextScope context_scope({ InputKind::STRING, prompt, StringInputDetails{ max_search_length, buf } });
    int pos = 0;
    while (true) {
        bool back = false;
        term_erase(col, 0);
        term_putstr(col, 0, -1, color, buf);
        term_gotoxy(col + static_cast<int>(str_display_width(std::string_view(buf).substr(0, pos))), 0);

        int skey = inkey_special(true);
        switch (skey) {
        case SKEY_LEFT:
        case KTRL('b'): {
            color = TERM_WHITE;
            if (pos == 0) {
                break;
            }

            const auto mb_chars = str_find_all_multibyte_chars(buf);
            pos = mb_chars.contains(pos - 2) ? pos - 2 : pos - 1;
            break;
        }
        case SKEY_RIGHT:
        case KTRL('f'): {
            color = TERM_WHITE;
            if (std::cmp_equal(pos, buf.length())) {
                break;
            }

            const auto mb_chars = str_find_all_multibyte_chars(buf);
            pos = mb_chars.contains(pos) ? pos + 2 : pos + 1;
            break;
        }
        case ESCAPE:
            return as;
        case KTRL('r'):
            back = true;
            [[fallthrough]];
        case '\n':
        case '\r':
        case KTRL('s'): {
            as.result = back ? AutopickSearchResult::BACK : AutopickSearchResult::FORWARD;
            if (as.item) {
                return as;
            }

            as.search_str = buf;
            return as;
        }
        case KTRL('i'):
            as.result = get_object_for_search(creature, as) ? AutopickSearchResult::FORWARD : AutopickSearchResult::CANCEL;
            return as;
        case KTRL('l'):
            if (get_destroyed_object_for_search(creature, as)) {
                as.result = AutopickSearchResult::FORWARD;
                return as;
            }

            break;
        case '\010': { // Backspace
            color = TERM_WHITE;
            if (pos == 0) {
                break;
            }

            const auto mb_chars = str_find_all_multibyte_chars(buf);
            const auto delete_bytes = mb_chars.contains(pos - 2) ? 2 : 1;
            pos -= delete_bytes;
            buf.erase(pos, delete_bytes);
            break;
        }
        case 0x7F: // Delete
        case KTRL('d'): {
            color = TERM_WHITE;
            if (std::cmp_equal(pos, buf.length())) {
                break;
            }

            const auto mb_chars = str_find_all_multibyte_chars(buf);
            const auto delete_bytes = mb_chars.contains(pos) ? 2 : 1;
            buf.erase(pos, delete_bytes);
            break;
        }

        default: {
            if (skey & SKEY_MASK) {
                break;
            }

            const auto c = static_cast<char>(skey);
            if (color != TERM_WHITE) {
                if (color == TERM_L_GREEN) {
                    as.item.reset();
                    as.search_str = "";
                }

                pos = 0;
                buf = "";
                color = TERM_WHITE;
            }

            if (is_mb_char_lead(c)) {
                const auto ch = inkey_multibyte_char(c);
                if (std::cmp_less_equal(str_display_width(buf) + str_display_width(ch), max_search_length)) {
                    buf.insert(pos, ch);
                    pos += static_cast<int>(ch.length());
                    break;
                }
            } else if (is_printable_single_byte_char(c)) {
                if (std::cmp_less(str_display_width(buf), max_search_length)) {
                    buf.insert(pos++, 1, c);
                    break;
                }
            }

            bell();
            break;
        }
        }

        if (!as.item || color == TERM_L_GREEN) {
            continue;
        }

        as.item.reset();
        as.search_str = "";
        pos = 0;
        buf = "";
    }
}

/*!
 * @brief Search next line matches for o_ptr
 */
void search_for_object(CreatureEntity &creature, AutopickTextBody *tb, const ItemEntity *o_ptr, bool forward)
{
    autopick_type an_entry;
    int bypassed_cy = -1;
    int i = tb->cy;
    const auto item_name = str_tolower(describe_flavor(creature, *o_ptr, (OD_NO_FLAVOR | OD_OMIT_PREFIX | OD_NO_PLURAL | OD_OMIT_LOOT_MARK)));

    while (true) {
        if (forward) {
            if (!tb->lines_list[++i]) {
                break;
            }
        } else {
            if (--i < 0) {
                break;
            }
        }

        if (!autopick_new_entry(&an_entry, *tb->lines_list[i], false)) {
            continue;
        }

        const bool match = is_autopick_match(creature, o_ptr, an_entry, item_name);
        if (!match) {
            continue;
        }

        if (tb->states[i] & LSTAT_BYPASS) {
            if (bypassed_cy == -1) {
                bypassed_cy = i;
            }
            continue;
        }

        tb->cx = 0;
        tb->cy = i;
        if (bypassed_cy != -1) {
            tb->dirty_flags |= DIRTY_SKIP_INACTIVE;
        }

        return;
    }

    if (bypassed_cy == -1) {
        tb->dirty_flags |= DIRTY_NOT_FOUND;
        return;
    }

    tb->cx = 0;
    tb->cy = bypassed_cy;
    tb->dirty_flags |= DIRTY_INACTIVE;
}

/*!
 * @brief Search next line matches to the string
 */
void search_for_string(AutopickTextBody *tb, std::string_view search_str, bool forward)
{
    int bypassed_cy = -1;
    int bypassed_cx = 0;

    int i = tb->cy;
    while (true) {
        if (forward) {
            if (!tb->lines_list[++i]) {
                break;
            }
        } else {
            if (--i < 0) {
                break;
            }
        }

        const auto line_data = tb->lines_list[i]->data();
        const auto *pos = angband_strstr(line_data, search_str);
        if (!pos) {
            continue;
        }

        if ((tb->states[i] & LSTAT_BYPASS) && !(tb->states[i] & LSTAT_EXPRESSION)) {
            if (bypassed_cy == -1) {
                bypassed_cy = i;
                bypassed_cx = (int)(pos - line_data);
            }

            continue;
        }

        tb->cx = (int)(pos - line_data);
        tb->cy = i;

        if (bypassed_cy != -1) {
            tb->dirty_flags |= DIRTY_SKIP_INACTIVE;
        }

        return;
    }

    if (bypassed_cy == -1) {
        tb->dirty_flags |= DIRTY_NOT_FOUND;
        return;
    }

    tb->cx = bypassed_cx;
    tb->cy = bypassed_cy;
    tb->dirty_flags |= DIRTY_INACTIVE;
}
