#pragma once

#include "alliance/alliance.h"
#include "artifact/fixed-art-types.h"
#include "locale/localized-string.h"
#include "monster-attack/monster-attack-effect.h"
#include "monster-attack/monster-attack-table.h"
#include "monster-race/monster-aura-types.h"
#include "monster-race/race-ability-flags.h"
#include "monster-race/race-behavior-flags.h"
#include "monster-race/race-brightness-flags.h"
#include "monster-race/race-drop-flags.h"
#include "monster-race/race-era-flags.h"
#include "monster-race/race-feature-flags.h"
#include "monster-race/race-flags-resistance.h"
#include "monster-race/race-kind-flags.h"
#include "monster-race/race-misc-flags.h"
#include "monster-race/race-population-flags.h"
#include "monster-race/race-sex-const.h"
#include "monster-race/race-speak-flags.h"
#include "monster-race/race-special-flags.h"
#include "monster-race/race-visual-flags.h"
#include "monster-race/race-wilderness-flags.h"
#include "mutation/mutation-flag-types.h"
#include "player-ability/player-ability-types.h"
#include "player-info/class-types.h"
#include "player-info/race-types.h"
#include "player/player-personality-types.h"
#include "realm/realm-types.h"
#include "system/angband.h"
#include "system/baseitem/civilization-level-types.h"
#include "system/material-type-definition.h"
#include "system/monrace/body-structure-types.h"
#include "system/monrace/extended-slot.h"
#include "system/monrace/monrace-message.h"
#include "system/monrace/monrace-record.h"
#include "util/dice.h"
#include "util/flag-group.h"
#include "view/display-symbol.h"
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <tl/optional.hpp>
#include <vector>

enum class AttributeType : int;
enum class FixedArtifactId : short;
enum class MonraceId : int16_t;

/*!
 * @brief 固定アイテム指定 (`equip_kinds` / `equip_tvals` / `drop_kinds` / `drop_tvals` 共通)
 * @details `equip_*` は生成時に持たせて装備させる指定 (撃破すれば所持品ごと落ちる)、
 *          `drop_*` は死亡時に初めて生成する指定。書式は 4 者で完全に同一で、
 *          `id` がベースアイテムID (`*_kinds`) かアイテム種別 (`*_tvals`) かだけが異なる。
 *          以前は `std::tuple<int, int, short, int, int, int>` だったが、
 *          ダイス 2 要素の順序をリーダと利用側で取り違えており
 *          ("XdY" 指定が実質 "YdX" になっていた)、思い出表示とも食い違っていた。
 *          位置依存で誤りやすいタプルをやめ、個数ダイスは `Dice` 型で保持する。
 */
/*!
 * @brief `*_tval` で tval 単体ではなくベースアイテムの分類を指定するための種別
 * @details `kind_is_book` / `kind_is_good_book` のように tval を跨ぐ述語を
 * データから指定するためのもの。`NONE` なら従来どおり `tval` で絞る。
 */
enum class MonraceDropCategory {
    NONE,
    SPELL_BOOK, //!< 魔法書全般 (`BaseitemKey::is_spell_book`)
    HIGH_LEVEL_BOOK, //!< 高位魔法書 (`BaseitemKey::is_high_level_book`)
};

class MonraceDropKind {
public:
    int numerator{}; //!< 発生確率の分子 ("X_IN_Y" の X)
    int denominator{}; //!< 発生確率の分母 ("X_IN_Y" の Y)
    short id{}; //!< `*_kinds` ではベースアイテムID、`*_tvals` ではアイテム種別
    int grade{}; //!< 品質等級 (-2:呪い 〜 2:優良、3:特別)
    Dice dice{}; //!< 個数のダイス

    /*!
     * @brief 種族の累計撃破数がこの値の倍数のときのみ発火させる (1 = 常に発火)
     * @details 「確実に N 体に 1 体」を表すための指定。`numerator` /
     * `denominator` の確率抽選とは AND で組み合わさる。累計撃破数を
     * 参照する性質上 **`drop_*` 専用**で、`equip_*` への指定は読込時に弾く。
     */
    int kill_interval = 1;

