/*!
 * @brief 性格の性別制限のテスト
 */

#include "player/player-personality.h"
#include "player/player-sex.h"
#include <doctest/doctest.h>

TEST_CASE("is_personality_allowed_for_sex: 女性・男性は自分の性別に限定された性格だけを選べる")
{
    CHECK(is_personality_allowed_for_sex(PERSONALITY_SEXY, SEX_FEMALE));
    CHECK(is_personality_allowed_for_sex(PERSONALITY_MESUGAKI, SEX_FEMALE));
    CHECK_FALSE(is_personality_allowed_for_sex(PERSONALITY_LUCKY, SEX_FEMALE));

    CHECK(is_personality_allowed_for_sex(PERSONALITY_LUCKY, SEX_MALE));
    CHECK_FALSE(is_personality_allowed_for_sex(PERSONALITY_SEXY, SEX_MALE));
    CHECK_FALSE(is_personality_allowed_for_sex(PERSONALITY_MESUGAKI, SEX_MALE));
}

TEST_CASE("is_personality_allowed_for_sex: 両性は女性限定・男性限定のどちらも選べる")
{
    CHECK(is_personality_allowed_for_sex(PERSONALITY_SEXY, SEX_BISEXUAL));
    CHECK(is_personality_allowed_for_sex(PERSONALITY_MESUGAKI, SEX_BISEXUAL));
    CHECK(is_personality_allowed_for_sex(PERSONALITY_LUCKY, SEX_BISEXUAL));
}

TEST_CASE("is_personality_allowed_for_sex: 無性と未設定は性別限定の性格を選べない")
{
    for (const auto psex : { SEX_ASEXUAL, SEX_NONE }) {
        CHECK_FALSE(is_personality_allowed_for_sex(PERSONALITY_SEXY, psex));
        CHECK_FALSE(is_personality_allowed_for_sex(PERSONALITY_MESUGAKI, psex));
        CHECK_FALSE(is_personality_allowed_for_sex(PERSONALITY_LUCKY, psex));
    }
}

TEST_CASE("is_personality_allowed_for_sex: 制限の無い性格はどの性別でも選べる")
{
    for (const auto psex : { SEX_FEMALE, SEX_MALE, SEX_BISEXUAL, SEX_ASEXUAL, SEX_NONE }) {
        CHECK(is_personality_allowed_for_sex(PERSONALITY_ORDINARY, psex));
        CHECK(is_personality_allowed_for_sex(PERSONALITY_LAZY, psex));
        CHECK(is_personality_allowed_for_sex(PERSONALITY_PATIENT, psex));
    }
}
