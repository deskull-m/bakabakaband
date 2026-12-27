#include "system/monrace/monrace-definition.h"
#include "monster-attack/monster-attack-table.h"
#include "monster-race/race-ability-mask.h"
#include "monster-race/race-kind-flags.h"
#include "monster-race/race-resistance-mask.h"
#include "monster/horror-descriptions.h"
#include "system/enums/grid-flow.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/monrace/monrace-list.h"
#include "system/monrace/monrace-message.h"
#include "system/monrace/monrace-record.h"
#include "system/monrace/monrace-records.h"
#include "system/system-variables.h"
#include "util/enum-converter.h"
#include "world/world.h"
#include <algorithm>
#include <fmt/format.h>
#ifndef JP
#include "locale/english.h"
#endif

namespace {

/*!
 * @brief 「武装する職業」とみなす種族フラグ
 * @details `PlayerClassType` に対応する `MonsterKindType` のうち、**自ら武具を
 *          買い揃えて身に着ける職業**を列挙する。武装度 (`armament_level`) による
 *          装備枠の充填はこのいずれかを持つ個体にのみ行う
 *          (`has_armed_profession()`)。
 *
 *          `PlayerClassType` に対応はあるが**身分・体格であって武装の職業ではない**
 *          もの (PEASANT / RABBLE / CITIZEN / GRANDMA / SUMOU_WRESTLER / TANK) は
 *          意図的に除いてある。農民・賤民・市民・ババアは武具を調える立場に無く、
 *          力士は廻しを締める体格の表現、TANK の該当個体は人型の機械なので、
 *          いずれも人間用の鎧兜を着込むのは不整合になる。
 *
 *          個別に武装させたい個体は JSON で `armament_level` を明示指定すること
 *          (明示指定は「その武装度で武装する」という製作者の意思表示として
 *          職業の有無に依らず尊重される)。
 */
const EnumClassFlagGroup<MonsterKindType> ARMED_PROFESSION_MASK = {
    MonsterKindType::SOLDIER,
    MonsterKindType::WARRIOR,
    MonsterKindType::BERSERK,
    MonsterKindType::PALADIN,
    MonsterKindType::SAMURAI,
    MonsterKindType::NINJA,
    MonsterKindType::ROGUE,
    MonsterKindType::RANGER,
    MonsterKindType::ARCHER,
    MonsterKindType::GUNNER,
    MonsterKindType::MAGE,
    MonsterKindType::PRIEST,
    MonsterKindType::MINDCRAFTER,
    MonsterKindType::BARD,
    MonsterKindType::SMITH,
    MonsterKindType::KARATEKA,
    MonsterKindType::YAKUZA,
    MonsterKindType::NOBLE,
    MonsterKindType::MAGICAL_GIRL,
};

template <class T>
static int count_lore_mflag_group(const EnumClassFlagGroup<T> &flags, const EnumClassFlagGroup<T> &r_flags)
{
    auto result_flags = flags;
    auto num = result_flags.reset(r_flags).count();
    return num;
}
}

DropArtifact::DropArtifact(FixedArtifactId fa_id, int chance, tl::optional<AttributeType> required_attribute)
    : fa_id(fa_id)
    , chance(chance)
    , required_attribute(required_attribute)
{
}

MonsterSummon::MonsterSummon(MonraceId id, int probability, int min_num, int max_num, int radius)
    : id(id)
    , probability(probability)
    , min_num(min_num)
    , max_num(max_num)
    , radius(radius)
{
}

Reinforce::Reinforce(MonraceId monrace_id, Dice dice)
    : monrace_id(monrace_id)
    , dice(dice)
{
}

MonraceId Reinforce::get_monrace_id() const
{
    return this->monrace_id;
}

bool Reinforce::is_valid() const
{
    return MonraceList::is_valid(this->monrace_id) && this->dice.is_valid();
}

const MonraceDefinition &Reinforce::get_monrace() const
{
    return MonraceList::get_instance().get_monrace(this->monrace_id);
}

std::string Reinforce::get_dice_as_string() const
{
    return this->dice.to_string();
}

int Reinforce::roll_dice() const
{
    return this->dice.roll();
}

int Reinforce::roll_max_dice() const
{
    return this->dice.maxroll();
}

MonraceDefinition::MonraceDefinition()
    : idx(MonraceId::PLAYER)
{
}

/*!
 * @brief 武装度を取得する
 * @return JSON で明示指定があればその値、無ければ種族レベルから算出した既定値
 * @details 武装度は「生成時にどれだけ上質な装備を与えるか」を表す種族固有の値。
 *          未指定のモンスターには `level * ARMAMENT_LEVEL_PER_LEVEL` を既定値として
 *          与えるため、格が上がるほど自動的に良い装備を持つ。既定値をレベルから
 *          算出する都合上、`armament_level` を直接読まずに必ず本メソッドを使うこと。
 */
int MonraceDefinition::get_armament_level() const
{
    return this->armament_level.value_or(this->level * ARMAMENT_LEVEL_PER_LEVEL);
}

/*!
 * @brief 自ら武具を調える職業を持つかどうかを調べる
 * @return 「武装する職業」のフラグをいずれか持っていれば true
 * @details 武装度による装備枠の充填 (`equip_monster_by_armament_budget()`) を
 *          行うかどうかの判定に使う。グレムリンのような「武具を使うとは思えない
 *          人型」が鎧兜を着込むのを防ぐため、職業を持たない個体は武装度由来の
 *          装備を一切持たない。対象フラグの一覧と除外の理由は
 *          `ARMED_PROFESSION_MASK` のコメントを参照。
 */
bool MonraceDefinition::has_armed_profession() const
{
    return this->kind_flags.has_any_of(ARMED_PROFESSION_MASK);
}

/*!
 * @brief 正当なモンスター (実際に存在するモンスター種族IDである)かどうかを調べる
 * @details モンスター種族IDが MonsterRaceDefinitions に実在するもの(MonraceId::PLAYERは除く)であるかどうかの用途の他、
 * m_list 上の要素などの r_idx にMonraceId::PLAYER を入れることで死亡扱いとして使われるのでその判定に使用する事もある
 * @return 正当なものであれば true、そうでなければ false
 * @todo 将来的に定義側のIDが廃止されたら有効フラグのフィールド変数を代わりに作る.
 */
bool MonraceDefinition::is_valid() const
{
    return this->idx != MonraceId::PLAYER;
}