    /*!
     * @brief `*_tval` の品目選定を深度加重アロケーションテーブル経由にするか
     * @details 既定 (false) は当該種別の全 sval から一様抽選する。true にすると
     * 通常のアイテム生成 (`make_object`) と同じ深度・レアリティ加重で選ばれ、
     * 生成階を超える深度の品は出ない。品目を指定しない **`*_tval` 専用**で、
     * `*_kind` への指定は読込時に弾く。
     */
    bool use_allocation_table = false;

    /*!
     * @brief 排他グループ番号 (0 = グループ無し)
     * @details 同じ正の値を持つエントリ同士は「どれか 1 つだけ」しか発火しない。
     * リスト順に確率抽選し、**最初に当たったものだけ**を採用して同グループの
     * 以降のエントリはスキップする (先勝ちカスケード)。`randint1(N)` で
     * 択一していた旧ハードコーディングを忠実に表現するための指定。
     * グループは 1 つのリスト (`drop_kinds` / `drop_tvals` / …) の中で閉じており、
     * 別リストのエントリとは同じ番号でもグループを共有しない。
     */
    int exclusive_group = 0;

    /*!
     * @brief 生成したアイテムに `ItemMagicApplier` による魔法的強化を与えるか
     * @details 既定 (true) は `grade` に応じた強化を適用する。false にすると
     * `grade` を無視してベースアイテムのまま (`to_h` / `to_d` 等は
     * ベースアイテム定義値のまま、エゴ・アーティファクト化・呪い無し) で
     * 生成する。ハードコーディングされていた「素のアイテムを落とす」処理を
     * 忠実に移行するための指定。
     */
    bool apply_magic = true;

    /*!
     * @brief `*_tval` の品目選定で許す最小 sval (0 = 下限なし)
     * @details 当該種別のうち `sval >= sval_min` の品だけを候補にする。
     * 「折れていない剣」(`kind_is_sword` の `sval > 2`) のように、種別の中の
     * 一部を除きたいハードコーディングを忠実に移行するための指定。
     * 品目を名指しする **`*_kind` では意味を持たない**ため読込時に弾く。
     */
    int sval_min = 0;

    /*!
     * @brief 魔法的強化で固定アーティファクト化を許すか
     * @details 既定 (false) は `AM_NO_FIXED_ART` 付きで強化するため固定
     * アーティファクトにはならない。true にするとこのフラグを外し、通常の
     * アイテム生成 (`make_object`) と同じく power 2 で 1 回だけ固定
     * アーティファクト化を試みる。`apply_magic` が false なら無意味。
     */
    bool allows_fixed_artifact = false;

    /*!
     * @brief 発火に必要な最小の階層 (0 = 制限なし)
     * @details 生成階 (`dun_level`) がこの値未満なら発火しない。旧
     * `on_dead_mimics()` が持っていた `dun_level <= N` の浅階ガード
     * (「浅い階では落とさない」) を忠実に移行するための指定。
     * `kill_interval` と同様、これで弾かれたエントリは `exclusive_group` を
     * 消費しない。
     */
    int min_dun_level = 0;

    /*!
     * @brief tval ではなくベースアイテムの分類で候補を絞る (`NONE` なら tval 指定)
     * @details 魔法書のように複数 tval に跨る分類を指定するための **`*_tval` 専用**
     * オプション。指定した場合 `tval` は省略でき、書いても無視される。
     */
    MonraceDropCategory category = MonraceDropCategory::NONE;

    /*!
     * @brief 必ずこの固定アーティファクトとして生成する (`NONE` なら指定なし)
     * @details エントリが発火したとき、その固定アーティファクトが未生成なら
     * `grade` / `apply_magic` に依らず**必ず**それを (アーティファクトの
     * ベースアイテムで) 生成し、生成済みにする。既に生成済みなら (個数ダイスで
     * 2 個目以降になった分も) 従来どおり `id` のベースアイテムを生成する。
     * 品目を名指しする **`*_kind` 専用**。
     */
    FixedArtifactId fixed_artifact = FixedArtifactId::NONE;
};

/*!
 * @brief 死亡時爆発の指定 (JSON キー `death_explosion`)
 * @details 旧 `on_dead_unmaker` 相当の `case` 群が個別に書いていた
 * 「死亡時に project() で爆発する」処理をデータ化したもの。
 * 固定ダメージは `"Nd1"` と書く (`rand_range(1, 1)` は乱数を消費しないので
 * 乱数列は変わらない)。
 */
