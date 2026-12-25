/*!
 * @file test-monster-hostility-propagation.cpp
 * @brief 友好モンスターの敵対化時に被召喚者を集める collect_summoned_followers の境界 (Issue #353)
 */

#include "monster/monster-flag-types.h"
#include "monster/monster-status-setter.h"
#include "system/creature-entity.h"
#include "system/floor/floor-info.h"
#include "system/floor/monster-corpse.h"
#include "system/grid-type-definition.h"
#include <algorithm>
#include <doctest/doctest.h>
#include <memory>

namespace {
//! フロアの m_idx 番目を「親 parent を持つ (友好なら friendly=true)」個体に仕立てる。
//! 引数は int で受け、MONSTER_IDX (int16_t) への変換は明示する (MSVC /Wall の C4242 回避)。
void make_follower(FloorType &floor, int m_idx, int parent, bool friendly)
{
    auto &monster = floor.m_list[m_idx];
    monster.set_parent_m_idx(static_cast<MONSTER_IDX>(parent));
    if (friendly) {
        monster.set_constant_flag(MonsterConstantFlagType::FRIENDLY);
    }
}

bool contains(const std::vector<MONSTER_IDX> &followers, int m_idx)
{
    return std::find(followers.begin(), followers.end(), static_cast<MONSTER_IDX>(m_idx)) != followers.end();
}
}

TEST_CASE("collect_summoned_followers")
{
    auto floor_ptr = std::make_unique<FloorType>();
    auto &floor = *floor_ptr;

    SUBCASE("leader_m_idx <= 0 なら空を返す")
    {
        CHECK(collect_summoned_followers(floor, 0).empty());
        CHECK(collect_summoned_followers(floor, -1).empty());
    }

    SUBCASE("直接の友好な被召喚者だけを集め、親無し・敵対の個体は除く")
    {
        make_follower(floor, 2, 1, true); // 親=リーダー(1)・友好
        make_follower(floor, 3, 1, true); // 親=リーダー・友好
        make_follower(floor, 4, 0, true); // 親=0 (護衛・独立) → リーダーの子ではない
        make_follower(floor, 5, 1, false); // 親=リーダーだが既に敵対 → 除外

        const auto followers = collect_summoned_followers(floor, 1);
        CHECK(followers.size() == 2);
        CHECK(contains(followers, 2));
        CHECK(contains(followers, 3));
        CHECK_FALSE(contains(followers, 4));
        CHECK_FALSE(contains(followers, 5));
    }

    SUBCASE("孫・ひ孫まで再帰的に集める")
    {
        make_follower(floor, 2, 1, true); // 子
        make_follower(floor, 3, 2, true); // 孫
        make_follower(floor, 4, 3, true); // ひ孫

        const auto followers = collect_summoned_followers(floor, 1);
        CHECK(followers.size() == 3);
        CHECK(contains(followers, 2));
        CHECK(contains(followers, 3));
        CHECK(contains(followers, 4));
    }

    SUBCASE("敵対している中間ノードはその先の部分木を遮る")
    {
        make_follower(floor, 2, 1, true); // 友好な子
        make_follower(floor, 3, 1, false); // 敵対の子
        make_follower(floor, 4, 3, true); // 敵対の子 3 の下の友好な孫 → 到達しない

        const auto followers = collect_summoned_followers(floor, 1);
        CHECK(followers.size() == 1);
        CHECK(contains(followers, 2));
        CHECK_FALSE(contains(followers, 4));
    }

    SUBCASE("リーダー自身への逆リンク (循環) でも停止しリーダーは含まない")
    {
        make_follower(floor, 2, 1, true); // 子
        // リーダー(1) の親を子(2) に向けて循環を作る
        floor.m_list[1].set_parent_m_idx(static_cast<MONSTER_IDX>(2));
        floor.m_list[1].set_constant_flag(MonsterConstantFlagType::FRIENDLY);

        const auto followers = collect_summoned_followers(floor, 1);
        CHECK(followers.size() == 1);
        CHECK(contains(followers, 2));
        CHECK_FALSE(contains(followers, 1));
    }

    SUBCASE("リーダーに繋がらない別の循環は集めない")
    {
        make_follower(floor, 2, 1, true); // リーダーの子
        make_follower(floor, 3, 4, true); // 4↔5 の循環 (リーダーと無関係)
        make_follower(floor, 4, 5, true);
        make_follower(floor, 5, 4, true);

        const auto followers = collect_summoned_followers(floor, 1);
        CHECK(followers.size() == 1);
        CHECK(contains(followers, 2));
        CHECK_FALSE(contains(followers, 3));
        CHECK_FALSE(contains(followers, 4));
        CHECK_FALSE(contains(followers, 5));
    }
}