bool MonraceDefinition::is_male() const
{
    return this->sex == MonsterSex::MALE;
}

bool MonraceDefinition::is_female() const
{
    return this->sex == MonsterSex::FEMALE;
}

/*!
 * @brief 性別を返す
 * @return 性別 (性別の無い種族は MonsterSex::NONE)
 */
MonsterSex MonraceDefinition::get_sex() const
{
    return this->sex;
}

/*!
 * @brief モンスターが生命体かどうかを返す
 * @return 生命体ならばtrue
 */
bool MonraceDefinition::has_living_flag() const
{
    return this->kind_flags.has_none_of({ MonsterKindType::DEMON, MonsterKindType::UNDEAD, MonsterKindType::NONLIVING });
}

/*!
 * @brief モンスターが悪魔かどうかを返す
 * @return 悪魔ならばtrue
 */
bool MonraceDefinition::has_demon_flag() const
{
    return this->kind_flags.has(MonsterKindType::DEMON);
}

/*!
 * @brief モンスターがアンデッドかどうかを返す
 * @return アンデッドならばtrue
 */
bool MonraceDefinition::has_undead_flag() const
{
    return this->kind_flags.has(MonsterKindType::UNDEAD);
}

/*!
 * @brief モンスターが自爆するか否か
 * @return 自爆するならtrue
 */
bool MonraceDefinition::is_explodable() const
{
    return std::any_of(std::begin(this->blows), std::end(this->blows),
        [](const auto &blow) { return blow.method == RaceBlowMethodType::EXPLODE; });
}

/*!
 * @brief モンスターが表面的に天使かどうかを返す
 * @return 天使か否か
 * @details 「Aシンボルだが天使ではないモンスター」もいる。例外リストはMonraceList 側に定義されている
 */
bool MonraceDefinition::is_angel_superficially() const
{
    auto is_angel = this->symbol_char_is_any_of("A");
    is_angel |= this->kind_flags.has(MonsterKindType::ANGEL);
    return is_angel;
}

/*!
 * @brief 状態異常の魔法などへのセーヴィングスローを行う
 * @param caster_level 唱えたモンスター (またはプレイヤー) のレベル
 * @return 抵抗したら true
 * @details 能力値・突然変異によるセーヴ補正を加味する版は monster_saves_status_by_level()
 * (effect-monster-util) を使う。本メソッドは補正を加味しない素のレベル判定。
 */
bool MonraceDefinition::try_saving_throw(int caster_level) const
{
    return this->level > randint1(std::max(1, caster_level - 10)) + 10;
}

/*!
 * @brief テレポートが必ず効かないかを返す
 * @param flags 判定に使う耐性 (ゲームの判定では種族の耐性、思い出の表示では表示に使う耐性)
 * @return テレポート耐性を持ち、ユニークかすべてに耐性を持てば true
 * @details 思い出の表示で分かっていない耐性を漏らさないよう、耐性は引数で受け取る
 */
bool MonraceDefinition::is_teleport_immune(const EnumClassFlagGroup<MonsterResistanceType> &flags) const
{
    if (flags.has_not(MonsterResistanceType::RESIST_TELEPORT)) {
        return false;
    }

    return this->kind_flags.has(MonsterKindType::UNIQUE) || flags.has(MonsterResistanceType::RESIST_ALL);
}

/*!
 * @brief モンスターのシンボル文字が指定された文字列に含まれるかどうかを返す
 * @param candidate_chars シンボル文字の集合の文字列。"pht" のように複数の文字を指定可能。
 * @return モンスターのシンボル文字が candidate_chars に含まれるならばtrue
 * @note ASCIIのみ対応。マルチバイト文字が指定された場合の動作は未定義。
 */
bool MonraceDefinition::symbol_char_is_any_of(std::string_view candidate_chars) const
{
    return candidate_chars.find(this->symbol_definition.character) != std::string_view::npos;
}

/*!
 * @brief モンスターを撃破した際の述語メッセージを返す
 * @return 撃破されたモンスターの述語
 */
std::string MonraceDefinition::get_died_message() const
{
    const auto is_explodable = this->is_explodable();
    if (this->has_living_flag()) {
        return is_explodable ? _("は爆発して死んだ。", " explodes and dies.") : _("は死んだ。", " dies.");
    }

    return is_explodable ? _("は爆発して粉々になった。", " explodes into tiny shreds.") : _("を倒した。", " is destroyed.");
}

tl::optional<bool> MonraceDefinition::order_level(const MonraceDefinition &other) const
{
    if (this->level > other.level) {
        return true;
    }

    if (this->level < other.level) {
        return false;
    }

    return tl::nullopt;
}

bool MonraceDefinition::order_level_strictly(const MonraceDefinition &other) const
{
    return this->level > other.level;
}

tl::optional<bool> MonraceDefinition::order_pet(const MonraceDefinition &other) const
{
    if (this->kind_flags.has(MonsterKindType::UNIQUE) && other.kind_flags.has_not(MonsterKindType::UNIQUE)) {
        return true;
    }

    if (this->kind_flags.has_not(MonsterKindType::UNIQUE) && other.kind_flags.has(MonsterKindType::UNIQUE)) {
        return false;
    }

    return this->order_level(other);
}

std::string MonraceDefinition::get_pronoun_of_summoned_kin() const
{
    if (this->kind_flags.has(MonsterKindType::UNIQUE)) {
        return _("手下", "minions");
    }
    switch (this->idx) {
    case MonraceId::LAFFEY_II:
        return _("ウサウサストライカー", "Bunbun Strikers");
    default:
        return _("仲間", "kin");
    }
}

/*!
 * @brief 進化先モンスターを返す. 進化しなければプレイヤー (無効値の意)
 * @return 進化先モンスター
 */
const MonraceDefinition &MonraceDefinition::get_next() const
{
    return MonraceList::get_instance().get_monrace(this->next_r_idx);
}

std::shared_ptr<const MonraceDefinition> MonraceDefinition::get_next_shared() const
{
    return MonraceList::get_instance().get_monrace_shared(this->next_r_idx);
}

/*!
 * @brief 倒すと＊勝利者＊になるラスボスかを調べる
 * @return ラスボスか否か
 * @details 本作のラスボスは50階の冥王少女『メル子くん』で、上流と違い『混沌のサーペント』ではない.
 * 上流のマージで繰り返し差し戻されているので、判定はここに集約する.
 */
