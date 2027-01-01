/*!
 * @file test-monrace-service.cpp
 * @brief 種族定義と、プレイ中の存在数を組み合わせる処理のテスト
 *
 * 残せる数の初期値 (reset_max_number) とロード後の復元 (restore_max_numbers)、ユニークの撃破判定 (is_dead_unique)、
 * ユニークの在階判定 (is_unique_on_floor)、
 * 撃破状態の表示 (should_display)、生成可否 (can_generate) を検証する。
 * 馬鹿馬鹿独自の動員可能数 (mob_num) との組み合わせを含む。
 */

#include "system/enums/monrace/monrace-id.h"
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

TEST_CASE("MonraceService::restore_max_numbers() follows the loaded deployable counts")
{
    test::MonraceListTestAccess monraces;
    auto &list = MonraceList::get_instance();
    const auto &populations = MonracePopulations::get_instance();
    constexpr auto living_id = static_cast<MonraceId>(1);
    constexpr auto dead_id = static_cast<MonraceId>(2);
    constexpr auto nazgul_id = static_cast<MonraceId>(3);
    constexpr auto normal_id = static_cast<MonraceId>(4);
    for (const auto monrace_id : { living_id, dead_id, MonraceId::BANORLUPART, MonraceId::BANOR, MonraceId::LUPART }) {
        auto &monrace = list.emplace(monrace_id);
        monrace.kind_flags.set(MonsterKindType::UNIQUE);
        monrace.mob_num = 1;
    }

    list.get_monrace(dead_id).mob_num = 0;
    auto &nazgul = list.emplace(nazgul_id);
    nazgul.population_flags.set(MonsterPopulationType::NAZGUL);
    nazgul.mob_num = 3;
    list.emplace(normal_id).mob_num = 7;
    MonracePopulations::get_instance().get_population(normal_id).set_max_number(9);

    MonraceService::restore_max_numbers();
    CHECK_EQ(populations.get_population(living_id).get_max_number(), 1);
    CHECK_EQ(populations.get_population(dead_id).get_max_number(), 0);
    CHECK_EQ(populations.get_population(nazgul_id).get_max_number(), 3);
    CHECK_EQ(populations.get_population(normal_id).get_max_number(), 9);
    CHECK_EQ(populations.get_population(MonraceId::BANORLUPART).get_max_number(), 1);

    // 分離した片方を倒すと、合体した方も撃破済みになる。もう片方は生きている。
    list.get_monrace(MonraceId::BANOR).mob_num = 0;
    MonraceService::restore_max_numbers();
    CHECK_EQ(populations.get_population(MonraceId::BANOR).get_max_number(), 0);
    CHECK_EQ(populations.get_population(MonraceId::BANORLUPART).get_max_number(), 0);
    CHECK_EQ(populations.get_population(MonraceId::LUPART).get_max_number(), 1);

    // 合体した方を倒すと、分離した方も全て撃破済みになる。
    list.get_monrace(MonraceId::BANOR).mob_num = 1;
    list.get_monrace(MonraceId::BANORLUPART).mob_num = 0;
    MonraceService::restore_max_numbers();
    CHECK_EQ(populations.get_population(MonraceId::BANORLUPART).get_max_number(), 0);
    CHECK_EQ(populations.get_population(MonraceId::BANOR).get_max_number(), 0);
    CHECK_EQ(populations.get_population(MonraceId::LUPART).get_max_number(), 0);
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

TEST_CASE("MonraceService::is_unique_on_floor() needs a unique that exists on the floor")
{
    test::MonraceListTestAccess monraces;
    auto &monrace = MonraceList::get_instance().emplace(service_monrace_id);
    auto &population = MonracePopulations::get_instance().get_population(service_monrace_id);

    // 通常種族は何体いても対象外。
    population.set_current_number(2);
    CHECK_UNARY_FALSE(MonraceService::is_unique_on_floor(service_monrace_id));

    monrace.kind_flags.set(MonsterKindType::UNIQUE);
    CHECK_UNARY(MonraceService::is_unique_on_floor(service_monrace_id));

    population.reset_current_numbers();
    CHECK_UNARY_FALSE(MonraceService::is_unique_on_floor(service_monrace_id));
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