class MonraceDeathExplosion {
public:
    AttributeType attribute{}; //!< 爆発の属性
    int radius = 0; //!< 効果半径
    Dice damage_dice{}; //!< ダメージダイス
};

/*!
 * @brief 死亡時ランダムアーティファクト生成の指定 (JSON キー `death_random_artifact`)
 * @details 旧 `on_dead_random_artifact()` を呼ぶ `case` 群をデータ化したもの。
 * 「指定種別の装備品を、まともな☆になるまで振り直して 1 個落とす」処理。
 */
class MonraceDeathRandomArtifact {
public:
    short tval{}; //!< 候補とするアイテム種別
    int sval_min = 0; //!< 候補として許す最小 sval (0 で下限なし)
};

class DropArtifact {
public:
    DropArtifact(FixedArtifactId fa_id, int chance, tl::optional<AttributeType> required_attribute = tl::nullopt);
    FixedArtifactId fa_id;
    int chance; //!< ドロップ確率 (%)

    /*!
     * @brief この属性で止めを刺したときだけ落とす (未指定なら属性を問わない)
     * @details メカジキを冷気で倒したときだけ『フローズン・ソードフィッシュ』が
     * 出る、といった条件付きドロップ用。
     */
    tl::optional<AttributeType> required_attribute;
};

class MonsterBlow {
public:
    RaceBlowMethodType method{};
    RaceBlowEffectType effect{};
    Dice damage_dice;
};

class MonsterSummon {
public:
    MonsterSummon(MonraceId id, int probability, int min_num, int max_num, int radius);
    MonraceId id;
    int probability;
    int min_num;
    int max_num;
    int radius;
};

class MonraceDefinition;
class Reinforce {
public:
    Reinforce(MonraceId monrace_id, Dice dice);
    MonraceId get_monrace_id() const;
    bool is_valid() const;
    const MonraceDefinition &get_monrace() const;
    std::string get_dice_as_string() const;
    int roll_dice() const;
    int roll_max_dice() const;

private:
    MonraceId monrace_id;
    Dice dice;
};

/*!
 * @brief モンスター種族の定義構造体
 * @details
 * Monster "race" information, including racial memories
 *
 * Note that "d_attr" and "d_char" are used for MORE than "visual" stuff.
 *
 * Note that "x_attr" and "x_char" are used ONLY for "visual" stuff.
 *
 * Note that "cur_num" (and "max_num") represent the number of monsters
 * of the given race currently on (and allowed on) the current level.
 * This information yields the "dead" flag for Unique monsters.
 *
 * Note that "max_num" is reset when a new player is created.
 * Note that "cur_num" is reset when a new level is created.
 *
 * Note that several of these fields, related to "recall", can be
 * scrapped if space becomes an issue, resulting in less "complete"
 * monster recall (no knowledge of spells, etc).  All of the "recall"
 * fields have a special prefix to aid in searching for them.
 */
enum class DungeonId;
enum class GridFlow : int;
class MonraceDefinition {
public:
    MonraceDefinition();
    MonraceDefinition(const MonraceDefinition &) = delete;
    MonraceDefinition &operator=(const MonraceDefinition &) = delete;
    MonraceDefinition(MonraceDefinition &&) = default;
    MonraceDefinition &operator=(MonraceDefinition &&) = delete;