bool MonraceDefinition::is_last_boss() const
{
    return this->idx == MonraceId::MELKO;
}

/*!
 * @brief モンスター種族が賞金首の対象かどうかを調べる。日替わり賞金首は対象外。
 * @param unachieved_only true の場合未達成の賞金首のみを対象とする。false の場合達成未達成に関わらずすべての賞金首を対象とする。
 * @return モンスター種族が賞金首の対象ならば true、そうでなければ false
 */
bool MonraceDefinition::is_bounty(bool unachieved_only) const
{
    const auto &world = AngbandWorld::get_instance();
    const auto end = std::end(world.bounties);
    const auto it = std::find_if(std::begin(world.bounties), end,
        [this](const auto &bounty) { return bounty.r_idx == this->idx; });
    if (it == end) {
        return false;
    }

    return !unachieved_only || !it->is_achieved;
}

/*!
 * @brief モンスター種族の総合的な強さを計算する。
 * @details 現在はモンスター闘技場でのモンスターの強さの総合的な評価にのみ使用されている。
 * 全属性耐性で10万倍し、さらに闘技場の倍率を掛けるので、int ではあふれうる。int64_t で計算する。
 * @return 計算した結果のモンスター種族の総合的な強さの値を返す。
 */
int64_t MonraceDefinition::calc_power() const
{
    int64_t power;
    const auto num_resistances = static_cast<int64_t>(EnumClassFlagGroup<MonsterResistanceType>(this->resistance_flags & RFR_EFF_IMMUNE_ELEMENT_MASK).count());
    if (this->misc_flags.has(MonsterMiscType::FORCE_MAXHP)) {
        power = int64_t{ this->hit_dice.maxroll() } * 2;
    } else {
        power = this->hit_dice.floored_expected_value_multiplied_by(2);
    }

    power = power * (100 + this->level) / 100;
    if (this->speed > STANDARD_SPEED) {
        power = power * (this->speed * 2 - 110) / 100;
    }

    if (this->speed < STANDARD_SPEED) {
        power = power * (this->speed - 20) / 100;
    }

    if (num_resistances > 2) {
        power = power * (num_resistances * 2 + 5) / 10;
    } else if (this->ability_flags.has(MonsterAbilityType::INVULNER)) {
        power = power * 4 / 3;
    } else if (this->ability_flags.has(MonsterAbilityType::HEAL)) {
        power = power * 4 / 3;
    } else if (this->ability_flags.has(MonsterAbilityType::DRAIN_MANA)) {
        power = power * 11 / 10;
    }

    if (this->behavior_flags.has(MonsterBehaviorType::RAND_MOVE_25)) {
        power = power * 9 / 10;
    }

    if (this->behavior_flags.has(MonsterBehaviorType::RAND_MOVE_50)) {
        power = power * 9 / 10;
    }

    if (this->resistance_flags.has(MonsterResistanceType::RESIST_ALL)) {
        power *= 100000;
    }

    if (this->arena_ratio) {
        power = power * this->arena_ratio / 100;
    }

    return power;
}

int MonraceDefinition::calc_figurine_value() const
{
    const auto figurine_level = this->level;
    if (figurine_level < 20) {
        return figurine_level * 50;
    }

    if (figurine_level < 30) {
        return 1000 + (figurine_level - 20) * 150;
    }

    if (figurine_level < 40) {
        return 2500 + (figurine_level - 30) * 350;
    }

    if (figurine_level < 50) {
        return 6000 + (figurine_level - 40) * 800;
    }

    return 14000 + (figurine_level - 50) * 2000;
}

int MonraceDefinition::calc_capture_value() const
{
    if (!this->is_valid()) {
        return 1000;
    }

    return this->level * 50 + 1000;
}

/*!
 * @brief エルドリッチホラー持ちのモンスターを見た時の反応メッセージを作って返す
 * @param description モンスター表記
 * @return 反応メッセージ
 * @details 実際に見るとは限らない (悪夢モードで宿に泊まった時など)
 */
std::string MonraceDefinition::build_eldritch_horror_message(std::string_view description) const
{
    const auto &horror_message = this->decide_horror_message();
    constexpr auto fmt = _("{}{}の顔を見てしまった！", "You behold the {} visage of {}!");
    return fmt::format(fmt, horror_message, description);
}

bool MonraceDefinition::has_reinforce() const
{
    const auto end = this->reinforces.end();
    const auto it = std::find_if(this->reinforces.begin(), end,
        [](const auto &reinforce) { return reinforce.is_valid(); });
    return it != end;
}

tl::optional<std::string> MonraceDefinition::get_message(std::string_view monster_name, const MonsterMessageType message_type) const
{
    return MonraceMessageList::get_instance().get_message((int)this->idx, monster_name, message_type);
}

const std::vector<DropArtifact> &MonraceDefinition::get_drop_artifacts() const
{
    return this->drop_artifacts;
}

const std::vector<Reinforce> &MonraceDefinition::get_reinforces() const
{
    return this->reinforces;
}

bool MonraceDefinition::can_generate() const
{
    auto can_generate = this->kind_flags.has_not(MonsterKindType::UNIQUE) && this->population_flags.has_not(MonsterPopulationType::NAZGUL);
    can_generate |= this->cur_num < this->mob_num;
    can_generate |= this->cur_num < this->max_num;
    return can_generate;
}

GridFlow MonraceDefinition::get_grid_flow_type() const
{
    return this->feature_flags.has(MonsterFeatureType::CAN_FLY) ? GridFlow::CAN_FLY : GridFlow::NORMAL;
}

bool MonraceDefinition::is_suitable_for_floor() const
{
    return this->feature_flags.has_not(MonsterFeatureType::AQUATIC) || this->feature_flags.has(MonsterFeatureType::CAN_FLY);
}

/*!
 * @brief モンスター種族がランダムクエストの討伐対象に成り得るかをチェックする
 * @return 討伐対象にできるか否か
 */
