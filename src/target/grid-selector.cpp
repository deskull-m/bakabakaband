#include "target/grid-selector.h"
#include "core/stuff-handler.h"
#include "game-option/game-play-options.h"
#include "game-option/input-options.h"
#include "game-option/keymap-directory-getter.h"
#include "io/cursor.h"
#include "io/input-context.h"
#include "io/input-intent.h"
#include "io/input-key-acceptor.h"
#include "io/screen-util.h"
#include "system/building-type-definition.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/enums/terrain/terrain-characteristics.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/terrain/terrain-definition.h"
#include "target/target-checker.h"
#include "target/target-sorter.h"
#include "term/screen-processor.h"
#include "util/candidate-selector.h"
#include "util/enum-converter.h"
#include "util/finalizer.h"
#include "util/int-char-converter.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "window/main-window-util.h"
#include <functional>
#include <ranges>
#include <unordered_map>
#include <vector>

/*
 * XAngband: Prepare the "temp" array for "tget_pt"
 * based on target_set_prepare funciton.
 */
static std::vector<Pos2D> tgt_pt_prepare(CreatureEntity &creature)
{
    if (!expand_list) {
        return {};
    }

    std::vector<Pos2D> positions;
    const auto &floor = *creature.get_floor();
    const auto p_pos = creature.get_position();
    const auto is_hallucinated = creature.is_hallucinated();
    for (const auto &pos : floor.get_area(FloorBoundary::OUTER_WALL_EXCLUSIVE)) {
        if (pos == p_pos) {
            positions.push_back(pos);
            continue;
        }

        if (is_hallucinated) {
            continue;
        }

        const auto &grid = floor.get_grid(pos);
        if (!grid.is_mark()) {
            continue;
        }

        if (grid.is_acceptable_target()) {
            positions.push_back(pos);
        }
    }

    TargetSorter sorter(p_pos);
    std::stable_sort(positions.begin(), positions.end(), [&sorter](const auto &a, const auto &b) { return sorter.compare_distance(a, b); });
    return positions;
}

static tl::optional<Pos2D> select_building_pos(const FloorType &floor)
{
    const auto is_building_pos = [&](const Pos2D &pos) {
        return floor.get_grid(pos).has(TerrainCharacteristics::BLDG);
    };
    const auto pos_buildings =
        floor.get_area() |
        std::ranges::views::filter(is_building_pos) |
        std::ranges::to<std::vector>();

    if (pos_buildings.size() <= 1) {
        return pos_buildings.empty() ? tl::nullopt : tl::make_optional(pos_buildings.front());
    }

    CandidateSelector cs(_("施設を選択してください:", "Select a building:"), 15);
    const auto describer = [&](const Pos2D &pos) {
        const auto &grid = floor.get_grid(pos);
        const auto &terrain = grid.get_terrain();
        return buildings.at(enum2i(terrain.building_type)).name;
    };

    const auto choice = cs.select(pos_buildings, describer);
    return choice != pos_buildings.end() ? tl::make_optional(*choice) : tl::nullopt;
}

/*!
 * @brief 指定したシンボルのマスかどうかを判定するための条件式コールバック
 */
std::unordered_map<int, std::function<bool(const Grid &)>> tgt_pt_symbol_call_back = {
    { '<', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STAIRS) && grid.has(TerrainCharacteristics::UP_STAIRS); } },
    { '>', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STAIRS) && grid.has(TerrainCharacteristics::DOWN_STAIRS); } },
    { '+', [](const Grid &grid) { return grid.has(TerrainCharacteristics::BLDG); } },
    { '0', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('0'); } },
    { '!', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('1'); } },
    { '"', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('2'); } },
    { '#', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('3'); } },
    { '$', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('4'); } },
    { '%', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('5'); } },
    { '&', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('6'); } },
    { '\'', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('7'); } },
    { '(', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('8'); } },
    { ')', [](const Grid &grid) { return grid.has(TerrainCharacteristics::STORE) && grid.is_symbol('9'); } },
};

/*!
 * @brief 位置ターゲット指定情報構造体
 */
struct tgt_pt_info {
    tgt_pt_info()
    {
        std::tie(this->width, this->height) = get_screen_size();
    };

    int width; //!< 画面サイズ(幅)
    int height; //!< 画面サイズ(高さ)
    Pos2D pos = { 0, 0 }; //!< 現在の指定位置
    std::vector<Pos2D> positions{}; //!< "interesting" な座標一覧の記録
    size_t n = 0; //<! シンボル配列の何番目か
    char ch = '\0'; //<! 入力キー
    char prev_ch = '\0'; //<! 前回入力キー
    std::function<bool(const Grid &)> callback{}; //<! 条件判定コールバック

    void move_to_symbol(CreatureEntity &creature);
    bool is_ch_numeric() const
    {
        return is_numeric(this->ch);
    }
};

/*!
 * @brief 指定した記号のシンボルのグリッドにカーソルを移動する
 * @param creature クリーチャーへの参照
 * @details 自分 (＠)の位置に戻ってくるような処理に見える.
 * コールバックにも依る？
 */
