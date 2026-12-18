#include "target/target-setter.h"
#include "action/travel-execution.h"
#include "core/stuff-handler.h"
#include "core/window-redrawer.h"
#include "floor/geometry.h"
#include "floor/line-of-sight.h"
#include "game-option/cheat-options.h"
#include "game-option/game-play-options.h"
#include "game-option/input-options.h"
#include "io/cursor.h"
#include "io/input-context.h"
#include "io/input-intent.h"
#include "io/input-key-requester.h"
#include "io/screen-util.h"
#include "main/sound-of-music.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "target/projection-path-calculator.h"
#include "target/target-checker.h"
#include "target/target-describer.h"
#include "target/target-preparation.h"
#include "target/target-types.h"
#include "term/screen-processor.h"
#include "util/bit-flags-calculator.h"
#include "util/int-char-converter.h"
#include "util/string-processor.h"
#include "window/display-sub-windows.h"
#include "window/main-window-util.h"
#include <fmt/format.h>
#include <tl/optional.hpp>
#include <tuple>
#include <vector>

class TargetSetter {
public:
    TargetSetter(CreatureEntity &creature, target_type mode);
    TargetSetter(const TargetSetter &) = default;
    TargetSetter(TargetSetter &&) = default;
    TargetSetter &operator=(const TargetSetter &) = delete;
    TargetSetter &operator=(TargetSetter &&) = delete;
    void sweep_target_grids();
    const Target &get_target() const
    {
        return this->target;
    }

private:
    tl::optional<int> pick_nearest_interest_target(const Pos2D &pos, const Direction &dir);
    bool can_target_monster_at_cursor() const;
    void scroll_to_cursor();
    std::string build_key_guide(bool can_target) const;
    char examine_target_grid(std::string_view info, bool free_mode, bool can_target) const;
    void change_interest_index(int amount);
    Direction switch_target_input();
    tl::optional<int> check_panel_changed(const Direction &dir);
    tl::optional<int> sweep_targets(const Direction &dir, int panel_row_min_initial, int panel_col_min_initial);
    bool set_target_grid();
    std::string describe_grid_wizard() const;
    tl::optional<std::pair<Direction, bool>> switch_next_grid_command();
    void decide_change_panel(const Direction &dir, bool move_fast);

    CreatureEntity &player;
    target_type mode;
    Pos2D pos_target;
    bool done = false;
    std::vector<Pos2D> pos_interests; // "interesting" な座標一覧を記録する配列
    tl::optional<int> interest_index = 0; // "interesting" な座標一覧のうち現在ターゲットしているもののインデックス
    std::vector<Pos2D> path_grids; // 射線の*を描いたグリッド (射線を描き直すときと、照準を終えるときに元に戻す)
    Target target = Target::none();
};

TargetSetter::TargetSetter(CreatureEntity &creature, target_type mode)
    : player(creature)
    , mode(mode)
    , pos_target(creature.get_position())
    , pos_interests(target_set_prepare(creature, mode))
{
}

static bool set_travel_goal(CreatureEntity &creature, const Pos2D &pos)
{
    if (creature.is_located_at(pos) || !Travel::can_travel_to(*creature.get_floor(), pos)) {
        return false;
    }

    Travel::get_instance().set_goal(creature, pos);
    return true;
}

/*!
 * @brief フォーカスを当てるべきマップ描画の基準座標を指定する
 * @param creature クリーチャーへの参照
 * @param pos 変更先のフロア座標
 * @details
 * Handle a request to change the current panel
 * Return TRUE if the panel was changed.
 * Also used in do_cmd_locate
 * @return 実際に再描画が必要だった場合TRUEを返す
 */
