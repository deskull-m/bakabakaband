/*!
 * @brief 制御サーバの state 出力のテスト
 */

#include "bot/bot-json-output.h"

#include "locale/localized-string.h"
#include "object-enchant/tr-types.h"
#include "player/player-known-flags.h"
#include "system/creature-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "test/system/monrace-records-test-access.h"
#include "util/enum-converter.h"
#include "view/observable-world.h"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>
#include <string>
#include <utility>
#include <vector>

TEST_CASE("make_bot_pet_row_json hides the race while hallucinating")
{
    test::MonraceRecordsTestAccess monraces;
    auto &monrace = MonraceList::get_instance().emplace(static_cast<MonraceId>(1));
    monrace.name = LocalizedString("Test pet", "Test pet");
    CreatureEntity monster;
    monster.set_r_idx(static_cast<MonraceId>(1));
    CHECK(make_bot_pet_row_json(5, monster, false) == nlohmann::json{ { "index", 5 }, { "race_id", 1 }, { "name", "Test pet" } });
    CHECK(make_bot_pet_row_json(5, monster, true) == nlohmann::json{ { "index", 5 }, { "hallucinated", true } });
}

TEST_CASE("make_bot_visible_monster_json writes the observed creature")
{
    test::MonraceRecordsTestAccess monraces;
    auto &monrace = MonraceList::get_instance().emplace(static_cast<MonraceId>(1));
    monrace.name = LocalizedString("Test orc", "Test orc");

    ObservedCreature observed;
    observed.m_idx = 7;
    observed.race_id = 1;
    observed.health = ObservedHealth::BADLY_WOUNDED;
    observed.flags = OBSERVED_CREATURE_ASLEEP | OBSERVED_CREATURE_FEARFUL | OBSERVED_CREATURE_FRIENDLY;
    CHECK(make_bot_visible_monster_json(observed) == nlohmann::json{
                                                         { "index", 7 },
                                                         { "race_id", 1 },
                                                         { "name", "Test orc" },
                                                         { "health", "badly_wounded" },
                                                         { "asleep", true },
                                                         { "stunned", false },
                                                         { "confused", false },
                                                         { "fearful", true },
                                                         { "friendly", true },
                                                         { "pet", false },
                                                     });

    const std::pair<ObservedHealth, const char *> bands[] = {
        { ObservedHealth::UNHURT, "unhurt" },
        { ObservedHealth::LIGHTLY_WOUNDED, "lightly_wounded" },
        { ObservedHealth::WOUNDED, "wounded" },
        { ObservedHealth::ALMOST_DEAD, "almost_dead" },
    };
    for (const auto &[health, name] : bands) {
        observed.health = health;
        CHECK(make_bot_visible_monster_json(observed)["health"] == name);
    }

    // 幻覚中はワールドモデルが正体を伏せており、位置の手掛かりと敵か味方かだけを出す
    ObservedCreature hallucinated;
    hallucinated.m_idx = 7;
    hallucinated.flags = OBSERVED_CREATURE_HALLUCINATED | OBSERVED_CREATURE_PET;
    CHECK(make_bot_visible_monster_json(hallucinated) == nlohmann::json{ { "index", 7 }, { "hallucinated", true }, { "pet", true } });
}

TEST_CASE("find_bot_snapshot_field maps the snapshot keys to fields")
{
    CHECK(find_bot_snapshot_field("turn") == BotSnapshotField::TURN);
    CHECK(find_bot_snapshot_field("player") == BotSnapshotField::PLAYER);
    CHECK(find_bot_snapshot_field("floor") == BotSnapshotField::FLOOR);
    CHECK(find_bot_snapshot_field("progress") == BotSnapshotField::PROGRESS);
    CHECK(find_bot_snapshot_field("visible_monsters") == BotSnapshotField::VISIBLE_MONSTERS);
    CHECK(find_bot_snapshot_field("detected_monsters") == BotSnapshotField::DETECTED_MONSTERS);
    CHECK(find_bot_snapshot_field("corpses") == BotSnapshotField::CORPSES);
    CHECK(find_bot_snapshot_field("messages") == BotSnapshotField::MESSAGES);
    CHECK(find_bot_snapshot_field("inventory") == BotSnapshotField::INVENTORY);
    CHECK(find_bot_snapshot_field("equipment") == BotSnapshotField::EQUIPMENT);
}

TEST_CASE("find_bot_snapshot_field rejects keys that are always or separately included")
{
    // 常に載せる項目と、map で決める grid_map は選べない
    CHECK_FALSE(find_bot_snapshot_field("type").has_value());
    CHECK_FALSE(find_bot_snapshot_field("protocol_version").has_value());
    CHECK_FALSE(find_bot_snapshot_field("input_context").has_value());
    CHECK_FALSE(find_bot_snapshot_field("grid_map").has_value());
    CHECK_FALSE(find_bot_snapshot_field("store").has_value());
    CHECK_FALSE(find_bot_snapshot_field("Player").has_value());
    CHECK_FALSE(find_bot_snapshot_field("").has_value());
}

TEST_CASE("make_bot_snapshot_field_names_json lists every field once")
{
    const auto names = make_bot_snapshot_field_names_json();
    REQUIRE(names.is_array());
    CHECK(names.size() == static_cast<size_t>(enum2i(BotSnapshotField::MAX)));
    BotSnapshotFields found;
    for (const auto &name : names) {
        const auto field = find_bot_snapshot_field(name.get<std::string>());
        REQUIRE(field.has_value());
        CHECK_FALSE(found.has(*field));
        found.set(*field);
    }

    CHECK(found == make_all_bot_snapshot_fields());
}