void tgt_pt_info::move_to_symbol(CreatureEntity &creature)
{
    if (!expand_list || this->positions.empty()) {
        return;
    }

    if (this->ch != this->prev_ch) {
        this->n = 0;
    }
    this->prev_ch = this->ch;
    this->n++;

    if (this->ch == '+') {
        const auto pos_building = select_building_pos(*creature.get_floor());
        if (!pos_building) {
            return;
        }
        this->n = 0;
        this->pos = *pos_building;
    } else {
        for (; this->n < this->positions.size(); ++this->n) {
            const auto &pos_cur = this->positions.at(this->n);
            const auto &grid = creature.get_floor()->get_grid(pos_cur);
            if (this->callback(grid)) {
                this->pos = this->positions.at(this->n);
                break;
            }
        }
    }

    if (this->n == this->positions.size()) {
        this->n = 0;
        this->pos = creature.get_position();
        // カーソルを動かすだけで地図には何も描いていないので、地図全体は描き直さない (画面が動いたときは verify_panel() が描き直す)
        verify_panel(creature);
        auto &dur = DeferredUpdateRequests::get_instance();
        dur.set_flag(StatusRecalculatingFlag::MONSTER_STATUSES);
        dur.set_flag(SubWindowRedrawingFlag::OVERHEAD);
        handle_stuff(creature);
    } else {
        const auto cx = (panel_col_min + panel_col_max) / 2;
        const auto cy = (panel_row_min + panel_row_max) / 2;
        const auto dy = 2 * (this->pos.y - cy) / this->height;
        const auto dx = 2 * (this->pos.x - cx) / this->width;
        if ((dy != 0) || (dx != 0)) {
            change_panel(creature, dy, dx);
        }
    }
}

/*!
 * @brief 位置を指定するプロンプト
 * @param creature クリーチャーへの参照
 * @return 指定したらその座標、キャンセルしたらnullopt
 */
tl::optional<Pos2D> point_target(CreatureEntity &creature)
{
    // 座標で指定された意図 (3D 表示のクリックなど) があれば、尋ねずにそこを選ぶ (#9296)
    if (const auto pos_intent = take_point_intent(PointIntentPurpose::POINT); pos_intent) {
        const auto &floor = *creature.get_floor();
        if (!floor.contains(*pos_intent, FloorBoundary::OUTER_WALL_INCLUSIVE) || creature.is_located_at(*pos_intent)) {
            return tl::nullopt;
        }

        return *pos_intent;
    }

    tgt_pt_info info;
    info.pos = creature.get_position();
    if (expand_list) {
        info.positions = tgt_pt_prepare(creature);
    }

    msg_flag = false;

    info.ch = 0;
    info.n = 0;
    tl::optional<Pos2D> pos_target;
    constexpr auto prompt = _("場所を選んでスペースキーを押して下さい。", "Select a point and press space.");
    while ((info.ch != ESCAPE) && !pos_target) {
        prt(prompt, 0, 0);
        auto move_fast = false;
        move_cursor_relative(info.pos.y, info.pos.x);
        {
            const PointInputDetails details{ .pos = info.pos };
            const InputContextScope input_context({ InputKind::POINT, prompt, details });
            info.ch = inkey();
        }

        switch (info.ch) {
        case ESCAPE:
            break;
        case ' ':
        case 't':
        case '.':
            if (creature.is_located_at(info.pos)) {
                info.ch = 0;
            } else {
                pos_target = info.pos;
            }

            break;
        case '>':
        case '<':
        case '+':
        case '!':
        case '"':
        case '#':
        case '$':
        case '%':
        case '&':
        case '\'':
        case '(':
        case ')': {
            info.callback = tgt_pt_symbol_call_back[info.ch];
            info.move_to_symbol(creature);
            break;
        }
        default: {
            if (rogue_like_commands) {
                if (info.is_ch_numeric()) {
                    if (info.ch != '0') {
                        info.ch -= 16;
                    }
                    info.callback = tgt_pt_symbol_call_back[info.ch];
                    info.move_to_symbol(creature);
                    break;
                }
            } else {
                if (info.ch == '5' || info.ch == '0') {
                    if (creature.is_located_at(info.pos)) {
                        info.ch = 0;
                    } else {
                        pos_target = info.pos;
                    }

                    break;
                }
            }

            const auto dir = get_keymap_dir(info.ch);
            if (isupper(info.ch)) {
                move_fast = true;
            }

            if (!dir) {
                break;
            }

            auto [dy, dx] = dir.vec();
            if (move_fast) {
                int mag = std::min(info.width / 2, info.height / 2);
                info.pos.y += dy * mag;
                info.pos.x += dx * mag;
            } else {
                info.pos.y += dy;
                info.pos.x += dx;
            }

            if (((info.pos.x < panel_col_min + info.width / 2) && (dx > 0)) || ((info.pos.x > panel_col_min + info.width / 2) && (dx < 0))) {
                dx = 0;
            }

            if (((info.pos.y < panel_row_min + info.height / 2) && (dy > 0)) || ((info.pos.y > panel_row_min + info.height / 2) && (dy < 0))) {
                dy = 0;
            }

            if ((info.pos.y >= panel_row_min + info.height) || (info.pos.y < panel_row_min) || (info.pos.x >= panel_col_min + info.width) || (info.pos.x < panel_col_min)) {
                change_panel(creature, dy, dx);
            }

            const auto &floor = *creature.get_floor();
            if (info.pos.x >= floor.width - 1) {
                info.pos.x = floor.width - 2;
            } else if (info.pos.x <= 0) {
                info.pos.x = 1;
            }

            if (info.pos.y >= floor.height - 1) {
                info.pos.y = floor.height - 2;
            } else if (info.pos.y <= 0) {
                info.pos.y = 1;
            }

            break;
        }
        }
    }

    prt("", 0, 0);
    // 場所の指定ではカーソルを動かすだけで地図には何も描いていないので、地図全体は描き直さない (画面が動いたときは verify_panel() が描き直す)
    verify_panel(creature);
    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(StatusRecalculatingFlag::MONSTER_STATUSES);
    dur.set_flag(SubWindowRedrawingFlag::OVERHEAD);
    handle_stuff(creature);
    return pos_target;
}