static bool change_panel_xy(CreatureEntity &creature, const Pos2D &pos)
{
    auto dy = 0;
    auto dx = 0;
    [[maybe_unused]] const auto &[wid, hgt] = get_screen_size();
    if (pos.y < panel_row_min) {
        dy = -1;
    }

    if (pos.y > panel_row_max) {
        dy = 1;
    }

    if (pos.x < panel_col_min) {
        dx = -1;
    }

    if (pos.x > panel_col_max) {
        dx = 1;
    }

    if (!dy && !dx) {
        return false;
    }

    return change_panel(creature, dy, dx);
}

/*!
 * @brief 基準の座標から見て目標の座標が dir の方向±45°の範囲にあるかどうか判定し、その距離を返す
 *
 * @param pos_from 基準の座標
 * @param pos_to 目標の座標
 * @param dir 方向
 * @return 距離。目標の座標が dir の方向±45°の範囲にない場合 tl::nullopt
 */
static tl::optional<int> calc_target_distance(const Pos2D &pos_from, const Pos2D &pos_to, const Direction &dir)
{
    const auto [dy, dx] = dir.vec();
    const auto vec = pos_to - pos_from;
    const Pos2DVec vec_abs(std::abs(vec.y), std::abs(vec.x));

    if (dx != 0 && (vec.x * dx <= 0)) {
        return tl::nullopt;
    }
    if (dy != 0 && (vec.y * dy <= 0)) {
        return tl::nullopt;
    }

    if (dy != 0 && dx == 0 && (vec_abs.x > vec_abs.y)) {
        return tl::nullopt;
    }
    if (dx != 0 && dy == 0 && (vec_abs.y > vec_abs.x)) {
        return tl::nullopt;
    }

    // ターゲット選択用に独自の距離計算を行う
    const auto a = std::max(vec_abs.y, vec_abs.x);
    const auto b = std::min(vec_abs.y, vec_abs.x);
    const auto distance = a + a + b;

    return distance;
}

/*!
 * @brief "interesting" な座標一覧のうち、pos から dir 方向にある最も近いもののインデックスを得る。
 * @param pos 基準座標
 * @param dir 基準座標からの向き
 * @return 最も近い座標のインデックス。適切なものがない場合 tl::nullopt
 */
tl::optional<int> TargetSetter::pick_nearest_interest_target(const Pos2D &pos, const Direction &dir)
{
    tl::optional<int> nearest_interest_index;
    tl::optional<int> nearest_distance;

    for (auto i = 0; i < std::ssize(this->pos_interests); i++) {
        const auto distance = calc_target_distance(pos, this->pos_interests[i], dir);
        if (!distance) {
            continue;
        }

        if (nearest_interest_index && (*distance >= nearest_distance)) {
            continue;
        }

        nearest_interest_index = i;
        nearest_distance = *distance;
    }

    return nearest_interest_index;
}

/*!
 * @brief カーソルのマスにいるモンスターをターゲットにできるか
 * @return ターゲットにできるなら true
 * @details 興味のあるものを順に選ぶモードで、t などで決められるかの条件
 */
bool TargetSetter::can_target_monster_at_cursor() const
{
    const auto &grid = this->player.get_floor()->get_grid(this->pos_target);
    return target_able(this->player, grid.m_idx);
}

/*!
 * @brief カーソルのマスが見えるよう画面を動かし、ターゲットの選択ではカーソルのマスへの射線を表示する
 * @details 画面を動かすとモンスターの情報を更新するので、ターゲットにできるかはこの後で求める
 */
void TargetSetter::scroll_to_cursor()
{
    change_panel_xy(this->player, this->pos_target);
    if ((this->mode & TARGET_LOOK) == 0) {
        print_path(this->player, this->pos_target, this->path_grids);
    }
}

/*!
 * @brief キーの案内を作る
 * @param can_target カーソルのマスのモンスターをターゲットにできるか (できれば案内に t を含める)
 * @return キーの案内
 */