bool MonraceDefinition::is_suitable_for_random_quest() const
{
    auto is_suitable = this->kind_flags.has(MonsterKindType::UNIQUE);
    is_suitable &= this->misc_flags.has_not(MonsterMiscType::NO_QUEST);
    is_suitable &= this->misc_flags.has_not(MonsterMiscType::QUESTOR);
    is_suitable &= this->rarity <= 100;
    is_suitable &= this->wilderness_flags.has_not(MonsterWildernessType::WILD_ONLY);
    is_suitable &= this->feature_flags.has_not(MonsterFeatureType::AQUATIC);
    is_suitable &= this->misc_flags.has_not(MonsterMiscType::MULTIPLY);
    is_suitable &= this->behavior_flags.has_not(MonsterBehaviorType::FRIENDLY);
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_shallow_water() const
{
    return this->aura_flags.has_not(MonsterAuraType::FIRE);
}

bool MonraceDefinition::is_suitable_for_deep_water() const
{
    return this->feature_flags.has(MonsterFeatureType::AQUATIC);
}

bool MonraceDefinition::is_suitable_for_lava() const
{
    auto is_suitable = this->resistance_flags.has_any_of(RFR_EFF_IM_FIRE_MASK) || this->feature_flags.has(MonsterFeatureType::CAN_FLY);
    is_suitable &= this->aura_flags.has_not(MonsterAuraType::COLD);
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_trapped_pit() const
{
    return this->feature_flags.has_none_of({ MonsterFeatureType::PASS_WALL, MonsterFeatureType::KILL_WALL });
}

/*!
 * @brief 特殊な部屋へ配置可能かを判定する (Vault/Pit/Nest/ガラス部屋)
 * @return 配置可不可
 */
bool MonraceDefinition::is_suitable_for_special_room() const
{
    auto is_valid = this->kind_flags.has_not(MonsterKindType::UNIQUE);
    is_valid &= this->population_flags.has_not(MonsterPopulationType::ONLY_ONE);
    is_valid &= this->resistance_flags.has_not(MonsterResistanceType::RESIST_ALL);
    is_valid &= this->feature_flags.has_not(MonsterFeatureType::AQUATIC);
    return is_valid;
}

/*!
 * @brief ガラス部屋に配置可能かを判定する
 *
 * 以下の全条件を満たせばOK
 * - 特殊部屋に出現可能
 * - スターバーストか閃光ブレスを使える
 * - 壁抜けも壁破壊もできない
 * - 分解ブレスは使えない
 * @param 配置可不可
 */
bool MonraceDefinition::is_suitable_for_glass_through() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->ability_flags.has_any_of({ MonsterAbilityType::BR_LITE, MonsterAbilityType::BA_LITE });
    is_suitable &= this->feature_flags.has_none_of({ MonsterFeatureType::PASS_WALL, MonsterFeatureType::KILL_WALL });
    is_suitable &= this->ability_flags.has_not(MonsterAbilityType::BR_DISI);
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_glass_breaking() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->ability_flags.has(MonsterAbilityType::BR_SHAR);
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_town() const
{
    return this->wilderness_flags.has_any_of({ MonsterWildernessType::WILD_TOWN, MonsterWildernessType::WILD_ALL });
}

bool MonraceDefinition::is_suitable_for_ocean() const
{
    return this->wilderness_flags.has(MonsterWildernessType::WILD_OCEAN);
}

bool MonraceDefinition::is_suitable_for_shore() const
{
    return this->wilderness_flags.has(MonsterWildernessType::WILD_SHORE);
}

bool MonraceDefinition::is_suitable_for_waste() const
{
    return this->wilderness_flags.has_any_of({ MonsterWildernessType::WILD_WASTE, MonsterWildernessType::WILD_ALL });
}

bool MonraceDefinition::is_suitable_for_grass() const
{
    return this->wilderness_flags.has_any_of({ MonsterWildernessType::WILD_GRASS, MonsterWildernessType::WILD_ALL });
}

bool MonraceDefinition::is_suitable_for_wood() const
{
    return this->wilderness_flags.has_any_of({ MonsterWildernessType::WILD_WOOD, MonsterWildernessType::WILD_ALL });
}

bool MonraceDefinition::is_suitable_for_volcano() const
{
    return this->wilderness_flags.has(MonsterWildernessType::WILD_VOLCANO);
}

bool MonraceDefinition::is_suitable_for_mountain() const
{
    return this->wilderness_flags.has(MonsterWildernessType::WILD_MOUNTAIN);
}

/*!
 * @brief たぬきが変身できるかを判定する
 *
 * 以下の全条件を満たせばOK
 * - ユニークではない
 * - 分裂しない
 * - フレンドリーフラグがない
 * - 水棲生物ではない
 * - カメレオンではない
 * @param 変身可不可
 */
bool MonraceDefinition::is_suitable_for_tanuki() const
{
    auto is_suitable = this->kind_flags.has_not(MonsterKindType::UNIQUE);
    is_suitable &= this->misc_flags.has_not(MonsterMiscType::MULTIPLY);
    is_suitable &= this->behavior_flags.has_not(MonsterBehaviorType::FRIENDLY);
    is_suitable &= this->feature_flags.has_not(MonsterFeatureType::AQUATIC);
    is_suitable &= this->misc_flags.has_not(MonsterMiscType::CHAMELEON);
    is_suitable &= !this->is_explodable();
    return is_suitable;
}

/*!
 * モンスターが人形のベースにできるかを返す
 * @return 人形にできるか否か
 */
bool MonraceDefinition::is_suitable_for_figurine() const
{
    auto is_suitable = this->kind_flags.has_not(MonsterKindType::UNIQUE);
    is_suitable &= this->misc_flags.has_not(MonsterMiscType::KAGE);
    is_suitable &= this->resistance_flags.has_not(MonsterResistanceType::RESIST_ALL);
    is_suitable &= this->population_flags.has_not(MonsterPopulationType::NAZGUL);
    is_suitable &= this->misc_flags.has_not(MonsterMiscType::FORCE_DEPTH);
    is_suitable &= this->population_flags.has_none_of({ MonsterPopulationType::ONLY_ONE, MonsterPopulationType::BUNBUN_STRIKER });
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::can_entry_arena() const
{
    if (!this->is_suitable_for_arena()) {
        return false;
    }

    auto can_entry = this->has_blow_with_damage();
    can_entry |= this->ability_flags.has_any_of(RF_ABILITY_BOLT_MASK | RF_ABILITY_BEAM_MASK | RF_ABILITY_BALL_MASK | RF_ABILITY_BREATH_MASK);
    return can_entry;
}

bool MonraceDefinition::is_suitable_for_nightmare(int min_level) const
{
    return this->misc_flags.has(MonsterMiscType::ELDRITCH_HORROR) && (this->level > min_level);
}

/*!
 * @brief 生成上限階層を超えた階か否かを判定する
 * @param floor_level 生成階層
 * @return 上限階層 (max_level) が指定されており、かつ floor_level がそれより深ければ true
 * @details 未指定 (tl::nullopt) の場合は常に false (上限なし)
 */
bool MonraceDefinition::is_too_deep_to_generate(int floor_level) const
{
    return this->max_level.has_value() && (floor_level > *this->max_level);
}

bool MonraceDefinition::is_human() const
{
    return this->symbol_char_is_any_of("pht");
}

bool MonraceDefinition::is_eatable_human() const
{
    return this->is_human() && this->kind_flags.has_not(MonsterKindType::UNIQUE);
}

bool MonraceDefinition::is_catchable_for_fishing() const
{
    auto is_catchable = this->feature_flags.has(MonsterFeatureType::AQUATIC);
    is_catchable &= this->kind_flags.has_not(MonsterKindType::UNIQUE);
    is_catchable &= this->symbol_char_is_any_of("Jjlw");
    return is_catchable;
}

bool MonraceDefinition::is_suitable_for_orc_pit() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->kind_flags.has(MonsterKindType::ORC);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::UNDEAD);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_troll_pit() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->kind_flags.has(MonsterKindType::TROLL);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::UNDEAD);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_giant_pit() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->kind_flags.has(MonsterKindType::GIANT);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::GOOD);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::UNDEAD);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_demon_pit() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->kind_flags.has(MonsterKindType::DEMON);
    is_suitable &= this->behavior_flags.has_not(MonsterBehaviorType::KILL_BODY) || this->behavior_flags.has(MonsterBehaviorType::NEVER_BLOW);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_horror_pit() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->misc_flags.has(MonsterMiscType::ELDRITCH_HORROR);
    is_suitable &= this->behavior_flags.has_not(MonsterBehaviorType::KILL_BODY) || this->behavior_flags.has(MonsterBehaviorType::NEVER_BLOW);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_mimic_nest() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->symbol_char_is_any_of("!$&(/=?[\\|][`~>+");
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_dog_nest() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->symbol_char_is_any_of("CZ");
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_cat_nest() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->symbol_char_is_any_of("f");
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_chapel_nest() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->kind_flags.has_not(MonsterKindType::EVIL);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_jelly_nest() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->behavior_flags.has_not(MonsterBehaviorType::KILL_BODY) && this->behavior_flags.has(MonsterBehaviorType::NEVER_BLOW);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::EVIL);
    is_suitable &= this->symbol_char_is_any_of("ijm,");
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_animal_nest() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->kind_flags.has(MonsterKindType::ANIMAL);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_undead_nest() const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->kind_flags.has(MonsterKindType::UNDEAD);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_dragon_nest(const EnumClassFlagGroup<MonsterAbilityType> &dragon_breaths) const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->kind_flags.has(MonsterKindType::DRAGON);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::UNDEAD);
    auto flags = RF_ABILITY_BREATH_MASK;
    flags.reset(dragon_breaths);
    is_suitable &= this->ability_flags.has_none_of(flags) && this->ability_flags.has_all_of(dragon_breaths);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_good_nest(char symbol) const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->behavior_flags.has_not(MonsterBehaviorType::KILL_BODY) || this->behavior_flags.has(MonsterBehaviorType::NEVER_BLOW);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::EVIL);
    is_suitable &= this->symbol_definition.matches_character(symbol);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_evil_nest(char symbol) const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->behavior_flags.has_not(MonsterBehaviorType::KILL_BODY) || this->behavior_flags.has(MonsterBehaviorType::NEVER_BLOW);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::GOOD);
    is_suitable &= this->symbol_definition.matches_character(symbol);
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_gay_nest(void) const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->behavior_flags.has_not(MonsterBehaviorType::KILL_BODY) || this->behavior_flags.has(MonsterBehaviorType::NEVER_BLOW);
    is_suitable &= this->kind_flags.has(MonsterKindType::HOMO_SEXUAL);
    is_suitable &= this->is_male();
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

