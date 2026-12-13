#include "birth/birth-body-spec.h"
#include "player-base/player-class.h"
#include "player-base/player-race.h"
#include "player-info/race-info.h"
#include "player-info/race-types.h"
#include "player/player-personality-types.h"
#include "player/player-sex.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-definition.h"
#include "term/z-rand.h"
#include <algorithm>
#include <cstdint>

namespace {
/*!
 * @brief 性別ごとの身長・体重の基準値
 */
struct BodySpec {
    int base_height; //!< 身長の平均値
    int mod_height; //!< 身長の振れ幅
    int base_weight; //!< 体重の平均値
    int mod_weight; //!< 体重の振れ幅
};

BodySpec male_body_spec(const player_race_info &race)
{
    return { race.m_b_ht, race.m_m_ht, race.m_b_wt, race.m_m_wt };
}

BodySpec female_body_spec(const player_race_info &race)
{
    return { race.f_b_ht, race.f_m_ht, race.f_b_wt, race.f_m_wt };
}

/*!
 * @brief 性別から身長・体重の基準値を選ぶ
 * @details 両性は男女どちらかの体格を無作為に、無性 (および未設定) は男女の中間の体格を用いる。
 */
BodySpec decide_body_spec(const player_race_info &race, player_sex sex)
{
    switch (sex) {
    case SEX_MALE:
        return male_body_spec(race);
    case SEX_FEMALE:
        return female_body_spec(race);
    case SEX_BISEXUAL:
        return one_in_(2) ? male_body_spec(race) : female_body_spec(race);
    default: {
        const auto male = male_body_spec(race);
        const auto female = female_body_spec(race);
        return {
            (male.base_height + female.base_height) / 2,
            (male.mod_height + female.mod_height) / 2,
            (male.base_weight + female.base_weight) / 2,
            (male.mod_weight + female.mod_weight) / 2,
        };
    }
    }
}

/*!
 * @brief モンスター種族定義で固定指定された年齢・身長・体重を反映する
 * @param creature クリーチャーへの参照
 * @details 通常のプレイヤー (種族 ID が PLAYER) には何もしない。モンスターとして開始したプレイヤーには効く。
 */
void apply_monrace_fixed_ahw(CreatureEntity &creature)
{
    if (creature.get_r_idx() == MonraceId::PLAYER) {
        return;
    }

    const auto &monrace = creature.get_monrace();
    if (monrace.fixed_age) {
        creature.set_age(*monrace.fixed_age);
    }
    if (monrace.fixed_height) {
        creature.set_ht(*monrace.fixed_height);
    }
    if (monrace.fixed_weight) {
        creature.set_wt(*monrace.fixed_weight);
    }
}
}

/*!
 * @brief クリーチャーの身長体重を決める / Get creature's height and weight
 * @param creature クリーチャーへの参照
 * @details 種族情報に基づいて身長・体重を設定する。PlayerTypeもCreatureEntityを継承しているため、プレイヤーにも使用可能。
 * 種族が定まっていないクリーチャーには何もしない。
 */
void get_height_weight(CreatureEntity &creature)
{
    if (creature.race == nullptr) {
        return;
    }

    const auto spec = decide_body_spec(*creature.race, creature.psex);
    if (spec.base_height <= 0) {
        return;
    }

    // 正規分布の裾で 0 以下が出ることがあるため、身長・体重は 1 以上に切り上げる
    creature.set_ht(std::max<int16_t>(1, randnor(spec.base_height, spec.mod_height)));
    const auto deviation = creature.get_ht() * 100 / spec.base_height;
    creature.set_wt(std::max<int16_t>(1, randnor(spec.base_weight * deviation / 100, spec.mod_weight * deviation / 300)));
}

/*!
 * @brief クリーチャーの年齢・身長・体重を決める。 / Computes character's age, height, and weight by henkma
 * @details 内部でget_height_weight()も呼び出している。種族が定まっていないクリーチャーには無作為の値を与えない。
 * モンスター種族定義で年齢・身長・体重が指定されていれば、無作為に決めた値の代わりにそれを用いる
 * (-1 = AGE_HEIGHT_WEIGHT_NAN の指定は NaN 表記になる)。種族が定まっていなくても指定は効く。
 */
void get_ahw(CreatureEntity &creature)
{
    if (creature.race != nullptr) {
        const auto &race = *creature.race;
        creature.set_age(race.b_age + (race.m_age > 0 ? randint1(race.m_age) : 0));
        get_height_weight(creature);
    }

    apply_monrace_fixed_ahw(creature);
}

/*!
 * @brief プレイヤーの初期所持金を決める。 / Get the player's starting money
 * @param creature クリーチャーへの参照
 */
void get_money(CreatureEntity &creature)
{
    int gold = (creature.get_prestige() * 6) + randint1(100) + 300;
    if (CreatureClass(creature).equals(PlayerClassType::TOURIST)) {
        gold += 2000;
    }

    for (int i = 0; i < A_MAX; i++) {
        // 新形式: 180+50*10=680, 180+20*10=380, 180
        if (creature.get_stat_max(i) >= 680) { // 旧18/50 -> 新68.0以上
            gold -= 300;
        } else if (creature.get_stat_max(i) >= 380) { // 旧18/20 -> 新38.0以上
            gold -= 200;
        } else if (creature.get_stat_max(i) > 180) { // 旧18超 -> 新18.0超
            gold -= 150;
        } else {
            gold -= (creature.get_stat_max(i) / 10 - 8) * 10; // 新形式での計算
        }
    }

    const int minimum_deposit = 100;
    if (gold < minimum_deposit) {
        gold = minimum_deposit;
    }

    if (creature.ppersonality == PERSONALITY_LAZY) {
        gold /= 2;
    } else if (creature.ppersonality == PERSONALITY_MUNCHKIN) {
        gold = 10000000;
    }
    if (CreatureRace(&creature).equals(PlayerRaceType::ANDROID)) {
        gold /= 5;
    }

    creature.set_au(gold);
}