std::string TargetSetter::build_key_guide(bool can_target) const
{
    const auto &floor = *this->player.get_floor();
    std::string info;
    if (can_target) {
        info = _("q止 t決 p自 o現 +次 -前", "q,t,p,o,+,-,<dir>");
    } else {
        info = _("q止 p自 o現 +次 -前", "q,p,o,+,-,<dir>");
    }

    if (any_bits(this->mode, TARGET_LOOK)) {
        info.append(_(" g移", ",g"));
    }

    if (!cheat_sight) {
        return info;
    }

    const auto p_pos = this->player.get_position();
    const auto cheatinfo = fmt::format(" X:{} Y:{} LOS:{:d} LOP:{:d}", this->pos_target.x, this->pos_target.y, los(*this->player.get_floor(), p_pos, this->pos_target), projectable(floor, p_pos, this->pos_target));
    return info.append(cheatinfo);
}

/*!
 * @brief カーソルのマスを説明し、ターゲットの選択のキーを受け付ける
 * @param info 説明の後ろに表示するキーの案内
 * @param free_mode カーソルを任意のマスへ動かすモードか
 * @param can_target t などでカーソルのマスをターゲットにできるか
 * @return 入力したキー
 * @details 説明の途中のキー待ち (モンスターの思い出や足元のアイテムの一覧を含む) の間、ターゲットの選択の文脈を公開する。
 */
char TargetSetter::examine_target_grid(std::string_view info, bool free_mode, bool can_target) const
{
    // 任意のマスへ動かすモードでは、見るコマンドと同じく興味の無いマスも説明する
    const auto target_mode = free_mode ? i2enum<target_type>(this->mode | TARGET_LOOK) : this->mode;
    const auto is_look = any_bits(this->mode, TARGET_LOOK);
    const TargetInputDetails details{
        .look = is_look,
        .free_mode = free_mode,
        .can_target = can_target,
        .pos = this->pos_target,
    };
    const InputContextScope input_context({ InputKind::TARGET, std::string(info), details });
    while (true) {
        const auto query = examine_grid(this->player, this->pos_target.y, this->pos_target.x, target_mode, info.data());
        if (query != '\0') {
            return (use_menu && (query == '\r')) ? 't' : query;
        }
    }
}

void TargetSetter::change_interest_index(int amount)
{
    if (!this->interest_index || this->pos_interests.empty()) {
        this->interest_index = tl::nullopt;
        return;
    }
    *this->interest_index += amount;

    if (*this->interest_index >= 0 && *this->interest_index < std::ssize(this->pos_interests)) {
        return;
    }

    // wrap around
    this->interest_index = (*this->interest_index < 0) ? std::ssize(this->pos_interests) - 1 : 0;

    if (!expand_list) {
        this->done = true;
    }
}

Direction TargetSetter::switch_target_input()
{
    this->scroll_to_cursor();
    const auto can_target = this->can_target_monster_at_cursor();
    const auto info = this->build_key_guide(can_target);
    const auto query = this->examine_target_grid(info, false, can_target);
    switch (query) {
    case ESCAPE:
    case 'q':
        this->done = true;
        return Direction::none();
    case 't':
    case '.':
    case '5':
    case '0': {
        // 説明の途中でモンスターの情報が変わることがあるので、決めるときに確かめ直す
        if (!this->can_target_monster_at_cursor()) {
            bell();
            return Direction::none();
        }

        const auto &grid = this->player.get_floor()->get_grid(this->pos_target);
        health_track(this->player, grid.m_idx);
        this->target = Target::create_monster_target(this->player, grid.m_idx);
        this->done = true;
        return Direction::none();
    }
    case ' ':
    case '*':
    case '+':
        this->change_interest_index(1);
        return Direction::none();
    case '-':
        this->change_interest_index(-1);
        return Direction::none();
    case 'p': {
        // 射線は次の print_path() で消えるので、ここでは地図全体を描き直さない (画面が動いたときは verify_panel() が描き直す)
        verify_panel(this->player);
        auto &dur = DeferredUpdateRequests::get_instance();
        dur.set_flag(StatusRecalculatingFlag::MONSTER_STATUSES);
        dur.set_flag(SubWindowRedrawingFlag::OVERHEAD);
        handle_stuff(this->player);
        this->pos_interests = target_set_prepare(this->player, this->mode);
        this->pos_target = this->player.get_position();
    }
        [[fallthrough]];
    case 'o':
        this->interest_index = tl::nullopt;
        return Direction::none();
    case 'm':
        return Direction::none();
    case 'g':
        this->done = set_travel_goal(this->player, this->pos_target);
        return Direction::none();
    default: {
        const char queried_command = rogue_like_commands ? 'x' : 'l';
        if (query != queried_command) {
            const auto dir = get_keymap_dir(query);
            if (!dir) {
                bell();
            }

            return dir;
        }

        this->change_interest_index(1);
        return Direction::none();
    }
    }
}

