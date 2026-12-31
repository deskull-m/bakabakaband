/*!
 * @file test-monrace-service.cpp
 * @brief 種族定義と、プレイ中の存在数を組み合わせる処理のテスト
 *
 * 残せる数の初期値 (reset_max_number)、ユニークの撃破判定 (is_dead_unique)、
 * 撃破状態の表示 (should_display)、生成可否 (can_generate) を検証する。
 * 馬鹿馬鹿独自の動員可能数 (mob_num) との組み合わせを含む。
 */

#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-population.h"
#include "system/monrace/monrace-populations.h"
#include "system/monrace/monrace-service.h"
#include "system/system-variables.h"
#include "test/system/monrace-list-test-access.h"

#include <doctest/doctest.h>

namespace {
constexpr auto service_monrace_id = static_cast<MonraceId>(1);
}

TEST_CASE("MonraceService::reset_max_number() seeds from the deployable count and the race rules")
{
    test::MonraceListTestAccess monraces;
    auto &monrace = MonraceList::get_instance().emplace(service_monrace_id);
    auto &population = MonracePopulations::get_instance().get_population(service_monrace_id);

    // 通常種族は動員可能数 (mob_num) をそのまま残せる数に写す (馬鹿馬鹿独自仕様)。
    monrace.mob_num = 9;
    population.set_max_number(0);
    MonraceService::reset_max_number(service_monrace_id);
    CHECK_EQ(population.get_max_number(), 9);

    monrace.kind_flags.set(MonsterKindType::UNIQUE);
    MonraceService::reset_max_number(service_monrace_id);
    CHECK_EQ(population.get_max_number(), MAX_UNIQUE_NUM);
    CHECK_EQ(monrace.mob_num, MAX_UNIQUE_NUM);

    monrace.kind_flags.reset(MonsterKindType::UNIQUE);
    monrace.population_flags.set(MonsterPopulationType::NAZGUL);
    MonraceService::reset_max_number(service_monrace_id);
    CHECK_EQ(population.get_max_number(), MAX_NAZGUL_NUM);
    CHECK_EQ(monrace.mob_num, MAX_NAZGUL_NUM);

    monrace.population_flags.reset(MonsterPopulationType::NAZGUL);
    monrace.population_flags.set(MonsterPopulationType::BUNBUN_STRIKER);
    MonraceService::reset_max_number(service_monrace_id);
    CHECK_EQ(population.get_max_number(), MAX_BUNBUN_NUM);
    CHECK_EQ(monrace.mob_num, MAX_BUNBUN_NUM);
}

TEST_CASE("MonraceService::is_dead_unique() needs a unique with no deployable count")
{
    test::MonraceListTestAccess monraces;
    auto &monrace = MonraceList::get_instance().emplace(service_monrace_id);

    monrace.mob_num = 1;
    CHECK_UNARY_FALSE(MonraceService::is_dead_unique(service_monrace_id));

    monrace.kind_flags.set(MonsterKindType::UNIQUE);
    CHECK_UNARY_FALSE(MonraceService::is_dead_unique(service_monrace_id));

    monrace.mob_num = 0;
    CHECK_UNARY(MonraceService::is_dead_unique(service_monrace_id));
}

TEST_CASE("MonraceService::should_display() keeps the right uniques")
{
    test::MonraceListTestAccess monraces;
    auto &monrace = MonraceList::get_instance().emplace(service_monrace_id);
    auto &population = MonracePopulations::get_instance().get_population(service_monrace_id);

    // 非ユニークは生死どちらの一覧にも出さない。
    CHECK_UNARY_FALSE(MonraceService::should_display(service_monrace_id, true));
    CHECK_UNARY_FALSE(MonraceService::should_display(service_monrace_id, false));

    monrace.kind_flags.set(MonsterKindType::UNIQUE);
    population.set_max_number(1);
    CHECK_UNARY(MonraceService::should_display(service_monrace_id, true));
    CHECK_UNARY_FALSE(MonraceService::should_display(service_monrace_id, false));

    population.set_max_number(0);
    CHECK_UNARY_FALSE(MonraceService::should_display(service_monrace_id, true));
    CHECK_UNARY(MonraceService::should_display(service_monrace_id, false));

    // 闘技場では再戦できないので、希少度が高い (rarity > 100) 生存ユニークは生の一覧から外す。
    population.set_max_number(1);
    monrace.rarity = 101;
    CHECK_UNARY_FALSE(MonraceService::should_display(service_monrace_id, true));
}

TEST_CASE("MonraceService::can_generate() respects the remaining and deployable counts")
{
    test::MonraceListTestAccess monraces;
    auto &monrace = MonraceList::get_instance().emplace(service_monrace_id);
    auto &population = MonracePopulations::get_instance().get_population(service_monrace_id);

    // 通常種族はいつでも生成できる。
    CHECK_UNARY(MonraceService::can_generate(service_monrace_id));

    monrace.kind_flags.set(MonsterKindType::UNIQUE);
    monrace.mob_num = 0;
    population.set_max_number(0);
    population.set_current_number(0);
    CHECK_UNARY_FALSE(MonraceService::can_generate(service_monrace_id));

    population.set_max_number(1);
    CHECK_UNARY(MonraceService::can_generate(service_monrace_id));

    population.set_max_number(0);
    monrace.mob_num = 1;
    CHECK_UNARY(MonraceService::can_generate(service_monrace_id));
}
