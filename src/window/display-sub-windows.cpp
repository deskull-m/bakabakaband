/*!
 * @file display-sub-windows.cpp
 * @brief サブウィンドウの表示
 */

#include "window/display-sub-windows.h"
#include "flavor/flavor-describer.h"
#include "game-option/option-flags.h"
#include "game-option/special-options.h"
#include "game-option/text-display-options.h"
#include "inventory/inventory-describer.h"
#include "inventory/inventory-slot-types.h"
#include "inventory/inventory-util.h"
#include "locale/japanese.h"
#include "locale/multibyte-char.h"
#include "lore/monster-lore-snapshot.h"
#include "main/sound-of-music.h"
#include "mind/mind-elementalist.h"
#include "mind/mind-explanations-table.h"
#include "mind/mind-info.h"
#include "mind/mind-sniper.h"
#include "mind/mind-types.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "object/item-tester-hooker.h"
#include "object/object-info.h"
#include "player-base/player-class.h"
#include "player-base/player-dancer.h"
#include "player-info/class-info.h"
#include "player/player-realm.h"
#include "player/player-spell-status.h"
#include "player/player-status-flags.h"
#include "player/player-status-table.h"
#include "player/player-status.h"
#include "spell/spells-execution.h"
#include "system/baseitem/baseitem-service.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/enums/terrain/terrain-tag.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-configs.h"
#include "system/monrace/monrace-definition.h"
#include "system/terrain/terrain-configs.h"
#include "system/terrain/terrain-definition.h"
#include "system/terrain/terrain-list.h"
#include "target/target-preparation.h"
#include "term/gameterm.h"
#include "term/screen-processor.h"
#include "term/term-color-types.h"
#include "tracking/lore-tracker.h"
#include "util/buffer-shaper.h"
#include "util/int-char-converter.h"
#include "util/object-sort.h"
#include "util/string-processor.h"
#include "view/display-lore.h"
#include "view/display-map.h"
#include "view/display-messages.h"
#include "view/display-player.h"
#include "view/display-util.h"
#include "view/map-info-cache.h"
#include "view/object-describer.h"
#include "window/main-window-equipments.h"
#include "window/main-window-util.h"
#include "window/overview-map-cache.h"
#include "world/world.h"
#include <algorithm>
#include <concepts>
#include <fmt/format.h>
#include <mutex>
#include <ranges>
#include <sstream>
#include <string>
#include <tl/optional.hpp>

/*! サブウィンドウ表示用の ItemTester オブジェクト */
static std::unique_ptr<ItemTester> fix_item_tester = std::make_unique<AllMatchItemTester>();

/*!
 * @brief 思い出のサブウィンドウを描いたときの、表示した思い出の値
 */
static tl::optional<MonsterLoreSnapshot> displayed_monster_lore;

FixItemTesterSetter::FixItemTesterSetter(const ItemTester &item_tester)
{
    fix_item_tester = item_tester.clone();
}

FixItemTesterSetter::~FixItemTesterSetter()
{
    fix_item_tester = std::make_unique<AllMatchItemTester>();

    // 選べるアイテムだけに記号を付けていた表示を元に戻す
    DeferredUpdateRequests::get_instance().request_carried_item_lists_redrawing();
}

/*!
 * @brief サブウィンドウの描画を行う
 *
 * pw_flag で指定したウィンドウフラグが設定されているサブウィンドウに対し描画を行う。
 * 描画は display_func で指定したコールバック関数で行う。
 *
 * @param pw_flag 描画を行うフラグ
 * @param display_func 描画を行う関数
 */
static void display_sub_windows(SubWindowRedrawingFlag pw_flag, std::invocable auto display_func)
{
    auto current_term = game_term;

    for (const auto &[index, term] : std::views::zip(std::views::iota(0), angband_terms)) {
        if (term == nullptr) {
            continue;
        }

        if (!g_window_flags[static_cast<size_t>(index)].has(pw_flag)) {
            continue;
        }

        term_activate(term);
        display_func();
        term_fresh();
    }

    term_activate(current_term);
}

/*!
 * @brief サブウィンドウに所持品一覧を表示する / Hack -- display inventory in sub-windows
 * @param creature クリーチャーへの参照
 */
void fix_inventory(CreatureEntity &creature)
{
    display_sub_windows(SubWindowRedrawingFlag::INVENTORY,
        [&creature] {
            display_inventory(creature, *fix_item_tester);
        });
}