/*!
 * @brief カーソル移動に伴い、描画範囲、"interesting" 座標リスト、現在のターゲットを更新する。
 * @return カーソル移動によって "interesting" な座標が選択されたらそのインデックス、そうでなければ tl::nullopt
 */
tl::optional<int> TargetSetter::check_panel_changed(const Direction &dir)
{
    // 描画範囲が変化した場合、"interesting" 座標リストおよび現在のターゲットを更新する必要がある。

    // "interesting" 座標を探す起点。
    const auto is_point_interest = (this->interest_index && *this->interest_index < std::ssize(this->pos_interests));
    const auto pos = is_point_interest ? this->pos_interests[*this->interest_index] : this->pos_target;

    // 新たな描画範囲を用いて "interesting" 座標リストを更新。
    this->pos_interests = target_set_prepare(this->player, this->mode);

    // 新たな "interesting" 座標一覧からターゲットを探す。
    return pick_nearest_interest_target(pos, dir);
}

/*!
 * @brief カーソル移動方向に "interesting" な座標がなかったとき、画面外まで探す。
 *
 * @return 画面外を探し "interesting" な座標が見つかった場合はそのインデックス、それでも見つからなければ tl::nullopt
 */
tl::optional<int> TargetSetter::sweep_targets(const Direction &dir, int panel_row_min_initial, int panel_col_min_initial)
{
    auto [dy, dx] = dir.vec();
    while (change_panel(this->player, dy, dx)) {
        // カーソル移動に伴い、必要なだけ描画範囲を更新。
        // "interesting" 座標リストおよび現在のターゲットも更新。
        const auto target_index = this->check_panel_changed(dir);
        if (target_index) {
            return target_index;
        }
    }

    panel_row_min = panel_row_min_initial;
    panel_col_min = panel_col_min_initial;
    panel_bounds_center();

    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(StatusRecalculatingFlag::MONSTER_STATUSES);
    dur.set_flag(MainWindowRedrawingFlag::MAP);
    dur.set_flag(SubWindowRedrawingFlag::OVERHEAD);
    handle_stuff(this->player);

    this->pos_interests = target_set_prepare(this->player, this->mode);

    auto &[y, x] = this->pos_target;
    x += dx;
    y += dy;
    const auto [wid, hgt] = get_screen_size();
    if (((x < panel_col_min + wid / 2) && (dx > 0)) || ((x > panel_col_min + wid / 2) && (dx < 0))) {
        dx = 0;
    }

    if (((y < panel_row_min + hgt / 2) && (dy > 0)) || ((y > panel_row_min + hgt / 2) && (dy < 0))) {
        dy = 0;
    }

    if ((y >= panel_row_min + hgt) || (y < panel_row_min) || (x >= panel_col_min + wid) || (x < panel_col_min)) {
        if (change_panel(this->player, dy, dx)) {
            this->pos_interests = target_set_prepare(this->player, this->mode);
        }
    }

    const auto &floor = *this->player.get_floor();
    x = std::clamp(x, 1, floor.width - 2);
    y = std::clamp(y, 1, floor.height - 2);
    return tl::nullopt;
}