    MonraceId idx{};
    LocalizedString name{}; //!< モンスターの名称
    std::string text = ""; //!< 思い出テキストのオフセット / Lore text offset
    std::string tag = ""; //!< モンスターのタグ / Monster tag
    Dice hit_dice; //!< HPのダイス / Creatures hit dice
    Dice hit_dice_per_level; //!< レベル別HPテーブル用の1レベルあたりHPダイス (任意指定。未指定時は hit_dice から既定値を算出)
    ARMOUR_CLASS ac{}; //!< アーマークラス / Armour Class
    SLEEP_DEGREE sleep{}; //!< 睡眠値 / Inactive counter (base)
    POSITION aaf{}; //!< 感知範囲(1-100スクエア) / Area affect radius (1-100)
    byte speed{}; //!< 加速(110で+0) / Speed (normally 110)
    EXP mexp{}; //!< 殺害時基本経験値 / Exp value for kill
    RARITY freq_spell{}; //!< 魔法＆特殊能力仕様頻度(1/n) /  Spell frequency
    MonsterSex sex{}; //!< 性別 / Sex
    player_personality_type personality = PERSONALITY_NONE; //!< 性格固定指定 (PERSONALITY_NONE で未指定=生成時ランダム) / Fixed personality (PERSONALITY_NONE means unspecified)
    PlayerRaceType player_race = PlayerRaceType::NONE; //!< 種族固定指定 (提案C1。NONEで未指定。効果は未反映で prace フィールドのみ付与)
    PlayerClassType player_class = PlayerClassType::NONE; //!< 職業固定指定 (提案C1。NONEで未指定。効果は未反映で pclass フィールドのみ付与)
    bool grows_stats = false; //!< レベルアップ時に能力値も成長させるか (提案C2。既定false=オプトイン。既定バランス不変)
    bool consumes_mp = false;
    bool drops_sacred_treasures = false; //!< 撃破者が「なまけもの」なら未生成のナマケ装備を 1 つ落とすか //!< 呪文詠唱時に MP を消費するか (提案C4。既定false=オプトイン。既定バランス不変)
    bool equips_only_fixed_items = false; //!< 生成時装備指定 (equip_kinds / equip_tvals) の品だけを装備するか。役割装備・武装度充填をせず、一般ドロップと拾った品は所持品に入れる
    EnumClassFlagGroup<PlayerMutationType> mutations{}; //!< 生成時に付与する突然変異 (提案C5。空=なし=オプトイン)
    RealmType realm_abilities = RealmType::NONE; //!< 詠唱能力を付与する魔法領域 (提案C6。NONE=なし=オプトイン。詠唱時に realm 由来の MonsterAbilityType を追加)
    RealmType realm_abilities2 = RealmType::NONE; //!< 詠唱能力を付与する第2魔法領域 (提案C6第2弾。NONE=なし=オプトイン。realm_abilities と併用して二重詠唱者に)
    RealmType player_realm1 = RealmType::NONE; //!< モンスターとしてのゲーム開始時の第1魔法領域 (NONE で未指定=職業の選択肢から無作為)
    RealmType player_realm2 = RealmType::NONE; //!< モンスターとしてのゲーム開始時の第2魔法領域 (NONE で未指定=なし)
    RealmType spellbook_realm = RealmType::NONE; //!< 魔導書学習の魔法領域 (提案C6-R。NONE=なし=オプトイン。生成時に spellbook_mask の書から realm 呪文を学習)
    uint8_t spellbook_mask = 0; //!< 学習済み魔導書のビットマスク (提案C6-R。bit b = 第b書(0..3)を学習。各書8呪文 [b*8, b*8+8) を spell_learned に登録)
    bool suffers_poison_dot = false; //!< 毒攻撃で継続毒(POISON DoT)を受けるか (提案D7。既定false=オプトイン。既定バランス不変)
    bool applies_player_race_resistances = false; //!< 付与された player_race の属性耐性を被ダメージへ反映するか (提案C1第2弾。既定false=オプトイン。既定バランス不変)
    bool applies_player_race_reflection = false; //!< 付与された player_race の反射(TR_REFLECT)をボルト反射へ反映するか (提案C1第8弾。既定false=オプトイン。既定バランス不変)
    bool applies_player_race_regeneration = false; //!< 付与された player_race の再生(TR_REGEN)を自然回復倍化へ反映するか (提案C1第10弾。既定false=オプトイン。既定バランス不変)
    bool applies_player_race_speed = false; //!< 付与された player_race の加速(TR_SPEED)を生成時の速度へ反映するか (提案C1第11弾。既定false=オプトイン。既定バランス不変)
    bool applies_player_race_telepathy = false; //!< 付与された player_race のテレパシー(TR_TELEPATHY)を AI 索敵へ反映するか (提案C3第1弾。既定false=オプトイン。既定バランス不変)
    bool grows_melee_proficiency = false; //!< レベルアップで得た戦闘習熟を近接命中へ反映するか (提案C2第2弾。既定false=オプトイン。既定バランス不変)
    bool applies_stat_combat_bonus = false; //!< 能力値(STR)を近接ダメージへ反映するか (提案C2第3弾。既定false=オプトイン。既定バランス不変)
    EnumClassFlagGroup<MonsterFeedType> meat_feed_flags;
    EnumClassFlagGroup<MonsterAbilityType> ability_flags; //!< 能力フラグ(魔法/ブレス) / Ability Flags
    EnumClassFlagGroup<MonsterAuraType> aura_flags; //!< オーラフラグ / Aura Flags
    EnumClassFlagGroup<MonsterBehaviorType> behavior_flags; //!< 能力フラグ（習性）
    EnumClassFlagGroup<MonsterVisualType> visual_flags; //!< 能力フラグ（シンボル） / Symbol Flags
    EnumClassFlagGroup<MonsterKindType> kind_flags; //!< 能力フラグ（種族・徳） / Attr Flags
    EnumClassFlagGroup<MonsterEraType> era_flags; //!< 能力フラグ（文明ランク） / Era Flags
    EnumClassFlagGroup<MonsterResistanceType> resistance_flags; //!< 耐性フラグ / Flags R (resistances info)
    EnumClassFlagGroup<MonsterDropType> drop_flags; //!< 能力フラグ（ドロップ） / Drop Flags
    EnumClassFlagGroup<MonsterWildernessType> wilderness_flags; //!< 荒野フラグ / Wilderness Flags
    EnumClassFlagGroup<MonsterFeatureType> feature_flags; //!< 能力フラグ（地形関連） / Feature Flags
    EnumClassFlagGroup<MonsterPopulationType> population_flags; //!< 能力フラグ（出現数関連） / Population Flags
    EnumClassFlagGroup<MonsterSpeakType> speak_flags; //!< 能力フラグ（セリフ） / Speaking Flags
    EnumClassFlagGroup<MonsterBrightnessType> brightness_flags; //!< 能力フラグ（明暗） / Speaking Lite or Dark
    EnumClassFlagGroup<MonsterSpecialType> special_flags; //!< 能力フラグ(特殊) / Special Flags
    EnumClassFlagGroup<MonsterMiscType> misc_flags; //!< 能力フラグ（その他） / Speaking Other
    std::vector<MonsterBlow> blows; //!< 打撃能力定義（可変長） / Monster blows
    Dice shoot_damage_dice; //!< 射撃ダメージダイス / shoot damage dice