/*!
 * @brief モンスターの現在数を一行で表現する / Print monster info in line
 * @param x 表示列
 * @param y 表示行
 * @param m_ptr 思い出を表示するモンスター情報の参照ポインタ
 * @param n_same モンスター数の現在数
 * @param n_awake 起きている数
 * @details
 * <pre>
 * nnn X LV name
 *  nnn : number or unique(U) or wanted unique(W)
 *  X   : symbol of monster
 *  LV  : monster lv if known
 *  name: name of monster
 * </pre>
 */
static void print_monster_line(TERM_LEN x, TERM_LEN y, const CreatureEntity &monster, int n_same, int n_awake)
{
    term_erase(0, y);
    term_gotoxy(x, y);
    const auto &monrace = monster.get_apparent_monrace();
    if (!monrace.is_valid()) {
        return;
    }

    std::string buf;
    if (monrace.kind_flags.has(MonsterKindType::UNIQUE)) {
        buf = fmt::format(_("{:>3}(覚{:2})", "{:>3}({:2})"), monrace.is_bounty(true) ? "  W" : "  U", n_awake);
    } else {
        buf = fmt::format(_("{:3}(覚{:2})", "{:3}({:2})"), n_same, n_awake);
    }

    term_addstr(-1, TERM_WHITE, buf);
    term_addstr(-1, TERM_WHITE, " ");
    term_add_bigch(MonraceConfigs::get_instance().get_symbol(monrace.idx));

    if (monrace.get_kills_all_games() && !monster.is_kage()) {
        buf = fmt::format(" {:2}", monrace.level);
    } else {
        buf = "???";
    }

    term_addstr(-1, TERM_WHITE, buf);
    term_addstr(-1, TERM_WHITE, fmt::format(" {} ", monrace.name));
}

/*!
 * @brief モンスターの出現リストを表示する / Print monster info in line
 * @param x 表示列
 * @param y 表示行
 * @param max_lines 最大何行描画するか
 */
void print_monster_list(const FloorType &floor, const std::vector<MONSTER_IDX> &monster_list, TERM_LEN x, TERM_LEN y, TERM_LEN max_lines)
{
    TERM_LEN line = y;
    struct info {
        const CreatureEntity *monster_entity;
        int visible_count; // 現在数
        int awake_count; // 起きている数
    };

    // 出現リスト表示用のデータ
    std::vector<info> monster_list_info;

    // 描画に必要なデータを集める
    for (auto monster_index : monster_list) {
        const auto &monster = floor.get_monster(monster_index);

        if (monster.is_pet()) {
            continue;
        } // pet
        if (!monster.is_valid()) {
            continue;
        } // dead?

        // ソート済みなので同じモンスターは連続する．これを利用して同じモンスターをカウント，まとめて表示する．
        if (monster_list_info.empty() || (monster_list_info.back().monster_entity->get_ap_r_idx() != monster.get_ap_r_idx())) {
            monster_list_info.push_back({ &monster, 0, 0 });
        }

        // 出現数をカウント
        monster_list_info.back().visible_count++;

        // 起きているモンスターをカウント
        if (!monster.is_asleep()) {
            monster_list_info.back().awake_count++;
        }
    }

    // 集めたデータを元にリストを表示する
    for (const auto &info : monster_list_info) {
        print_monster_line(x, line++, *info.monster_entity, info.visible_count, info.awake_count);

        // 行数が足りなくなったら中断。
        if (line - y == max_lines) {
            // 行数が足りなかった場合、最終行にその旨表示。
            term_addstr(-1, TERM_WHITE, "-- and more --");
            break;
        }
    }

    for (; line < max_lines; line++) {
        term_erase(0, line);
    }
}

static void print_pet_list_oneline(CreatureEntity &creature, const CreatureEntity &monster, TERM_LEN x, TERM_LEN y, TERM_LEN width)
{
    const auto &monrace = monster.get_apparent_monrace();
    const auto name = monster_desc(creature, monster, MD_ASSUME_VISIBLE | MD_INDEF_VISIBLE | MD_NO_OWNER);
    const auto &[bar_color, bar_len] = monster.get_hp_bar_data();
    const auto is_visible = monster.is_visible_on_map() && !creature.is_hallucinated();

    term_erase(0, y);
    if (is_visible) {
        term_putstr(x, y, -1, TERM_WHITE, "[----------]");
        term_putstr(x + 1, y, bar_len, bar_color, "**********");
    }

    term_gotoxy(x + 13, y);
    term_add_bigch(MonraceConfigs::get_instance().get_symbol(monrace.idx));
    term_addstr(-1, TERM_WHITE, " ");
    term_addstr(-1, TERM_WHITE, name);

    if (width >= 50) {
        const auto location = fmt::format(" (X:{:3} Y:{:3})", monster.x, monster.y);
        prt(is_visible ? location : "", y, width - location.length());
    }
}