bool TargetSetter::set_target_grid()
{
    if (this->pos_interests.empty() || !this->interest_index) {
        return false;
    }

    this->pos_target = this->pos_interests[*this->interest_index];

    fix_floor_item_list(this->player, this->pos_target);

    const auto dir = this->switch_target_input();
    if (!dir) {
        return true;
    }

    auto target_index = pick_nearest_interest_target(this->pos_interests[*this->interest_index], dir);
    if (!target_index) {
        target_index = this->sweep_targets(dir, panel_row_min, panel_col_min);
    }
    this->interest_index = target_index;
    return true;
}

std::string TargetSetter::describe_grid_wizard() const
{
    if (!cheat_sight) {
        return "";
    }

    const auto &floor = *this->player.get_floor();
    const auto &grid = floor.get_grid(this->pos_target);
    constexpr auto fmt = " X:{} Y:{} LOS:{:d} LOP:{:d} SPECIAL:{}";
    const auto p_pos = this->player.get_position();
    const auto is_los = los(floor, p_pos, this->pos_target);
    const auto is_projectable = projectable(floor, p_pos, this->pos_target);
    const auto cheatinfo = fmt::format(fmt, this->pos_target.x, this->pos_target.y, is_los, is_projectable, grid.special);
    return cheatinfo;
}

/*!
 * @brief 隣接マスへのターゲット切り替えモードでのコマンドを処理する
 *
 * @return 移動方向と早く移動するかどうかのペア。移動しない場合はtl::nullopt
 */
tl::optional<std::pair<Direction, bool>> TargetSetter::switch_next_grid_command()
{
    std::string info = _("q止 t決 p自 m近 +次 -前", "q,t,p,m,+,-,<dir>");
    if (any_bits(this->mode, TARGET_LOOK)) {
        info.append(_(" g移", ",g"));
    }
    info.append(this->describe_grid_wizard());
    // 任意のマスへ動かすモードでは、どのマスもターゲットにできる
    const auto query = this->examine_target_grid(info, true, true);
    switch (query) {
    case ESCAPE:
    case 'q':
        this->done = true;
        return tl::nullopt;
    case 't':
    case '.':
    case '5':
    case '0':
        this->target = Target::create_grid_target(this->player, this->pos_target);
        this->done = true;
        return tl::nullopt;
    case 'p': {
        // 射線は次の print_path() で消えるので、ここでは地図全体を描き直さない (画面が動いたときは verify_panel() が描き直す)
        verify_panel(this->player);
        auto &dur = DeferredUpdateRequests::get_instance();
        dur.set_flag(StatusRecalculatingFlag::MONSTER_STATUSES);
        dur.set_flag(SubWindowRedrawingFlag::OVERHEAD);
        handle_stuff(this->player);
        this->pos_interests = target_set_prepare(this->player, this->mode);
        this->pos_target = this->player.get_position();
        return tl::nullopt;
    }
    case 'o':
        // ターゲット時の「m近」「o現」の切り替え
        // すでに「o現」の時にoを押してもなにも起きない
        return tl::nullopt;
    case ' ':
    case '*':
    case '+':
    case '-':
    case 'm': {
        const auto begin = this->pos_interests.begin();
        const auto end = this->pos_interests.end();
        const auto interest = std::min_element(begin, end, [&](const auto &lhs, const auto &rhs) {
            return Grid::calc_distance(this->pos_target, lhs) < Grid::calc_distance(this->pos_target, rhs);
        });
        if (interest != end) {
            this->interest_index = std::distance(this->pos_interests.begin(), interest);
        } else {
            this->interest_index = tl::nullopt;
        }

        return tl::nullopt;
    }
    case 'g':
        this->done = set_travel_goal(this->player, this->pos_target);
        return tl::nullopt;
    default:
        const auto dir = get_keymap_dir(query);
        if (!dir) {
            bell();
            return tl::nullopt;
        }

        const auto move_fast = isupper(query) != 0;
        return std::make_pair(dir, move_fast);
    }
}