    std::vector<std::tuple<int, int, MonraceId>> spawn_monsters; //!< 落とし子生成率
    std::vector<std::tuple<int, int, FEAT_IDX>> change_feats; //!< 地形変化率
    std::vector<std::tuple<int, int, short>> spawn_items; //!< アイテム自然生成率
    std::vector<MonraceDropKind> equip_kinds; //!< 生成時装備指定 (ベースアイテムID)
    std::vector<MonraceDropKind> equip_tvals; //!< 生成時装備指定 (アイテム種別)
    std::vector<MonraceDropKind> drop_kinds; //!< 死亡時ドロップ指定 (ベースアイテムID)
    std::vector<MonraceDropKind> drop_tvals; //!< 死亡時ドロップ指定 (アイテム種別)
    std::vector<std::tuple<int, int, MonraceId, int, int>> dead_spawns; //!< 死亡時モンスター生成

    //! 特定アーティファクトドロップリスト <アーティファクトID,ドロップ率>
    int suicide_dice_num{}; //!< 自滅ターンダイス数
    int suicide_dice_side{}; //!< 自滅ターン面数
    PERCENTAGE arena_ratio{}; //!< モンスター闘技場の掛け金倍率修正値(%基準 / 0=100%) / The adjustment ratio for gambling monster
    MonraceId next_r_idx{}; //!< 進化先モンスター種族ID
    EXP next_exp{}; //!< 進化に必要な経験値
    MonraceId transform_r_idx{}; //!< 変身先モンスター種族ID
    PERCENTAGE transform_hp_threshold{}; //!< 変身するHP閾値(最大HPの%)
    DEPTH level{}; //!< レベル / Level of creature
    tl::optional<DEPTH> max_level{}; //!< 生成上限階層 (この階層より深い階では通常生成されない。未指定なら無制限)
    RARITY rarity{}; //!< レアリティ / Rarity of creature
    DisplaySymbol symbol_definition{}; //!< 定義上のシンボル (色/文字).
    MONSTER_NUMBER max_num{}; //!< 階に最大存在できる数 / Maximum population allowed per level
    MONSTER_NUMBER mob_num{}; //!< 動員可能数
    MONSTER_NUMBER cur_num{}; //!< 階に現在いる数 / Monster population on current level
    MonraceId father{}; //!< 父親モンスター種族ID
    MonraceId mother{}; //!< 母親モンスター種族ID
    int32_t collapse_over = 0; //!< 生成条件：時空崩壊度加減
    int32_t plus_collapse{}; //!< 死亡時の時空崩壊度進行値
    FLOOR_IDX floor_id{}; //!< 存在している保存階ID /  Location of unique monster
    PERCENTAGE cur_hp_per{}; //!< 生成時現在HP率(%)
    AllianceType alliance_idx = AllianceType::NONE;
    //! 6 能力値 (STR/INT/WIS/DEX/CON/CHR) の生成時補正値 (内部 10 単位 = 表示 1.0 単位)。
    //! 値が無い (tl::nullopt) 場合はダイスロールの結果をそのまま使う。
    //! 値がある場合は get_stats() で振った結果に加算する。
    std::array<tl::optional<int>, A_MAX> stat_modifiers{};

