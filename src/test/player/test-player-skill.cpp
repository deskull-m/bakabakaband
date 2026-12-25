/*!
 * @brief PlayerSkill のテスト
 */

#include "locale/multibyte-char.h"
#include "player/player-skill.h"
#include <doctest/doctest.h>
#include <string>
#include <string_view>

/*!
 * @brief 魔法の一覧の熟練度の略記が、表記の先頭の 3 桁を ']' で閉じたものになることを確かめる
 * @details 以前はバイト数で切っていたため、内部の文字コードが UTF-8 の日本語版では漢字の途中で切れ、
 * 一覧の行が表示されなかった (hengband#6190)。
 */
TEST_CASE("PlayerSkill::skill_rank_abbrev keeps whole characters within 3 columns and closes with a bracket")
{
    for (const auto rank : { PlayerSkillRank::UNSKILLED, PlayerSkillRank::BEGINNER, PlayerSkillRank::SKILLED, PlayerSkillRank::EXPERT, PlayerSkillRank::MASTER }) {
        CAPTURE(static_cast<int>(rank));
        const std::string_view rank_str = PlayerSkill::skill_rank_str(rank);
        const auto abbrev = PlayerSkill::skill_rank_abbrev(rank);
        const auto body_length = abbrev.size() - 1;
        CHECK(str_display_width(abbrev) == 4);
        CHECK(abbrev.back() == ']');
        CHECK(rank_str.starts_with(std::string_view(abbrev).substr(0, body_length)));
        CHECK(is_mb_char_boundary(rank_str, body_length));
    }

    // bakabakaband の熟練度表記 (skill_rank_str) は言語・文字コードに依らず ASCII の "[E]" 〜 "[A]" なので、
    // 先頭 3 桁を ']' で閉じた略記は "[E]]" 〜 "[A]]" になる (元々バイト数で切っていた頃と同じ表記)。
    // 上流 (hengband) の "[初心]" のような多バイトの表記は持たないため、#6190 のような途中で切れる不具合は生じない。
    CHECK(PlayerSkill::skill_rank_abbrev(PlayerSkillRank::UNSKILLED) == "[E]]");
    CHECK(PlayerSkill::skill_rank_abbrev(PlayerSkillRank::MASTER) == "[A]]");
}
