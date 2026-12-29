/*!
 * @brief 生い立ちテーブルの整合性のテスト
 */

#include "birth/history.h"

#include <doctest/doctest.h>
#include <set>

TEST_CASE("every history chart has an entry for the highest roll and leads to an existing chart")
{
    std::set<int> charts;
    std::set<int> terminated_charts;
    for (const auto &background : backgrounds) {
        charts.insert(background.chart);
        if (background.roll == 100) {
            terminated_charts.insert(background.chart);
        }
    }

    CHECK(charts == terminated_charts);
    for (const auto &background : backgrounds) {
        const auto next = static_cast<int>(background.next);
        CAPTURE(next);
        CHECK((next == 0 || charts.contains(next)));
    }
}