void TargetSetter::decide_change_panel(const Direction &dir, bool move_fast)
{
    auto [dy, dx] = dir.vec();
    auto &[y, x] = this->pos_target;
    const auto [wid, hgt] = get_screen_size();
    const auto mag = move_fast ? std::min(wid / 2, hgt / 2) : 1;
    x += dx * mag;
    y += dy * mag;

    if (((x < panel_col_min + wid / 2) && (dx > 0)) || ((x > panel_col_min + wid / 2) && (dx < 0))) {
        dx = 0;
    }

    if (((y < panel_row_min + hgt / 2) && (dy > 0)) || ((y > panel_row_min + hgt / 2) && (dy < 0))) {
        dy = 0;
    }

    auto should_change_panel = y >= panel_row_min + hgt;
    should_change_panel |= y < panel_row_min;
    should_change_panel |= x >= panel_col_min + wid;
    should_change_panel |= x < panel_col_min;
    if (should_change_panel && change_panel(this->player, dy, dx)) {
        this->pos_interests = target_set_prepare(this->player, this->mode);
    }

    const auto &floor = *this->player.get_floor();
    x = std::clamp(x, 1, floor.width - 2);
    y = std::clamp(y, 1, floor.height - 2);
}

void TargetSetter::sweep_target_grids()
{
    while (!this->done) {
        if (this->set_target_grid()) {
            continue;
        }

        if ((this->mode & TARGET_LOOK) == 0) {
            print_path(this->player, this->pos_target, this->path_grids);
        }

        fix_floor_item_list(this->player, this->pos_target);

        if (auto dir_and_velocity = this->switch_next_grid_command(); dir_and_velocity) {
            const auto &[dir, move_fast] = *dir_and_velocity;
            this->decide_change_panel(dir, move_fast);
        }
    }

    erase_path(this->player, this->path_grids);
}

/*
 * Handle "target" and "look".
 */
/*!
 * @brief 座標で指定された意図 (3D 表示のクリックなど) からターゲットを決める (#9296)
 * @details 見えていて狙えるモンスターがいればそのモンスター、いなければその場所をターゲットにする
 */
static tl::optional<Target> decide_target_from_intent(CreatureEntity &creature, target_type mode)
{
    if (any_bits(mode, TARGET_LOOK)) {
        return tl::nullopt;
    }

    const auto pos = take_point_intent(PointIntentPurpose::TARGET);
    if (!pos) {
        return tl::nullopt;
    }

    const auto &floor = *creature.get_floor();
    if (!floor.contains(*pos, FloorBoundary::OUTER_WALL_INCLUSIVE)) {
        return Target::none();
    }

    const auto &grid = floor.get_grid(*pos);
    if (grid.has_monster() && target_able(creature, grid.m_idx)) {
        health_track(creature, grid.m_idx);
        return Target::create_monster_target(creature, grid.m_idx);
    }

    return Target::create_grid_target(creature, *pos);
}

Target target_set(CreatureEntity &creature, target_type mode)
{
    if (auto target = decide_target_from_intent(creature, mode); target) {
        Target::set_last_target(*target);
        return *target;
    }

    TargetSetter ts(creature, mode);
    ts.sweep_target_grids();
    prt("", 0, 0);
    // 射線は sweep_target_grids() で消してあるので、ここでは地図全体を描き直さない (画面が動いたときは verify_panel() が描き直す)
    verify_panel(creature);
    auto &dur = DeferredUpdateRequests::get_instance();
    dur.set_flag(StatusRecalculatingFlag::MONSTER_STATUSES);
    static constexpr auto flags = {
        SubWindowRedrawingFlag::OVERHEAD,
        SubWindowRedrawingFlag::FLOOR_ITEMS,
    };
    dur.set_flags(flags);
    handle_stuff(creature);
    Target::set_last_target(ts.get_target());
    return ts.get_target();
}
