#include "definitions-reader/parse-error-types.h"
#include "definitions-reader/spell-reader.h"
#include "realm/realm-types.h"
#include "system/spell-info-list.h"
#include "system/system-variables.h"
#include "test/definitions-reader/scoped-reader-state.h"
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace {
nlohmann::json make_spell(int id, const std::string &tag)
{
    return {
        { "spell_id", id },
        { "spell_tag", tag },
        { "name", { { "ja", tag }, { "en", tag } } },
        { "description", { { "ja", tag + " description" }, { "en", tag + " description" } } },
        { "learn_level", 10 },
        { "mana_cost", 20 },
        { "difficulty", 30 },
        { "first_cast_exp_rate", 40 },
    };
}

nlohmann::json make_realm(const std::string &name, const nlohmann::json &first_book_spells)
{
    return { { "name", name }, { "books", nlohmann::json::array({ { { "spells", first_book_spells } } }) } };
}

//! 呪文定義リストの読み込みテスト用に、メッセージ抑止とリスト初期化をまとめて行う。
class SpellStateGuard {
public:
    SpellStateGuard()
    {
        SpellInfoList::get_instance().initialize();
    }
    SpellStateGuard(const SpellStateGuard &) = delete;
    SpellStateGuard &operator=(const SpellStateGuard &) = delete;

private:
    test::ScopedReaderState reader_state;
};
}

TEST_CASE("SpellReader stores the base values of each spell")
{
    SpellStateGuard guard;
    auto &spells = SpellInfoList::get_instance();
    SpellReader::Session session;

    auto first = make_spell(0, "first");
    first["learn_level"] = 1;
    first["mana_cost"] = 2;
    first["difficulty"] = 3;
    first["first_cast_exp_rate"] = 4;
    auto second = make_spell(8, "second");
    second["learn_level"] = 45;
    second["mana_cost"] = 90;
    second["difficulty"] = 85;
    second["first_cast_exp_rate"] = 250;

    const auto data = make_realm("LIFE", nlohmann::json::array({ first, second }));
    REQUIRE(SpellReader(data, spells, session).read() == ParseErrorType::NONE);

    const auto &base_first = spells.get_spell_info(RealmType::LIFE, 0).base;
    CHECK(base_first.get_learn_level() == 1);
    CHECK(base_first.smana == 2);
    CHECK(base_first.sfail == 3);
    CHECK(base_first.sexp == 4);
    const auto &base_second = spells.get_spell_info(RealmType::LIFE, 8).base;
    CHECK(base_second.get_learn_level() == 45);
    CHECK(base_second.smana == 90);
    CHECK(base_second.sfail == 85);
    CHECK(base_second.sexp == 250);
}

TEST_CASE("SpellReader accepts base values only within their ranges")
{
    SpellStateGuard guard;
    auto &spells = SpellInfoList::get_instance();

    struct BaseRange {
        const char *field;
        int minimum;
        int maximum;
    };
    // 消費MP・初回経験値倍率の上限は reader の MAX_SPELL_BASE_VALUE (short の最大値 / 16 = 2047) に合わせる。
    // 習得レベルの上限は reader が PY_MAX_LEVEL を使う (schema の上限 50 より緩く、bakaba では 60)。
    const std::vector<BaseRange> ranges = {
        { "learn_level", 1, PY_MAX_LEVEL },
        { "mana_cost", 1, 2047 },
        { "difficulty", 0, 100 },
        { "first_cast_exp_rate", 0, 2047 },
    };
    for (const auto &range : ranges) {
        CAPTURE(range.field);
        for (const auto value : { range.minimum, range.maximum }) {
            CAPTURE(value);
            auto spell = make_spell(0, "edge");
            spell[range.field] = value;
            SpellReader::Session session;
            const auto data = make_realm("LIFE", nlohmann::json::array({ spell }));
            CHECK(SpellReader(data, spells, session).read() == ParseErrorType::NONE);
        }
        for (const auto value : { range.minimum - 1, range.maximum + 1 }) {
            CAPTURE(value);
            auto spell = make_spell(1, "outside");
            spell[range.field] = value;
            SpellReader::Session session;
            const auto data = make_realm("LIFE", nlohmann::json::array({ spell }));
            CHECK(SpellReader(data, spells, session).read() == ParseErrorType::INVALID_VALUE);
            CHECK_FALSE(spells.get_spell_id(RealmType::LIFE, "outside"));
        }
    }
}

TEST_CASE("SpellReader rejects the class-only unlearnable base learn level")
{
    SpellStateGuard guard;
    auto &spells = SpellInfoList::get_instance();

    // 習得できない魔法は職業ごとの定義の unlearnable で表し、基準値の習得レベルは最大レベルまで。
    auto unlearnable = make_spell(2, "unlearnable");
    unlearnable["learn_level"] = 99;
    SpellReader::Session session;
    const auto data = make_realm("LIFE", nlohmann::json::array({ unlearnable }));
    CHECK(SpellReader(data, spells, session).read() == ParseErrorType::INVALID_VALUE);
}
