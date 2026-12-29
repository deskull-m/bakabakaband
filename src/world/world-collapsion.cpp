#include "world/world-collapsion.h"
#include "market/arena-entry.h"
#include "object-enchant/tr-flags.h"
#include "player/player-status-flags.h"
#include "system/creature-entity.h"
#include "world/world.h"
#include <algorithm>
#include <cmath>
#include <limits>

WorldCollapsion world_collapsion;
WorldCollapsion *wc_ptr = &world_collapsion;

WorldCollapsion::WorldCollapsion()
{
    this->collapse_degree = 0;
}

bool WorldCollapsion::is_blown_away()
{
    return this->collapse_degree >= OVER_COLLAPSION_DEGREE;
}

/*!
 * @brief 時空崩壊度自然進行度計算
 */
void WorldCollapsion::plus_timed_world_collapsion(AngbandWorld *w_ptr, CreatureEntity &creature, int multi)
{
    auto &entries = ArenaEntryList::get_instance();
    if (w_ptr->total_winner && entries.get_current_entry() >= entries.get_max_entries()) {
        return;
    }
    if (get_player_flags(creature, TR_WORLD_END)) {
        multi *= 2;
    }
    if (w_ptr->total_winner) {
        multi /= 3;
    }
    this->add_degree(std::max(1, static_cast<int>(std::round(std::sqrt(w_ptr->game_turn / 2000)) * multi)));
}

/*!
 * @brief 時空崩壊度に伴う深層モンスター加算処理
 */
DEPTH WorldCollapsion::plus_monster_level()
{
    int pow = this->collapse_degree / OVER_COLLAPSION_DEGREE / 2; // 0-50
    return pow > randint1(100) ? randint1(pow) : 0;
}

/*!
 * @brief 時空崩壊度単純増減
 */
void WorldCollapsion::plus_collapsion(int value)
{
    this->add_degree(value);
}

/*!
 * @brief 時空崩壊度比率増減(万分率変動)
 */
void WorldCollapsion::plus_perm_collapsion(int permyriad)
{
    // 32 ビットで掛けると桁あふれして増減の符号が反転する (#9959)
    const int64_t base = permyriad > 0 ? OVER_COLLAPSION_DEGREE - this->collapse_degree : this->collapse_degree;
    this->add_degree(base * permyriad / 10000);
}

/*!
 * @brief 時空崩壊度を設定する
 * @param degree 時空崩壊度
 * @details 0 未満にはしない。負になると、崩壊度 0 以上を生成条件とする通常のモンスターが一切生成されなくなる。
 */
void WorldCollapsion::set_degree(int64_t degree)
{
    constexpr int64_t max_degree = std::numeric_limits<int32_t>::max();
    this->collapse_degree = static_cast<int32_t>(std::clamp<int64_t>(degree, 0, max_degree));
}

void WorldCollapsion::add_degree(int64_t value)
{
    this->set_degree(this->collapse_degree + value);
}

/*!
 * @brief 時空崩壊度比率取得
 */
int WorldCollapsion::get_collapsion_parcentage() const
{
    return this->collapse_degree / 1000000LL; // 0-100
}
