/*!
 * @brief 生い立ちテーブルの整合性のテスト
 */

#include "birth/history.h"

#include <doctest/doctest.h>
#include <map>

TEST_CASE("every history chart is terminated by a roll of 100 and leads to an existing chart")
{
    std::map<int, int> last_rolls;
    for (const auto &background : backgrounds) {
        auto &last_roll = last_rolls[background.chart];
        CAPTURE(static_cast<int>(background.chart));
        CHECK(static_cast<int>(background.roll) > last_roll);
        last_roll = background.roll;
    }

    for (const auto &[chart, last_roll] : last_rolls) {
        CAPTURE(chart);
        CHECK(last_roll == 100);
    }

    for (const auto &background : backgrounds) {
        CAPTURE(static_cast<int>(background.chart));
        CHECK((background.next == 0 || last_rolls.contains(background.next)));
    }
}