static void print_pet_list(CreatureEntity &creature, const std::vector<MONSTER_IDX> &pets, TERM_LEN x, TERM_LEN y, TERM_LEN width, TERM_LEN height)
{
    for (auto n = 0U; n < pets.size(); ++n) {
        const auto &monster = creature.get_floor()->get_monster(pets[n]);
        const int line = y + n;

        print_pet_list_oneline(creature, monster, x, line, width);

        if ((line == height - 2) && (n < pets.size() - 2)) {
            term_erase(0, line + 1);
            term_putstr(x, line + 1, -1, TERM_WHITE, "-- and more --");
            break;
        }
    }

    for (int n = pets.size(); n < height; ++n) {
        term_erase(0, y + n);
    }
}

/*!
 * @brief 出現中モンスターのリストをサブウィンドウに表示する / Hack -- display monster list in sub-windows
 * @param creature クリーチャーへの参照
 */
void fix_monster_list(CreatureEntity &creature)
{
    static std::vector<MONSTER_IDX> monster_list;
    std::once_flag once;

    display_sub_windows(SubWindowRedrawingFlag::SIGHT_MONSTERS,
        [&creature, &once] {
            const auto &[wid, hgt] = term_get_size();
            std::call_once(once, target_sensing_monsters_prepare, std::ref(creature), std::ref(monster_list));
            print_monster_list(*creature.get_floor(), monster_list, 0, 0, hgt);
        });

    if (use_music && has_monster_music) {
        std::call_once(once, target_sensing_monsters_prepare, std::ref(creature), std::ref(monster_list));
        select_monster_music(creature, monster_list);
    }
}

/*!
 * @brief 視界内のペットのリストをサブウィンドウに表示する
 */
void fix_pet_list(CreatureEntity &creature)
{
    display_sub_windows(SubWindowRedrawingFlag::PETS,
        [&creature] {
            const auto &[wid, hgt] = term_get_size();
            const auto pets = target_pets_prepare(creature);
            print_pet_list(creature, pets, 0, 0, wid, hgt);
        });
}

/*!
 * @brief 装備アイテム一覧を表示する /
 * Choice window "shadow" of the "show_equip()" function
 */
static void display_equipment(CreatureEntity &creature, const ItemTester &item_tester)
{
    if (creature.inventory.empty()) {
        return;
    }

    const auto &[wid, hgt] = term_get_size();
    const auto &empty_symbol = BaseitemService::get_dummy_symbol();
    byte attr = TERM_WHITE;
    // 体構造的に存在しない部位は一覧から消すため、行番号はスロット番号ではなく
    // 実際に表示した数で数える (消した分だけ後続の行が詰まる)。
    int cur_row = 0;
    for (const auto i_idx : INVEN_WIELDING_SLOTS) {
        if (!creature.should_display_equipment_slot(i_idx)) {
            continue;
        }

        if (cur_row >= hgt) {
            break;
        }

        const auto &item = *creature.inventory[i_idx];
        auto do_disp = creature.is_select_ring_slot() ? is_ring_slot(i_idx) : item_tester.okay(&item);
        std::string tmp_val = "   ";

        if (do_disp) {
            tmp_val[0] = index_to_label(i_idx);
            tmp_val[1] = ')';
        }

        int cur_col = 3;
        term_erase(cur_col, cur_row);
        term_putstr(0, cur_row, cur_col, TERM_WHITE, tmp_val);

        std::string item_name;
        auto is_two_handed = (i_idx == INVEN_MAIN_HAND) && can_attack_with_sub_hand(creature);
        is_two_handed |= (i_idx == INVEN_SUB_HAND) && can_attack_with_main_hand(creature);
        if (is_two_handed && creature.has_two_handed_weapons()) {
            item_name = _("(武器を両手持ち)", "(wielding with two-hands)");
            attr = TERM_WHITE;
        } else if (creature.is_slot_covered(i_idx)) {
            item_name = _("(全身鎧に覆われている)", "(covered by full-body armour)");
            attr = TERM_L_DARK;
        } else {
            item_name = describe_flavor(creature, item, 0);
            attr = tval_to_attr[enum2i(item.bi_key.tval()) % 128];
        }

        int n = item_name.length();
        if (item.timeout) {
            attr = TERM_L_DARK;
        }

        if (show_item_graph) {
            const auto ds = item.is_valid() ? item.get_symbol() : empty_symbol;
            term_queue_bigchar(cur_col, cur_row, { ds, {} });
            if (use_bigtile) {
                cur_col++;
            }

            cur_col += 2;
        }

        term_putstr(cur_col, cur_row, n, attr, item_name);
        if (show_weights) {
            prt(format_item_weight(item.weight * item.number), cur_row, wid - (show_labels ? 28 : 9));
        }

        if (show_labels) {
            term_putstr(wid - 20, cur_row, -1, TERM_WHITE, " <-- ");
            prt(mention_use(creature, i_idx), cur_row, wid - 15);
        }

        cur_row++;
    }

    for (int i = cur_row; i < hgt; i++) {
        term_erase(0, i);
    }
}

