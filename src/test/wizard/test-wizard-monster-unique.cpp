/*!
 * @brief フロア相当のユニーク生成デバッグコマンドの純粋ロジックのテスト
 */

#include "floor/floor-base-definitions.h"
#include "wizard/wizard-monster-unique.h"
#include <array>
#include <doctest/doctest.h>
#include <span>
#include <tl/optional.hpp>

TEST_CASE("MonsterDebugLevelCap::level_cap: 基準階の選び方と召喚の +5")
{
    // 地下は現在階を使う。
    CHECK(MonsterDebugLevelCap::level_cap(true, 40, 0, tl::nullopt, UniqueMonsterPlacement::GENERATE) == 40);
    CHECK(MonsterDebugLevelCap::level_cap(true, 40, 0, tl::nullopt, UniqueMonsterPlacement::SUMMON) == 45);

    // 地上で入口が無ければ広域マスの階層を使う。
    CHECK(MonsterDebugLevelCap::level_cap(false, 0, 7, tl::nullopt, UniqueMonsterPlacement::GENERATE) == 7);

    // 地上で入口があれば、そのダンジョンの最浅階を優先する。
    CHECK(MonsterDebugLevelCap::level_cap(false, 0, 7, 12, UniqueMonsterPlacement::GENERATE) == 12);
    CHECK(MonsterDebugLevelCap::level_cap(false, 0, 7, 12, UniqueMonsterPlacement::SUMMON) == 17);
}

TEST_CASE("MonsterDebugLevelCap::lottery_ceiling: bakaba の get_mon_num の階層補正に合わせる")
{
    // 悪夢でなければ、切り詰めた cap に時空崩壊補正を足すだけ。
    CHECK(MonsterDebugLevelCap::lottery_ceiling(30, true, false, 0) == 30);
    CHECK(MonsterDebugLevelCap::lottery_ceiling(30, true, false, 5) == 35);

    // allows_boost が偽なら悪夢でも補正しない。
    CHECK(MonsterDebugLevelCap::lottery_ceiling(30, false, true, 0) == 30);

    // 入力は MAX_DEPTH-1 に切り詰める。
    CHECK(MonsterDebugLevelCap::lottery_ceiling(200, true, false, 0) == MAX_DEPTH - 1);

    // 悪夢かつ allows_boost なら、乱数式 1 + cap * MAX_DEPTH / randint1(MAX_DEPTH) の最大値を使う。
    CHECK(MonsterDebugLevelCap::lottery_ceiling(30, true, true, 0) == 1 + 30 * MAX_DEPTH);
    CHECK(MonsterDebugLevelCap::lottery_ceiling(200, true, true, 0) == 1 + (MAX_DEPTH - 1) * MAX_DEPTH);
    CHECK(MonsterDebugLevelCap::lottery_ceiling(30, true, true, 5) == 1 + 30 * MAX_DEPTH + 5);
}

TEST_CASE("UniqueMonsterCandidate::population: 生存数から配置可否を決める")
{
    CHECK(UniqueMonsterCandidate::population(0, 0) == UniqueCandidateStatus::DEAD);
    CHECK(UniqueMonsterCandidate::population(1, 0) == UniqueCandidateStatus::PLACEABLE);
    CHECK(UniqueMonsterCandidate::population(1, 1) == UniqueCandidateStatus::ALREADY_PRESENT);
    CHECK(UniqueMonsterCandidate::population(2, 1) == UniqueCandidateStatus::PLACEABLE);
    CHECK(UniqueMonsterCandidate::population(2, 2) == UniqueCandidateStatus::ALREADY_PRESENT);
}

TEST_CASE("UniqueMonsterCandidate::restore_separated_survivor: 分離先が生きている死亡合体は配置可能に戻す")
{
    CHECK(UniqueMonsterCandidate::restore_separated_survivor(UniqueCandidateStatus::DEAD, true) == UniqueCandidateStatus::PLACEABLE);
    CHECK(UniqueMonsterCandidate::restore_separated_survivor(UniqueCandidateStatus::DEAD, false) == UniqueCandidateStatus::DEAD);
    // 死亡以外の状態は分離先の生死に関わらず変えない。
    CHECK(UniqueMonsterCandidate::restore_separated_survivor(UniqueCandidateStatus::ALREADY_PRESENT, true) == UniqueCandidateStatus::ALREADY_PRESENT);
    CHECK(UniqueMonsterCandidate::restore_separated_survivor(UniqueCandidateStatus::PLACEABLE, false) == UniqueCandidateStatus::PLACEABLE);
}

TEST_CASE("UniqueMonsterCandidate::failure: 候補一覧から 1 体も置けない理由を決める")
{
    // 配置可能が 1 つでもあれば抽選前 (NOT_SELECTED)。
    constexpr auto with_placeable = std::to_array({ UniqueCandidateStatus::OUT_OF_RANGE, UniqueCandidateStatus::DEAD, UniqueCandidateStatus::PLACEABLE });
    CHECK(UniqueMonsterCandidate::failure(std::span<const UniqueCandidateStatus>(with_placeable)) == UniqueRollFailure::NOT_SELECTED);

    // 配置可能が無く「既にいる」があれば ALREADY_PRESENT を優先する。
    constexpr auto present_over_dead = std::to_array({ UniqueCandidateStatus::DEAD, UniqueCandidateStatus::ALREADY_PRESENT, UniqueCandidateStatus::OUT_OF_RANGE });
    CHECK(UniqueMonsterCandidate::failure(std::span<const UniqueCandidateStatus>(present_over_dead)) == UniqueRollFailure::ALREADY_PRESENT);

    // 範囲内が全て死亡なら ALL_DEFEATED。
    constexpr auto all_dead = std::to_array({ UniqueCandidateStatus::DEAD, UniqueCandidateStatus::OUT_OF_RANGE });
    CHECK(UniqueMonsterCandidate::failure(std::span<const UniqueCandidateStatus>(all_dead)) == UniqueRollFailure::ALL_DEFEATED);

    // 範囲外しか無い、または空なら NONE_IN_RANGE。
    constexpr auto only_out_of_range = std::to_array({ UniqueCandidateStatus::OUT_OF_RANGE });
    CHECK(UniqueMonsterCandidate::failure(std::span<const UniqueCandidateStatus>(only_out_of_range)) == UniqueRollFailure::NONE_IN_RANGE);
    CHECK(UniqueMonsterCandidate::failure(std::span<const UniqueCandidateStatus>()) == UniqueRollFailure::NONE_IN_RANGE);
}

TEST_CASE("UniqueMonsterCandidate::message: 失敗理由ごとに別の文を返す")
{
    CHECK_FALSE(UniqueMonsterCandidate::message(UniqueRollFailure::ALL_DEFEATED).empty());
    CHECK_FALSE(UniqueMonsterCandidate::message(UniqueRollFailure::ALREADY_PRESENT).empty());
    CHECK_FALSE(UniqueMonsterCandidate::message(UniqueRollFailure::NONE_IN_RANGE).empty());
    CHECK_FALSE(UniqueMonsterCandidate::message(UniqueRollFailure::NOT_SELECTED).empty());
    CHECK(UniqueMonsterCandidate::message(UniqueRollFailure::ALL_DEFEATED) != UniqueMonsterCandidate::message(UniqueRollFailure::NONE_IN_RANGE));
}