bool MonraceDefinition::is_suitable_for_les_nest(void) const
{
    auto is_suitable = this->is_suitable_for_special_room();
    is_suitable &= this->behavior_flags.has_not(MonsterBehaviorType::KILL_BODY) || this->behavior_flags.has(MonsterBehaviorType::NEVER_BLOW);
    is_suitable &= this->kind_flags.has(MonsterKindType::HOMO_SEXUAL);
    is_suitable &= this->is_female();
    is_suitable &= this->alliance_idx == AllianceType::NONE;
    return is_suitable;
}

void MonraceDefinition::init_sex(uint32_t value)
{
    const auto sex_tmp = i2enum<MonsterSex>(value);
    if ((sex_tmp < MonsterSex::NONE) || (sex_tmp >= MonsterSex::MAX)) {
        THROW_EXCEPTION(std::logic_error, "Invalid monrace sex is specified!");
    }

    this->sex = sex_tmp;
}

tl::optional<std::string> MonraceDefinition::probe_lore()
{
    auto n = false;
    if (this->get_woken_count() != MAX_UCHAR) {
        n = true;
    }

    if (this->get_unnoticed_count() != MAX_UCHAR) {
        n = true;
    }

    this->set_woken_count(MAX_UCHAR);
    this->set_unnoticed_count(MAX_UCHAR);
    for (size_t i = 0; i < this->blows.size(); i++) {
        const auto &blow = this->blows[i];
        if ((blow.effect != RaceBlowEffectType::NONE) || (blow.method != RaceBlowMethodType::NONE)) {
            if (i >= this->get_seen_blows().size()) {
                this->get_seen_blows().resize(i + 1, 0);
            }
            if (this->get_seen_blows()[i] != MAX_UCHAR) {
                n = true;
            }

            this->get_seen_blows()[i] = MAX_UCHAR;
        }
    }

    using Mdt = MonsterDropType;
    auto num_drops = (this->drop_flags.has(Mdt::DROP_4D2) ? 8 : 0);
    num_drops += (this->drop_flags.has(Mdt::DROP_3D2) ? 6 : 0);
    num_drops += (this->drop_flags.has(Mdt::DROP_2D2) ? 4 : 0);
    num_drops += (this->drop_flags.has(Mdt::DROP_1D2) ? 2 : 0);
    num_drops += (this->drop_flags.has(Mdt::DROP_90) ? 1 : 0);
    num_drops += (this->drop_flags.has(Mdt::DROP_60) ? 1 : 0);
    if (this->drop_flags.has_not(Mdt::ONLY_GOLD)) {
        if (this->get_most_items_dropped() != num_drops) {
            n = true;
        }

        this->set_most_items_dropped(num_drops);
    }

    if (this->drop_flags.has_not(Mdt::ONLY_ITEM)) {
        if (this->get_most_gold_dropped() != num_drops) {
            n = true;
        }

        this->set_most_gold_dropped(num_drops);
    }

    if (this->get_seen_spell_kinds_count() != MAX_UCHAR) {
        n = true;
    }

    this->set_seen_spell_kinds_count(MAX_UCHAR);
    n |= count_lore_mflag_group(this->resistance_flags, this->get_known_resistances()) > 0;
    n |= count_lore_mflag_group(this->ability_flags, this->get_known_abilities()) > 0;
    n |= count_lore_mflag_group(this->aura_flags, this->get_known_auras()) > 0;
    n |= count_lore_mflag_group(this->behavior_flags, this->get_known_habits()) > 0;
    n |= count_lore_mflag_group(this->drop_flags, this->get_known_drops()) > 0;
    n |= count_lore_mflag_group(this->feature_flags, this->get_known_movements()) > 0;
    n |= count_lore_mflag_group(this->special_flags, this->get_known_special_traits()) > 0;
    n |= count_lore_mflag_group(this->misc_flags, this->get_known_other_traits()) > 0;

    this->get_known_resistances() = this->resistance_flags;
    this->get_known_abilities() = this->ability_flags;
    this->get_known_auras() = this->aura_flags;
    this->get_known_habits() = this->behavior_flags;
    this->get_known_drops() = this->drop_flags;
    this->get_known_movements() = this->feature_flags;
    this->get_known_special_traits() = this->special_flags;
    this->get_known_other_traits() = this->misc_flags;
    if (!this->knows_evolution()) {
        n = true;
    }

    this->notice_evolution();
    if (n == 0) {
        return tl::nullopt;
    }

#ifdef JP
    return fmt::format("{}についてさらに詳しくなった気がする。", this->name);
#else
    const char *preamble = "You now know more about ";
    if (this->kind_flags.has(MonsterKindType::UNIQUE)) {
        return fmt::format("{}{}.", preamble, this->name);
    }
    const auto nm = pluralize(this->name);
    return fmt::format("{}{}.", preamble, nm);
#endif
}