/*!
 * @brief 現在の装備品をサブウィンドウに表示する /
 * Hack -- display equipment in sub-windows
 * @param creature クリーチャーへの参照
 */
void fix_equip(CreatureEntity &creature)
{
    display_sub_windows(SubWindowRedrawingFlag::EQUIPMENT,
        [&creature] {
            display_equipment(creature, *fix_item_tester);
        });
}

namespace {
/*!
 * @brief プレイヤー情報のサブウィンドウに表示した HP・MP
 * @details HP・MP は多くの箇所で変わり、変えるたびに描き直しを要求すると漏れやすいので、描いたときの値と比べる
 */
struct DisplayedPlayerPoints {
    int chp;
    int mhp;
    int csp;
    int msp;

    explicit DisplayedPlayerPoints(const CreatureEntity &creature)
        : chp(creature.get_current_hp())
        , mhp(creature.get_max_hp())
        , csp(creature.get_current_mp())
        , msp(creature.get_max_mp())
    {
    }

    bool operator==(const DisplayedPlayerPoints &other) const = default;
};

tl::optional<DisplayedPlayerPoints> displayed_player_points;
}

/*!
 * @brief 現在のプレイヤーステータスをサブウィンドウに表示する /
 * @param creature クリーチャーへの参照
 * Hack -- display character in sub-windows
 */
void fix_player(CreatureEntity &creature)
{
    AngbandWorld::get_instance().play_time.update();
    display_sub_windows(SubWindowRedrawingFlag::PLAYER,
        [&creature] {
            display_player(creature, 0);
        });
    displayed_player_points = DisplayedPlayerPoints(creature);
}

/*!
 * @brief プレイヤー情報のサブウィンドウを描いたときから HP・MP が変わっていたら描き直しを要求する
 * @param creature クリーチャーへの参照
 */
void request_player_redraw_if_points_changed(const CreatureEntity &creature)
{
    auto &dur = DeferredUpdateRequests::get_instance();
    if (dur.has(SubWindowRedrawingFlag::PLAYER) || !displayed_player_points) {
        return;
    }

    if (*displayed_player_points != DisplayedPlayerPoints(creature)) {
        dur.set_flag(SubWindowRedrawingFlag::PLAYER);
    }
}

/*!
 * @brief ゲームメッセージ履歴をサブウィンドウに表示する /
 * Hack -- display recent messages in sub-windows
 * Adjust for width and split messages
 */
void fix_message(void)
{
    display_sub_windows(SubWindowRedrawingFlag::MESSAGE,
        [] {
            const auto &[wid, hgt] = term_get_size();

            for (auto y = 0; y < hgt; ++y) {
                term_erase(0, y);
            }

            auto displayed_lines = 0;
            for (auto i = 0; i < message_num() && displayed_lines < hgt; ++i) {
                const auto color = (i < now_message) ? TERM_WHITE : TERM_SLATE;

                const auto msg = message_str(i);
                auto lines = shape_buffer(*msg, wid);
                std::reverse(lines.begin(), lines.end());

                for (const auto &line : lines) {
                    const auto y = hgt - 1 - displayed_lines;
                    if (y < 0) {
                        break;
                    }

                    term_putstr(0, y, -1, color, line);
                    displayed_lines++;
                }
            }
        });
}

/*!
 * @brief 簡易マップをサブウィンドウに表示する /
 * Hack -- display overhead view in sub-windows
 * Adjust for width and split messages
 * @param creature クリーチャーへの参照
 * @details
 * Note that the "creature" symbol does NOT appear on the map.
 */