TEST_CASE("parse_bot_snapshot_fields selects all fields for null")
{
    const auto fields = parse_bot_snapshot_fields(nullptr);
    REQUIRE(fields.has_value());
    CHECK(*fields == make_all_bot_snapshot_fields());
}

TEST_CASE("parse_bot_snapshot_fields selects only the listed fields")
{
    const auto fields = parse_bot_snapshot_fields(nlohmann::json{ "player", "floor", "player" });
    REQUIRE(fields.has_value());
    CHECK(*fields == BotSnapshotFields({ BotSnapshotField::PLAYER, BotSnapshotField::FLOOR }));

    const auto empty = parse_bot_snapshot_fields(nlohmann::json::array());
    REQUIRE(empty.has_value());
    CHECK(empty->none());
}

TEST_CASE("parse_bot_snapshot_fields rejects malformed or unknown fields")
{
    const auto not_array = parse_bot_snapshot_fields("player");
    REQUIRE_FALSE(not_array.has_value());
    CHECK(not_array.error() == R"("fields" must be an array of strings)");

    const auto not_string = parse_bot_snapshot_fields(nlohmann::json{ "player", 1 });
    REQUIRE_FALSE(not_string.has_value());
    CHECK(not_string.error() == R"("fields"[1] must be a string)");

    const auto unknown = parse_bot_snapshot_fields(nlohmann::json{ "player", "grid_map" });
    REQUIRE_FALSE(unknown.has_value());
    CHECK(unknown.error() == R"(unknown field "grid_map" in "fields")");

    const auto empty_name = parse_bot_snapshot_fields(nlohmann::json{ "player", "" });
    REQUIRE_FALSE(empty_name.has_value());
    CHECK(empty_name.error() == R"(unknown field "" in "fields")");
}

TEST_CASE("make_bot_player_ability_sources_json reports each source of the character sheet abilities")
{
    const std::vector<std::pair<std::string, tr_type>> abilities{
        { "hold_exp", TR_HOLD_EXP },
        { "warning", TR_WARNING },
        { "slow_digest", TR_SLOW_DIGEST },
        { "regenerate", TR_REGEN },
        { "levitation", TR_LEVITATION },
        { "reflect", TR_REFLECT },
        { "sustain_str", TR_SUST_STR },
        { "sustain_int", TR_SUST_INT },
        { "sustain_wis", TR_SUST_WIS },
        { "sustain_dex", TR_SUST_DEX },
        { "sustain_con", TR_SUST_CON },
        { "sustain_chr", TR_SUST_CHR },
    };
    // 供給源を 1 つずつ立て、そのキーの同じ供給源だけが true になることを確かめる
    const std::vector<std::pair<std::string, TrFlags PlayerKnownFlags::*>> source_members{
        { "equipment", &PlayerKnownFlags::equipment },
        { "permanent", &PlayerKnownFlags::permanent },
        { "temporary", &PlayerKnownFlags::temporary },
    };
    // clang 14/15 は構造化束縛を CAPTURE() 内のラムダに捕捉できない (P1091 は clang16 以降) ため通常変数で受ける
    for (const auto &ability : abilities) {
        const auto key = ability.first;
        const auto flag = ability.second;
        CAPTURE(key);
        for (const auto &source_member : source_members) {
            const auto source = source_member.first;
            const auto member = source_member.second;
            CAPTURE(source);
            PlayerKnownFlags flags;
            (flags.*member).set(flag);
            const auto sources = make_bot_player_ability_sources_json(flags);
            REQUIRE(sources.contains(key));
            for (const auto &other : source_members) {
                CHECK(sources.at(key).at(other.first) == (other.first == source));
            }
        }

        // 乗馬の分を持つのは浮遊だけ
        CHECK(make_bot_player_ability_sources_json({}).at(key).contains("riding") == (key == "levitation"));
    }
}

TEST_CASE("make_bot_player_ability_sources_json reports the levitation from the mount")
{
    // 乗馬の分は浮遊の riding にだけ出て、どの能力の供給源にも混ざらない
    PlayerKnownFlags riding_only;
    riding_only.riding.set(TR_LEVITATION);
    const auto riding_only_sources = make_bot_player_ability_sources_json(riding_only);
    for (const auto &item : riding_only_sources.items()) {
        const auto key = item.key();
        const auto &value = item.value();
        CAPTURE(key);
        CHECK(value.at("equipment") == false);
        CHECK(value.at("permanent") == false);
        CHECK(value.at("temporary") == false);
    }

    PlayerKnownFlags flags;
    flags.equipment.set(TR_LEVITATION);
    CHECK(make_bot_player_ability_sources_json(flags).at("levitation").at("riding").is_null());

    // 浮遊する馬に乗っている
    flags.riding.set(TR_LEVITATION);
    CHECK(make_bot_player_ability_sources_json(flags).at("levitation").at("riding") == true);

    // 浮遊しない馬に乗っていて、装備の浮遊があっても浮遊しない
    flags.riding.reset(TR_LEVITATION);
    flags.riding_negative.set(TR_LEVITATION);
    const auto sources = make_bot_player_ability_sources_json(flags);
    CHECK(sources.at("levitation").at("riding") == false);
    CHECK(sources.at("levitation").at("equipment") == true);
}