void MonraceDefinition::make_lore_treasure(int num_item, int num_gold)
{
    this->raise_most_items_dropped(num_item);
    this->raise_most_gold_dropped(num_gold);

    if (this->drop_flags.has(MonsterDropType::DROP_GOOD)) {
        this->get_known_drops().set(MonsterDropType::DROP_GOOD);
    }

    if (this->drop_flags.has(MonsterDropType::DROP_GREAT)) {
        this->get_known_drops().set(MonsterDropType::DROP_GREAT);
    }
}

void MonraceDefinition::emplace_drop_artifact(FixedArtifactId fa_id, int chance)
{
    this->drop_artifacts.emplace_back(fa_id, chance);
}

void MonraceDefinition::emplace_reinforce(MonraceId monrace_id, const Dice &dice)
{
    this->reinforces.emplace_back(monrace_id, dice);
}

/*!
 * @brief 該当モンスター種族が1体以上実体化されているかを返す
 * @return 実体の有無
 */
bool MonraceDefinition::has_entity() const
{
    return this->cur_num > 0;
}

/*!
 * @brief モンスターリストを走査し、生きているか死んでいるユニークだけを抽出する
 * @param is_alive 生きているユニークのリストならばTRUE、撃破したユニークのリストならばFALSE
 * @return is_aliveの条件に見合うユニークがいたらTRUE、それ以外はFALSE
 * @details 闘技場のモンスターとは再戦できないので、生きているなら表示から外す.
 */
bool MonraceDefinition::should_display(bool is_alive) const
{
    if (this->kind_flags.has_not(MonsterKindType::UNIQUE)) {
        return false;
    }

    const auto is_except_arena = is_alive ? (this->rarity > 100) && (this->misc_flags.has_not(MonsterMiscType::QUESTOR)) : false;
    if (is_except_arena) {
        return false;
    }

    if (is_alive) {
        return this->max_num > 0;
    }

    return this->max_num == 0;
}

/*!
 * @brief 詳細情報(HP,AC,スキルダメージの量)を得ることができるかを返す
 * @return モンスターの詳細情報を得る条件が満たされているか否か
 * @details 高レベルモンスターほど撃破数は少なくても詳細を知ることができる
 */
bool MonraceDefinition::is_details_known() const
{
    const auto kills_all_games = this->get_kills_all_games();
    if ((this->get_seen_spell_kinds_count() == MAX_UCHAR) || (kills_all_games > 304 / (4 + this->level))) {
        return true;
    }

    if (this->kind_flags.has_not(MonsterKindType::UNIQUE)) {
        return false;
    }

    return kills_all_games > 304 / (38 + (5 * this->level) / 4);
}

/*!
 * @brief モンスターの打撃威力を知ることができるかどうかを返す
 * @param num_blow 確認したい攻撃手番
 * @return 敵のダメージダイスを知る条件が満たされているか否か
 * @details レベルの高いモンスターほど被打撃数が少なくても打撃威力が分かる
 */
bool MonraceDefinition::is_blow_damage_known(int num_blow) const
{
    if (num_blow >= static_cast<int>(this->blows.size()) || num_blow >= static_cast<int>(this->get_seen_blows().size())) {
        return false;
    }
    const auto r_blow = this->get_seen_blows()[num_blow];
    auto max_damage = this->blows[num_blow].damage_dice.maxroll();
    if (max_damage >= ((4 + this->level) * MAX_UCHAR) / 80) {
        max_damage = ((4 + this->level) * MAX_UCHAR - 1) / 80;
    }

    if ((4 + this->level) * r_blow > 80 * max_damage) {
        return true;
    }

    if (this->kind_flags.has_not(MonsterKindType::UNIQUE)) {
        return false;
    }

    return (4 + this->level) * (2 * r_blow) > 80 * max_damage;
}

/*!
 * @brief ユニークモンスターの撃破状態を更新する
 * @todo 状態変更はモンスター「定義」ではないので将来的に別クラスへ分離する
 */
void MonraceDefinition::kill_unique()
{
    this->max_num = 0;
}