void fix_overhead(CreatureEntity &creature)
{
    display_sub_windows(SubWindowRedrawingFlag::OVERHEAD,
        [&creature] {
            const auto &[wid, hgt] = term_get_size();
            if (wid > COL_MAP + 2 && hgt > ROW_MAP + 2) {
                int cy, cx;
                display_map(creature, &cy, &cx);
            }
        });
    OverviewMapCache::get_instance().reset_changed();
}

/*!
 * @brief 自分の周辺の地形をTermに表示する
 * @param creature クリーチャーへの参照
 */
static void display_dungeon(CreatureEntity &creature)
{
    const auto &floor = *creature.get_floor();
    const auto p_pos = creature.get_position();
    const auto monochrome_color = get_monochrome_display_color(creature);
    auto &map_info_cache = MapInfoCache::get_instance();
    const MapVisibilityContext context(creature);
    for (auto x = p_pos.x - game_term->wid / 2 + 1; x <= p_pos.x + game_term->wid / 2; x++) {
        for (auto y = p_pos.y - game_term->hgt / 2 + 1; y <= p_pos.y + game_term->hgt / 2; y++) {
            const Pos2D pos(y, x);
            const auto pos_drawing = pos - p_pos + Pos2DVec(game_term->hgt / 2 - 1, game_term->wid / 2 - 1);
            if (!floor.contains(pos, FloorBoundary::OUTER_WALL_INCLUSIVE)) {
                const auto &terrain = TerrainList::get_instance().get_terrain(TerrainTag::NONE);
                const auto &symbol_foreground = TerrainConfigs::get_instance().get_symbols(terrain.idx).at(F_LIT_STANDARD);
                term_queue_char(pos_drawing.x, pos_drawing.y, { symbol_foreground, {} });
                continue;
            }

            auto symbol_pair = map_info_cache.get(creature, context, pos);
            symbol_pair.symbol_foreground.color = monochrome_color.value_or(symbol_pair.symbol_foreground.color);
            term_queue_char(pos_drawing.x, pos_drawing.y, symbol_pair);
        }
    }
}

/*!
 * @brief 自分の周辺のダンジョンの地形をサブウィンドウに表示する / display dungeon view around creature in a sub window
 * @param creature クリーチャーへの参照
 */
void fix_dungeon(CreatureEntity &creature)
{
    // 自分の周囲を表示するサブウィンドウが複数あっても、確かめるのは 1 回にする
    MapInfoCache::get_instance().prepare(creature);
    display_sub_windows(SubWindowRedrawingFlag::DUNGEON,
        [&creature] {
            display_dungeon(creature);
        });
}

/*!
 * @brief モンスターの思い出をサブウィンドウに表示する
 * @param creature クリーチャーへの参照
 */
void fix_monster(CreatureEntity &creature)
{
    const auto &tracker = LoreTracker::get_instance();
    if (!tracker.is_tracking()) {
        return;
    }

    display_sub_windows(SubWindowRedrawingFlag::MONSTER_LORE,
        [&creature] {
            display_roff(creature);
        });
    displayed_monster_lore = MonsterLoreSnapshot(creature, tracker.get_tracking_monrace());
}

/*!
 * @brief 思い出のサブウィンドウを描いたときから、表示する思い出が変わっていたら描き直しを要求する
 * @param creature クリーチャーへの参照
 * @details 描いたときの表示を決める値と比べる (MonsterLoreSnapshot を参照)
 */
void request_monster_lore_redraw_if_changed(const CreatureEntity &creature)
{
    auto &dur = DeferredUpdateRequests::get_instance();
    const auto &tracker = LoreTracker::get_instance();
    if (dur.has(SubWindowRedrawingFlag::MONSTER_LORE) || !displayed_monster_lore || !tracker.is_tracking()) {
        return;
    }

    if (*displayed_monster_lore != MonsterLoreSnapshot(creature, tracker.get_tracking_monrace())) {
        dur.set_flag(SubWindowRedrawingFlag::MONSTER_LORE);
    }
}

/*!
 * @brief ベースアイテム情報をサブウィンドウに表示する /
 * Hack -- display object recall in sub-windows
 * @param creature クリーチャーへの参照
 */
void fix_object(CreatureEntity &creature)
{
    display_sub_windows(SubWindowRedrawingFlag::ITEM_KNOWLEDGE,
        [&creature] {
            display_koff(creature);
        });
}

