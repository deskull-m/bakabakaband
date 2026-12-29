/*!
 * @brief モンスターへ時限効果を付けるデバッグコマンドの文言生成のテスト
 */

#include "system/creature-timed-effect-types.h"
#include "wizard/wizard-monster-timed-effect.h"
#include <array>
#include <doctest/doctest.h>
#include <set>
#include <string>
#include <string_view>

TEST_CASE("monster_timed_effect_label: 7 種の効果は空でない別々の名前を持つ")
{
    constexpr auto effects = std::to_array({
        CreatureTimedEffect::SLEEP_OR_PARALYSIS,
        CreatureTimedEffect::ACCELERATION,
        CreatureTimedEffect::DECELERATION,
        CreatureTimedEffect::STUN,
        CreatureTimedEffect::CONFUSION,
        CreatureTimedEffect::FEAR,
        CreatureTimedEffect::INVULNERABILITY,
    });

    std::set<std::string_view> labels;
    for (const auto effect : effects) {
        const auto label = monster_timed_effect_label(effect);
        CHECK_FALSE(label.empty());
        labels.insert(label);
    }

    // 7 種の名前が互いに重ならない。
    CHECK(labels.size() == effects.size());
}

TEST_CASE("format_monster_timed_effect_message: 名前・効果名・残りターンを含む")
{
    const std::string name = "Grip";
    const auto effect = CreatureTimedEffect::STUN;
    const auto message = format_monster_timed_effect_message(name, effect, 42);

    CHECK(message.find(name) != std::string::npos);
    CHECK(message.find(monster_timed_effect_label(effect)) != std::string::npos);
    CHECK(message.find("42") != std::string::npos);
}

TEST_CASE("format_monster_timed_effect_message: 残りターン 0 (解除) も数値を出す")
{
    const auto message = format_monster_timed_effect_message("Fang", CreatureTimedEffect::FEAR, 0);
    CHECK(message.find('0') != std::string::npos);
    CHECK(message.find(monster_timed_effect_label(CreatureTimedEffect::FEAR)) != std::string::npos);
}