/*!
 * @brief ユニークを倒したレベルと時刻を消す
 */
void MonraceDefinition::clear_defeat()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->clear_defeat();
}

short MonraceDefinition::get_defeat_level() const
{
    if (this->idx == MonraceId::PLAYER) {
        return 0;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_defeat_level();
}

void MonraceDefinition::set_defeat_level(int player_level)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_defeat_level(player_level);
}

uint32_t MonraceDefinition::get_defeat_time() const
{
    if (this->idx == MonraceId::PLAYER) {
        return 0;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_defeat_time();
}

void MonraceDefinition::set_defeat_time(uint32_t time)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_defeat_time(time);
}

bool MonraceDefinition::has_defeat() const
{
    if (this->idx == MonraceId::PLAYER) {
        return false;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->has_defeat();
}

const EnumClassFlagGroup<MonsterAbilityType> &MonraceDefinition::get_known_abilities() const
{
    static const EnumClassFlagGroup<MonsterAbilityType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_abilities();
}

EnumClassFlagGroup<MonsterAbilityType> &MonraceDefinition::get_known_abilities()
{
    static EnumClassFlagGroup<MonsterAbilityType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_abilities();
}

const EnumClassFlagGroup<MonsterAuraType> &MonraceDefinition::get_known_auras() const
{
    static const EnumClassFlagGroup<MonsterAuraType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_auras();
}

EnumClassFlagGroup<MonsterAuraType> &MonraceDefinition::get_known_auras()
{
    static EnumClassFlagGroup<MonsterAuraType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_auras();
}

const EnumClassFlagGroup<MonsterBehaviorType> &MonraceDefinition::get_known_habits() const
{
    static const EnumClassFlagGroup<MonsterBehaviorType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_habits();
}

EnumClassFlagGroup<MonsterBehaviorType> &MonraceDefinition::get_known_habits()
{
    static EnumClassFlagGroup<MonsterBehaviorType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_habits();
}

const EnumClassFlagGroup<MonsterKindType> &MonraceDefinition::get_known_creature_kinds() const
{
    static const EnumClassFlagGroup<MonsterKindType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_creature_kinds();
}

EnumClassFlagGroup<MonsterKindType> &MonraceDefinition::get_known_creature_kinds()
{
    static EnumClassFlagGroup<MonsterKindType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_creature_kinds();
}

const EnumClassFlagGroup<MonsterEraType> &MonraceDefinition::get_known_eras() const
{
    static const EnumClassFlagGroup<MonsterEraType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_eras();
}

EnumClassFlagGroup<MonsterEraType> &MonraceDefinition::get_known_eras()
{
    static EnumClassFlagGroup<MonsterEraType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_eras();
}

const EnumClassFlagGroup<MonsterResistanceType> &MonraceDefinition::get_known_resistances() const
{
    static const EnumClassFlagGroup<MonsterResistanceType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_resistances();
}

EnumClassFlagGroup<MonsterResistanceType> &MonraceDefinition::get_known_resistances()
{
    static EnumClassFlagGroup<MonsterResistanceType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_resistances();
}

const EnumClassFlagGroup<MonsterDropType> &MonraceDefinition::get_known_drops() const
{
    static const EnumClassFlagGroup<MonsterDropType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_drops();
}

EnumClassFlagGroup<MonsterDropType> &MonraceDefinition::get_known_drops()
{
    static EnumClassFlagGroup<MonsterDropType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_drops();
}

const EnumClassFlagGroup<MonsterFeatureType> &MonraceDefinition::get_known_movements() const
{
    static const EnumClassFlagGroup<MonsterFeatureType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_movements();
}

EnumClassFlagGroup<MonsterFeatureType> &MonraceDefinition::get_known_movements()
{
    static EnumClassFlagGroup<MonsterFeatureType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_movements();
}

const EnumClassFlagGroup<MonsterSpecialType> &MonraceDefinition::get_known_special_traits() const
{
    static const EnumClassFlagGroup<MonsterSpecialType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_special_traits();
}

EnumClassFlagGroup<MonsterSpecialType> &MonraceDefinition::get_known_special_traits()
{
    static EnumClassFlagGroup<MonsterSpecialType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_special_traits();
}

const EnumClassFlagGroup<MonsterMiscType> &MonraceDefinition::get_known_other_traits() const
{
    static const EnumClassFlagGroup<MonsterMiscType> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_other_traits();
}

EnumClassFlagGroup<MonsterMiscType> &MonraceDefinition::get_known_other_traits()
{
    static EnumClassFlagGroup<MonsterMiscType> scratch;
    if (this->idx == MonraceId::PLAYER) {
        scratch.clear();
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_known_other_traits();
}

bool MonraceDefinition::is_dead_unique() const
{
    return this->kind_flags.has(MonsterKindType::UNIQUE) && (this->mob_num == 0);
}

void MonraceDefinition::reset_current_numbers()
{
    this->cur_num = 0;
}

void MonraceDefinition::increment_current_numbers()
{
    this->cur_num++;
}

void MonraceDefinition::decrement_current_numbers()
{
    this->cur_num--;
}

void MonraceDefinition::reset_max_number()
{
    if (this->kind_flags.has(MonsterKindType::UNIQUE) || this->population_flags.has(MonsterPopulationType::ONLY_ONE)) {
        this->max_num = MAX_UNIQUE_NUM;
        this->mob_num = MAX_UNIQUE_NUM;
        return;
    }

    if (this->population_flags.has(MonsterPopulationType::NAZGUL)) {
        this->max_num = MAX_NAZGUL_NUM;
        this->mob_num = MAX_NAZGUL_NUM;
        return;
    }

    if (this->population_flags.has(MonsterPopulationType::BUNBUN_STRIKER)) {
        this->max_num = MAX_BUNBUN_NUM;
        this->mob_num = MAX_BUNBUN_NUM;
        return;
    }

    this->max_num = this->mob_num;
}

int MonraceDefinition::get_killed_player_count() const
{
    return MonraceRecords::get_instance().get_killed_player_count(this->idx);
}

int MonraceDefinition::get_witnessed_kills_this_game() const
{
    return MonraceRecords::get_instance().get_witnessed_kills_this_game(this->idx);
}

int MonraceDefinition::get_kills_this_game() const
{
    return MonraceRecords::get_instance().get_kills_this_game(this->idx);
}

int MonraceDefinition::get_kills_all_games() const
{
    return MonraceRecords::get_instance().get_kills_all_games(this->idx);
}

bool MonraceDefinition::has_been_killed() const
{
    return this->get_kills_all_games() > 0;
}

void MonraceDefinition::increment_killed_player_count()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->increment_killed_player_count();
}

void MonraceDefinition::increment_witnessed_kills_this_game()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->increment_witnessed_kills_this_game();
}