/*!
 * @brief 指定したグリッドにモンスターが見えるかどうかを判定する
 * @param floor フロアへの参照
 * @param grid グリッドへの参照
 * @return モンスターが見えるかどうか
 * @details
 * Lookコマンドでカーソルを合わせた場合に合わせてミミックは考慮しない。
 */
static bool is_seeing_monster_on(const FloorType &floor, const Grid &grid)
{
    if (!grid.has_monster()) {
        return false;
    }

    const auto &monster = floor.get_monster(grid.m_idx);
    return monster.is_valid() && monster.is_visible_on_map();
}

/*!
 * @brief 床上のアイテム一覧を作成し、表示する
 * @param creature クリーチャーへの参照
 * @param y 参照する座標グリッドのy座標
 * @param x 参照する座標グリッドのx座標
 */
static void display_floor_item_list(CreatureEntity &creature, const Pos2D &pos)
{
    const auto &[wid, hgt] = term_get_size();
    if (hgt <= 0) {
        return;
    }

    term_clear();
    term_gotoxy(0, 0);

    const auto floor_ptr = creature.get_floor();
    const auto *g_ptr = &floor_ptr->get_grid(pos);
    std::string line;

    // 先頭行を書く。
    const auto is_hallucinated = creature.is_hallucinated();
    if (creature.is_located_at(pos)) {
        line = fmt::format(_("(X:{:03} Y:{:03}) あなたの足元のアイテム一覧", "Items at ({:03},{:03}) under you"), pos.x, pos.y);
    } else if (is_seeing_monster_on(*floor_ptr, *g_ptr)) {
        if (is_hallucinated) {
            line = fmt::format(_("(X:{:03} Y:{:03}) 何か奇妙な物の足元の発見済みアイテム一覧", "Found items at ({:03},{:03}) under something strange"), pos.x, pos.y);
        } else {
            const auto &monster = floor_ptr->get_monster(g_ptr->m_idx);
            const auto &monrace = monster.get_apparent_monrace();
            line = fmt::format(_("(X:{:03} Y:{:03}) {}の足元の発見済みアイテム一覧", "Found items at ({:03},{:03}) under {}"), pos.x, pos.y, monrace.name);
        }
    } else {
        const auto &terrain = g_ptr->get_terrain();
        const auto fn = terrain.name.data();
        std::string buf;
        if (terrain.flags.has(TerrainCharacteristics::STORE) || (terrain.flags.has(TerrainCharacteristics::BLDG) && !floor_ptr->inside_arena)) {
            buf = fmt::format(_("{}の入口", "on the entrance of {}"), fn);
        } else if (terrain.flags.has(TerrainCharacteristics::WALL)) {
            buf = fmt::format(_("{}の中", "in {}"), fn);
        } else {
            buf = fmt::format(_("{}", "on {}"), fn);
        }

        line = fmt::format(_("(X:{:03} Y:{:03}) {}の上の発見済みアイテム一覧", "Found items at (X:{:03} Y:{:03}) {}"), pos.x, pos.y, buf);
    }
    term_addstr(-1, TERM_WHITE, line);

    // (y,x) のアイテムを1行に1個ずつ書く。
    TERM_LEN term_y = 1;
    for (const auto o_idx : g_ptr->o_idx_list) {
        const auto &item = *floor_ptr->o_list[o_idx];
        const auto tval = item.bi_key.tval();
        if (item.marked.has_not(OmType::FOUND) || tval == ItemKindType::GOLD) {
            continue;
        }

        // 途中で行数が足りなくなったら最終行にその旨追記して終了。
        if (term_y >= hgt) {
            term_addstr(-1, TERM_WHITE, "-- more --");
            break;
        }

        term_gotoxy(0, term_y);

        if (is_hallucinated) {
            term_addstr(-1, TERM_WHITE, _("何か奇妙な物", "something strange"));
        } else {
            const auto item_name = describe_flavor(creature, item, 0);
            TERM_COLOR attr = tval_to_attr[enum2i(tval) % 128];
            term_addstr(-1, attr, item_name);
        }

        ++term_y;
    }
}

/*!
 * @brief (y,x) のアイテム一覧をサブウィンドウに表示する / display item at (y,x) in sub-windows
 */
void fix_floor_item_list(CreatureEntity &creature, const Pos2D &pos)
{
    display_sub_windows(SubWindowRedrawingFlag::FLOOR_ITEMS,
        [&creature, pos] {
            display_floor_item_list(creature, pos);
        });
}