    //! 6 能力値の生成時固定値 (内部 10 単位)。指定があればロール結果・stat_modifiers・レベル比例補正を使わずこの値にする。
    std::array<tl::optional<int>, A_MAX> fixed_stats{};

    //! 材質 (副種族)。生成時にモンスター (CreatureEntity) へ複製される。
    //! 各材質は能力値修正と AC 修正を持ち、複数同時指定できる。
    std::vector<CreatureMaterialType> materials{};

    //! 体構造。装備可能スロットを決定する。
    //! 詳細は docs/monster-body-structure-equipment-slots.md 参照。
    BodyStructureType body_structure{ BodyStructureType::HUMANOID };

    //! 文明水準。その種族が「どの文明段階に属する存在か」を表す分類。
    //! ベースアイテム側の `BaseitemDefinition::civilization` と同じ尺度で、
    //! 将来「水準の一致した品のみを装備させる」判定に使う。
    //! NONE (既定) は「文明に属さない存在」= 水準で分類しない個体。
    CivilizationLevel civilization{ CivilizationLevel::NONE };

    //! 拡張装備スロットの個別上書き (Phase 2.7)。空なら body_structure の
    //! デフォルトを使う。指定があればその種別・順序の拡張スロットを持つ。
    //! 例: [SECOND_NECK, SECOND_NECK, THIRD_HEAD] でアミュレット 2 つと
    //! 兜の追加スロットを持つカスタムモンスター。
    std::vector<ExtendedSlotType> extended_slots_override{};

    //! 武装度。生成時にどれだけ上質な装備を与えるかを表す種族固有の値。
    //! 未指定 (tl::nullopt) の場合は `get_armament_level()` が
    //! `level * ARMAMENT_LEVEL_PER_LEVEL` を既定値として返す。
    //! 直接読まず必ず `get_armament_level()` を使うこと。
    tl::optional<int> armament_level{};

    //! `armament_level` 未指定時の既定値を種族レベルから算出する係数。
    static constexpr int ARMAMENT_LEVEL_PER_LEVEL = 50;

    //! JSON で指定できる武装度の上限 (データ検証用)。既定値の最大は
    //! レベル上限 255 * ARMAMENT_LEVEL_PER_LEVEL = 12750 なので十分な余裕を持たせる。
    static constexpr int ARMAMENT_LEVEL_MAX = 100000;

    int get_armament_level() const;
    bool has_armed_profession() const;