void MonraceDefinition::increment_kills_this_game()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->increment_kills_this_game();
}

void MonraceDefinition::increment_kills_all_games()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->increment_kills_all_games();
}

void MonraceDefinition::set_killed_player_count(int count)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_killed_player_count(count);
}

void MonraceDefinition::set_witnessed_kills_this_game(int count)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_witnessed_kills_this_game(count);
}

void MonraceDefinition::set_kills_this_game(int count)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_kills_this_game(count);
}

void MonraceDefinition::set_kills_all_games(int count)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_kills_all_games(count);
}

void MonraceDefinition::clear_this_game_kills()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->clear_this_game_kills();
}

uint8_t MonraceDefinition::get_woken_count() const
{
    if (this->idx == MonraceId::PLAYER) {
        return 0;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_woken_count();
}

void MonraceDefinition::increment_woken_count()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->increment_woken_count();
}

void MonraceDefinition::set_woken_count(int count)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_woken_count(count);
}

uint8_t MonraceDefinition::get_unnoticed_count() const
{
    if (this->idx == MonraceId::PLAYER) {
        return 0;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_unnoticed_count();
}

void MonraceDefinition::increment_unnoticed_count()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->increment_unnoticed_count();
}

void MonraceDefinition::set_unnoticed_count(int count)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_unnoticed_count(count);
}

bool MonraceDefinition::knows_evolution() const
{
    if (this->idx == MonraceId::PLAYER) {
        return false;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->knows_evolution();
}

void MonraceDefinition::notice_evolution()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->notice_evolution();
}

void MonraceDefinition::set_knows_evolution(bool known)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_knows_evolution(known);
}

int MonraceDefinition::get_most_gold_dropped() const
{
    if (this->idx == MonraceId::PLAYER) {
        return 0;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_most_gold_dropped();
}

int MonraceDefinition::get_most_items_dropped() const
{
    if (this->idx == MonraceId::PLAYER) {
        return 0;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_most_items_dropped();
}

void MonraceDefinition::raise_most_gold_dropped(int amount)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->raise_most_gold_dropped(amount);
}

void MonraceDefinition::raise_most_items_dropped(int amount)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->raise_most_items_dropped(amount);
}

void MonraceDefinition::set_most_gold_dropped(int amount)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_most_gold_dropped(amount);
}

void MonraceDefinition::set_most_items_dropped(int amount)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_most_items_dropped(amount);
}

uint8_t MonraceDefinition::get_seen_spell_kinds_count() const
{
    if (this->idx == MonraceId::PLAYER) {
        return 0;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_seen_spell_kinds_count();
}

bool MonraceDefinition::has_seen_spell() const
{
    if (this->idx == MonraceId::PLAYER) {
        return false;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->has_seen_spell();
}

void MonraceDefinition::increment_seen_spell_kinds_count()
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->increment_seen_spell_kinds_count();
}

void MonraceDefinition::set_seen_spell_kinds_count(int count)
{
    if (this->idx == MonraceId::PLAYER) {
        return;
    }

    MonraceRecords::get_instance().get_record(this->idx)->set_seen_spell_kinds_count(count);
}

const std::vector<uint8_t> &MonraceDefinition::get_seen_blows() const
{
    static const std::vector<uint8_t> empty;
    if (this->idx == MonraceId::PLAYER) {
        return empty;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_seen_blows();
}

std::vector<uint8_t> &MonraceDefinition::get_seen_blows()
{
    // 「resize() してから添字で書く」を呼び直しながら行えるよう、ここでは中身を消さない
    static std::vector<uint8_t> scratch;
    if (this->idx == MonraceId::PLAYER) {
        return scratch;
    }

    return MonraceRecords::get_instance().get_record(this->idx)->get_seen_blows();
}

void MonraceDefinition::decrement_mob_numbers()
{
    if (this->mob_num > 0) {
        this->mob_num--;
    }
}

void MonraceDefinition::emplace_final_summon(MonraceId id, int probability, int min_summon_num, int max_summon_num, int radius)
{
    this->final_summons.emplace_back(MonsterSummon(id, probability, min_summon_num, max_summon_num, radius));
}

const std::vector<MonsterSummon> &MonraceDefinition::get_final_summons() const
{
    return this->final_summons;
}

/*!
 * @brief モンスター闘技場 (ギャンブル)に出場できるかを返す
 * @return 出場可不可
 */
bool MonraceDefinition::is_suitable_for_arena() const
{
    auto is_suitable = this->behavior_flags.has_not(MonsterBehaviorType::NEVER_MOVE);
    is_suitable &= this->misc_flags.has_not(MonsterMiscType::MULTIPLY);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::MONKEY_SPACE);
    is_suitable &= this->kind_flags.has_not(MonsterKindType::QUANTUM) || this->kind_flags.has(MonsterKindType::UNIQUE);
    is_suitable &= this->feature_flags.has_not(MonsterFeatureType::AQUATIC);
    is_suitable &= this->misc_flags.has_not(MonsterMiscType::CHAMELEON);
    is_suitable &= !this->is_explodable();
    return is_suitable;
}

bool MonraceDefinition::has_blow_with_damage() const
{
    auto max_blow_damage = 0;
    for (const auto &blow : this->blows) {
        if (blow.effect != RaceBlowEffectType::DR_MANA) {
            max_blow_damage += blow.damage_dice.num;
        }
    }

    return max_blow_damage > 0;
}

/*!
 * @brief エルドリッチホラーの形容詞種別を決める
 * @return エルドリッチホラーの形容詞
 */
const std::string &MonraceDefinition::decide_horror_message() const
{
    const int horror_desc_common_size = horror_desc_common.size();
    auto horror_num = randint0(horror_desc_common_size + horror_desc_evil.size());
    if (horror_num < horror_desc_common_size) {
        return horror_desc_common[horror_num];
    }

    if (this->kind_flags.has(MonsterKindType::EVIL)) {
        return horror_desc_evil[horror_num - horror_desc_common_size];
    }

    return horror_desc_neutral[horror_num - horror_desc_common_size];
}