/*!
 * @brief 発見済みのアイテム一覧を作成し、表示する
 * @param creature クリーチャーへの参照
 */
static void display_found_item_list(CreatureEntity &creature)
{
    const auto &[wid, hgt] = term_get_size();
    if (hgt <= 0) {
        return;
    }

    const auto &floor = *creature.get_floor();

    // 所持品一覧と同じ順にソートする
    // あらかじめfloor.o_list から↓項目を取り除く
    // bi_idが0
    // OM_FOUNDフラグが立っていない
    // ItemKindTypeがGOLD
    std::vector<const ItemEntity *> found_item_list;
    for (auto &item_ptr : floor.o_list) {
        const auto is_item_to_display =
            item_ptr->is_valid() && (item_ptr->number > 0) &&
            item_ptr->marked.has(OmType::FOUND) && (item_ptr->bi_key.tval() != ItemKindType::GOLD);

        if (is_item_to_display) {
            found_item_list.push_back(item_ptr.get());
        }
    }

    std::sort(
        found_item_list.begin(), found_item_list.end(),
        [&creature](const ItemEntity *left, const ItemEntity *right) -> bool {
            return object_sort_comp(creature, *left, *right);
        });

    term_clear();
    term_gotoxy(0, 0);

    // 先頭行を書く。
    term_addstr(-1, TERM_WHITE, _("発見済みのアイテム一覧", "Found items"));

    // 発見済みのアイテムを表示
    TERM_LEN term_y = 1;
    for (auto item_ptr : found_item_list) {
        // 途中で行数が足りなくなったら終了。
        if (term_y >= hgt) {
            break;
        }

        term_gotoxy(0, term_y);

        // アイテムシンボル表示
        const auto symbol = item_ptr->get_symbol();
        const auto symbol_str = fmt::format(" {:c} ", symbol.character);
        term_addstr(-1, symbol.color, symbol_str);

        const auto item_name = describe_flavor(creature, *item_ptr, 0);
        const auto color_code_for_item = tval_to_attr[enum2i(item_ptr->bi_key.tval()) % 128];
        term_addstr(-1, color_code_for_item, item_name);

        // アイテム座標表示
        const auto item_location = fmt::format("(X:{:3} Y:{:3})", item_ptr->ix, item_ptr->iy);
        prt(item_location, term_y, wid - item_location.length() - 1);

        ++term_y;
    }
}

/*!
 * @brief 発見済みのアイテム一覧をサブウィンドウに表示する
 */
void fix_found_item_list(CreatureEntity &creature)
{
    display_sub_windows(SubWindowRedrawingFlag::FOUND_ITEMS,
        [&creature] {
            display_found_item_list(creature);
        });
}

/*!
 * @brief プレイヤーの全既知呪文を表示する / Display all known spells in a window
 * @param creature クリーチャーへの参照
 * @details
 * Need to analyze size of the window.
 * Need more color coding.
 */