    bool is_valid() const;
    bool is_male() const;
    bool is_female() const;
    MonsterSex get_sex() const;
    bool has_living_flag() const;
    bool has_demon_flag() const;
    bool has_undead_flag() const;
    bool is_explodable() const;
    bool is_angel_superficially() const;
    bool try_saving_throw(int caster_level) const;
    bool is_teleport_immune(const EnumClassFlagGroup<MonsterResistanceType> &flags) const;
    bool symbol_char_is_any_of(std::string_view symbol_characters) const;
    std::string get_died_message() const;
    tl::optional<bool> order_level(const MonraceDefinition &other) const;
    bool order_level_strictly(const MonraceDefinition &other) const;
    tl::optional<bool> order_pet(const MonraceDefinition &other) const;
    std::string get_pronoun_of_summoned_kin() const;
    const MonraceDefinition &get_next() const;
    std::shared_ptr<const MonraceDefinition> get_next_shared() const;
    bool is_bounty(bool unachieved_only) const;
    bool is_last_boss() const;
    int64_t calc_power() const;
    int calc_figurine_value() const;
    int calc_capture_value() const;
    std::string build_eldritch_horror_message(std::string_view description) const;
    bool has_reinforce() const;
    tl::optional<std::string> get_message(std::string_view monster_name, const MonsterMessageType message_type) const;
    const std::vector<DropArtifact> &get_drop_artifacts() const;
    const std::vector<Reinforce> &get_reinforces() const;
    bool can_generate() const;
    GridFlow get_grid_flow_type() const;
    bool is_suitable_for_floor() const;
    bool is_suitable_for_random_quest() const;
    bool is_suitable_for_shallow_water() const;
    bool is_suitable_for_deep_water() const;
    bool is_suitable_for_lava() const;
    bool is_suitable_for_trapped_pit() const;
    bool is_suitable_for_special_room() const;
    bool is_suitable_for_glass_through() const;
    bool is_suitable_for_glass_breaking() const;
    bool is_suitable_for_town() const;
    bool is_suitable_for_ocean() const;
    bool is_suitable_for_shore() const;
    bool is_suitable_for_waste() const;
    bool is_suitable_for_grass() const;
    bool is_suitable_for_wood() const;
    bool is_suitable_for_volcano() const;
    bool is_suitable_for_mountain() const;
    bool is_suitable_for_tanuki() const;
    bool is_suitable_for_figurine() const;
    bool can_entry_arena() const;
    bool is_suitable_for_nightmare(int min_level) const;
    bool is_too_deep_to_generate(int floor_level) const;
    bool is_human() const;
    bool is_eatable_human() const;
    bool is_catchable_for_fishing() const;
    bool is_suitable_for_orc_pit() const;
    bool is_suitable_for_troll_pit() const;
    bool is_suitable_for_giant_pit() const;
    bool is_suitable_for_demon_pit() const;
    bool is_suitable_for_horror_pit() const;
    bool is_suitable_for_mimic_nest() const;
    bool is_suitable_for_dog_nest() const;
    bool is_suitable_for_cat_nest() const;
    bool is_suitable_for_chapel_nest() const;
    bool is_suitable_for_jelly_nest() const;
    bool is_suitable_for_animal_nest() const;
    bool is_suitable_for_undead_nest() const;
    bool is_suitable_for_dragon_nest(const EnumClassFlagGroup<MonsterAbilityType> &dragon_breaths) const;
    bool is_suitable_for_good_nest(char symbol) const;
    bool is_suitable_for_evil_nest(char symbol) const;
    bool is_suitable_for_gay_nest() const;
    bool is_suitable_for_les_nest() const;

    void init_sex(uint32_t value);
    tl::optional<std::string> probe_lore();
    void make_lore_treasure(int num_item, int num_drop);
    void emplace_drop_artifact(FixedArtifactId fa_id, int percentage);
    void emplace_reinforce(MonraceId monrace_id, const Dice &dice);
    std::vector<DropArtifact> drop_artifacts; //!< 特定アーティファクトドロップリスト
    tl::optional<MonraceDeathExplosion> death_explosion; //!< 死亡時爆発 (未指定なら爆発しない)
    tl::optional<MonraceDeathRandomArtifact> death_random_artifact; //!< 死亡時ランダムアーティファクト (未指定なら生成しない)

    //!< @todo ここから先はミュータブルなフィールドなので分離すべき.
    bool has_entity() const;
    bool should_display(bool is_alive) const;
    bool is_details_known() const;
    bool is_blow_damage_known(int num_blow) const;
    void kill_unique();
    void clear_defeat();
    bool is_dead_unique() const;

    void reset_current_numbers();
    void increment_current_numbers();
    void decrement_current_numbers();
    void reset_max_number();