static void display_spell_list(CreatureEntity &creature)
{
    TERM_LEN y, x;
    int m[9]{};

    clear_from(0);

    CreatureClass pc(creature);
    if (pc.is_every_magic()) {
        return;
    }

    if (pc.equals(PlayerClassType::SNIPER)) {
        display_snipe_list(creature);
        return;
    }

    if (pc.equals(PlayerClassType::ELEMENTALIST)) {
        display_element_spell_list(creature);
        return;
    }

    if (pc.has_listed_magics()) {
        PLAYER_LEVEL plev = creature.get_level();
        MindKindType use_mind;
        bool use_hp = false;

        y = 1;
        x = 1;

        prt("", y, x);
        put_str(_("名前", "Name"), y, x + 5);
        put_str(_("Lv   MP 失率 効果", "Lv Mana Fail Info"), y, x + 35);

        switch (creature.get_pclass()) {
        case PlayerClassType::MINDCRAFTER:
            use_mind = MindKindType::MINDCRAFTER;
            break;
        case PlayerClassType::FORCETRAINER:
            use_mind = MindKindType::KI;
            break;
        case PlayerClassType::BERSERKER:
            use_mind = MindKindType::BERSERKER;
            use_hp = true;
            break;
        case PlayerClassType::MIRROR_MASTER:
            use_mind = MindKindType::MIRROR_MASTER;
            break;
        case PlayerClassType::NINJA:
            use_mind = MindKindType::NINJUTSU;
            use_hp = true;
            break;
        case PlayerClassType::DANCER:
            use_mind = MindKindType::DANCER;
            break;
        default:
            use_mind = MindKindType::MINDCRAFTER;
            break;
        }

        put_str(fmt::format(_("Lv   {} 失率 効果", "Lv   {} Fail Info"), MindCostLabel::get(use_mind)), y, x + 35);
        const auto &mind_power = mind_powers[enum2i(use_mind)];
        const auto beat = PlayerDancer(creature).get_beat();
        for (int i = 0; i < std::ssize(mind_power.info); i++) {
            const auto &spell = mind_power.info[i];
            if (spell.min_lev > plev) {
                break;
            }

            const auto [chance, mana_cost] = calc_mind_power_chance(creature, use_mind, i);
            byte a = TERM_WHITE;
            if (use_mind == MindKindType::DANCER) {
                if (mana_cost > beat) {
                    a = TERM_ORANGE;
                }
            } else if (!use_hp) {
                if (mana_cost > creature.get_current_mp()) {
                    a = TERM_ORANGE;
                }
            } else if (mana_cost > creature.hp) {
                a = TERM_RED;
            }

            const auto comment = mindcraft_info(creature, use_mind, i);
            constexpr auto fmt = "  {:c}) {:<30}{:2} {:4} {:3}%{}";
            term_putstr(x, y + i + 1, -1, a, fmt::format(fmt, I2A(i), spell.name, spell.min_lev, mana_cost, chance, comment));
        }

        return;
    }

    PlayerRealm pr(creature);
    if (!pr.realm1().is_available()) {
        return;
    }

    for (int j = 0; j < (pr.realm2().is_available() ? 2 : 1); j++) {
        m[j] = 0;
        y = (j < 3) ? 0 : (m[j - 3] + 2);
        x = 27 * (j % 3);
        int n = 0;

        PlayerSpellStatus pss(creature);
        const auto realm_status = (j < 1) ? pss.realm1() : pss.realm2();

        for (auto spell_id = 0; spell_id < 32; spell_id++) {
            uint8_t a = TERM_WHITE;

            const auto &realm = (j < 1) ? pr.realm1() : pr.realm2();
            const auto &spell = realm.get_spell_info(spell_id);
            const auto &spell_name = realm.get_spell_name(spell_id);
            auto name = spell_name.data();

            if (!spell.is_learnable()) {
                name = _("(判読不能)", "(illegible)");
                a = TERM_L_DARK;
            } else if (realm_status.is_forgotten(spell_id)) {
                a = TERM_ORANGE;
            } else if (!realm_status.is_learned(spell_id)) {
                a = TERM_RED;
            } else if (!realm_status.is_worked(spell_id)) {
                a = TERM_YELLOW;
            }

            m[j] = y + n;
            term_putstr(x, m[j], -1, a, fmt::format("{:c}/{:c}) {:<20}", I2A(n / 8), I2A(n % 8), str_prefix_by_width(name, 20)));
            n++;
        }
    }
}

/*!
 * @brief 現在の習得済魔法をサブウィンドウに表示する /
 * @param creature クリーチャーへの参照
 * Hack -- display spells in sub-windows
 */
void fix_spell(CreatureEntity &creature)
{
    display_sub_windows(SubWindowRedrawingFlag::SPELL,
        [&creature] {
            display_spell_list(creature);
        });
}

/*!
 * @brief サブウィンドウに所持品、装備品リストの表示を行う
 */
void toggle_inventory_equipment()
{
    auto &dur = DeferredUpdateRequests::get_instance();
    for (const auto &[index, term] : std::views::zip(std::views::iota(0), angband_terms)) {
        if (term == nullptr) {
            continue;
        }

        auto &flags = g_window_flags[static_cast<size_t>(index)];
        if (flags.has(SubWindowRedrawingFlag::INVENTORY)) {
            flags.reset(SubWindowRedrawingFlag::INVENTORY);
            flags.set(SubWindowRedrawingFlag::EQUIPMENT);
            dur.set_flag(SubWindowRedrawingFlag::EQUIPMENT);
            continue;
        }

        if (flags.has(SubWindowRedrawingFlag::EQUIPMENT)) {
            flags.reset(SubWindowRedrawingFlag::EQUIPMENT);
            flags.set(SubWindowRedrawingFlag::INVENTORY);
            dur.set_flag(SubWindowRedrawingFlag::INVENTORY);
        }
    }
}