    // 撃破数・被殺害数の記録 (MonraceRecord へ this->idx で委譲する facade)
    int get_killed_player_count() const;
    int get_witnessed_kills_this_game() const;
    int get_kills_this_game() const;
    int get_kills_all_games() const;
    bool has_been_killed() const;
    void increment_killed_player_count();
    void increment_witnessed_kills_this_game();
    void increment_kills_this_game();
    void increment_kills_all_games();
    void set_killed_player_count(int count);
    void set_witnessed_kills_this_game(int count);
    void set_kills_this_game(int count);
    void set_kills_all_games(int count);
    void clear_this_game_kills();

    // 観測回数の記録 (MonraceRecord へ this->idx で委譲する facade)
    uint8_t get_woken_count() const;
    void increment_woken_count();
    void set_woken_count(int count);
    uint8_t get_unnoticed_count() const;
    void increment_unnoticed_count();
    void set_unnoticed_count(int count);
    bool knows_evolution() const;
    void notice_evolution();
    void set_knows_evolution(bool known);
    int get_most_gold_dropped() const;
    int get_most_items_dropped() const;
    void raise_most_gold_dropped(int amount);
    void raise_most_items_dropped(int amount);
    void set_most_gold_dropped(int amount);
    void set_most_items_dropped(int amount);
    uint8_t get_seen_spell_kinds_count() const;
    bool has_seen_spell() const;
    void increment_seen_spell_kinds_count();
    void set_seen_spell_kinds_count(int count);
    const std::vector<uint8_t> &get_seen_blows() const;
    std::vector<uint8_t> &get_seen_blows();

    // 撃破レベル・撃破時刻の記録 (MonraceRecord へ this->idx で委譲する facade)
    short get_defeat_level() const;
    void set_defeat_level(int player_level);
    uint32_t get_defeat_time() const;
    void set_defeat_time(uint32_t time);
    bool has_defeat() const;

    // 知ったフラグ群の記録 (MonraceRecord へ this->idx で委譲する facade)
    const EnumClassFlagGroup<MonsterAbilityType> &get_known_abilities() const;
    EnumClassFlagGroup<MonsterAbilityType> &get_known_abilities();
    const EnumClassFlagGroup<MonsterAuraType> &get_known_auras() const;
    EnumClassFlagGroup<MonsterAuraType> &get_known_auras();
    const EnumClassFlagGroup<MonsterBehaviorType> &get_known_habits() const;
    EnumClassFlagGroup<MonsterBehaviorType> &get_known_habits();
    const EnumClassFlagGroup<MonsterKindType> &get_known_creature_kinds() const;
    EnumClassFlagGroup<MonsterKindType> &get_known_creature_kinds();
    const EnumClassFlagGroup<MonsterEraType> &get_known_eras() const;
    EnumClassFlagGroup<MonsterEraType> &get_known_eras();
    const EnumClassFlagGroup<MonsterResistanceType> &get_known_resistances() const;
    EnumClassFlagGroup<MonsterResistanceType> &get_known_resistances();
    const EnumClassFlagGroup<MonsterDropType> &get_known_drops() const;
    EnumClassFlagGroup<MonsterDropType> &get_known_drops();
    const EnumClassFlagGroup<MonsterFeatureType> &get_known_movements() const;
    EnumClassFlagGroup<MonsterFeatureType> &get_known_movements();
    const EnumClassFlagGroup<MonsterSpecialType> &get_known_special_traits() const;
    EnumClassFlagGroup<MonsterSpecialType> &get_known_special_traits();
    const EnumClassFlagGroup<MonsterMiscType> &get_known_other_traits() const;
    EnumClassFlagGroup<MonsterMiscType> &get_known_other_traits();

    void decrement_mob_numbers();
    void emplace_final_summon(MonraceId id, int probability, int min_summon_num, int max_summon_num, int radius);
    const std::vector<MonsterSummon> &get_final_summons() const;

private:
    std::unordered_map<MonsterMessageType, MonsterMessage> messages; //!< メッセージリスト
    std::vector<Reinforce> reinforces; //!< 指定護衛リスト
    std::vector<MonsterSummon> final_summons; //!< 死亡召喚リスト

    bool is_suitable_for_arena() const;
    bool has_blow_with_damage() const;
    const std::string &decide_horror_message() const;
};
