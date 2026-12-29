/*!
 * @file player-class.cpp
 * @brief プレイヤーの職業クラスに基づく耐性・能力の判定処理等を行うクラス
 * @details PlayerRaceからPlayerClassへの依存はあるが、逆は依存させないこと.
 */

#include "player-base/player-class.h"
#include "cmd-io/diary-subtitle-table.h"
#include "core/stuff-handler.h"
#include "inventory/inventory-slot-types.h"
#include "mind/mind-elementalist.h"
#include "player-info/bard-data-type.h"
#include "player-info/bluemage-data-type.h"
#include "player-info/dancer-data-type.h"
#include "player-info/equipment-info.h"
#include "player-info/force-trainer-data-type.h"
#include "player-info/magic-eater-data-type.h"
#include "player-info/mane-data-type.h"
#include "player-info/monk-data-type.h"
#include "player-info/ninja-data-type.h"
#include "player-info/samurai-data-type.h"
#include "player-info/smith-data-type.h"
#include "player-info/sniper-data-type.h"
#include "player-info/spell-hex-data-type.h"
#include "player/attack-defense-types.h"
#include "player/player-realm.h"
#include "player/player-status-flags.h"
#include "player/special-defense-types.h"
#include "realm/realm-types.h"
#include "status/action-setter.h"
#include "system/creature-entity.h"
#include "system/deferred-update-requests.h"
#include "system/item-entity.h"
#include "util/bit-flags-calculator.h"

CreatureClass::CreatureClass(CreatureEntity &creature)
    : creature(creature)
{
}

CreatureClass::CreatureClass(const CreatureEntity &creature)
    : creature(const_cast<CreatureEntity &>(creature))
{
}

bool CreatureClass::equals(PlayerClassType type) const
{
    if (!this->creature.is_player()) {
        return false;
    }
    return creature.pclass == type;
}

/*!
 * @brief プレイヤーの職業により得られる特性フラグを返す
 */
TrFlags CreatureClass::tr_flags() const
{
    if (!this->creature.is_player()) {
        return TrFlags();
    }

    TrFlags flags;
    const auto plev = creature.get_level();

    switch (creature.pclass) {
    case PlayerClassType::WARRIOR: {
        if (plev > 29) {
            flags.set(TR_RES_FEAR);
        }
        if (plev > 44) {
            flags.set(TR_REGEN);
        }

        break;
    }
    case PlayerClassType::SAMURAI: {
        if (plev > 29) {
            flags.set(TR_RES_FEAR);
        }

        break;
    }
    case PlayerClassType::PALADIN: {
        if (plev > 39) {
            flags.set(TR_RES_FEAR);
        }

        break;
    }
    case PlayerClassType::CHAOS_WARRIOR: {
        if (plev > 29) {
            flags.set(TR_RES_CHAOS);
        }
        if (plev > 39) {
            flags.set(TR_RES_FEAR);
        }

        break;
    }
    case PlayerClassType::MONK:
    case PlayerClassType::FORCETRAINER: {
        if ((plev > 9) && !heavy_armor(this->creature)) {
            flags.set(TR_SPEED);
        }
        if ((plev > 24) && !heavy_armor(this->creature)) {
            flags.set(TR_FREE_ACT);
        }

        break;
    }
    case PlayerClassType::NINJA: {
        if (heavy_armor(this->creature)) {
            flags.set(TR_SPEED);
        } else {
            if (this->has_ninja_speed()) {
                flags.set(TR_SPEED);
            }

            if (plev > 24 && !creature.is_icky_wield(0) && !creature.is_icky_wield(1)) {
                flags.set(TR_FREE_ACT);
            }
        }

        flags.set(TR_SLOW_DIGEST);
        flags.set(TR_RES_FEAR);
        if (plev > 19) {
            flags.set(TR_RES_POIS);
        }
        if (plev > 24) {
            flags.set(TR_SUST_DEX);
        }
        if (plev > 29) {
            flags.set(TR_SEE_INVIS);
        }

        break;
    }
    case PlayerClassType::MINDCRAFTER: {
        if (plev > 9) {
            flags.set(TR_RES_FEAR);
        }
        if (plev > 19) {
            flags.set(TR_SUST_WIS);
        }
        if (plev > 29) {
            flags.set(TR_RES_CONF);
        }
        if (plev > 39) {
            flags.set(TR_TELEPATHY);
        }

        break;
    }
    case PlayerClassType::BARD: {
        flags.set(TR_RES_SOUND);
        break;
    }
    case PlayerClassType::BERSERKER: {
        flags.set(TR_SUST_STR);
        flags.set(TR_SUST_DEX);
        flags.set(TR_SUST_CON);
        flags.set(TR_REGEN);
        flags.set(TR_FREE_ACT);
        flags.set(TR_SPEED);
        if (plev > 39) {
            flags.set(TR_REFLECT);
        }

        break;
    }
    case PlayerClassType::MIRROR_MASTER: {
        if (plev > 39) {
            flags.set(TR_REFLECT);
        }

        break;
    }
    case PlayerClassType::ELEMENTALIST:
        if (has_element_resist(creature, ElementRealmType::FIRE, 1)) {
            flags.set(TR_RES_FIRE);
        }
        if (has_element_resist(creature, ElementRealmType::FIRE, 30)) {
            flags.set(TR_IM_FIRE);
        }
        if (has_element_resist(creature, ElementRealmType::ICE, 1)) {
            flags.set(TR_RES_COLD);
        }
        if (has_element_resist(creature, ElementRealmType::ICE, 30)) {
            flags.set(TR_IM_COLD);
        }
        if (has_element_resist(creature, ElementRealmType::SKY, 1)) {
            flags.set(TR_RES_ELEC);
        }
        if (has_element_resist(creature, ElementRealmType::SKY, 30)) {
            flags.set(TR_IM_ELEC);
        }
        if (has_element_resist(creature, ElementRealmType::SEA, 1)) {
            flags.set(TR_RES_ACID);
        }
        if (has_element_resist(creature, ElementRealmType::SEA, 30)) {
            flags.set(TR_IM_ACID);
        }
        if (has_element_resist(creature, ElementRealmType::DARKNESS, 1)) {
            flags.set(TR_RES_DARK);
        }
        if (has_element_resist(creature, ElementRealmType::DARKNESS, 30)) {
            flags.set(TR_RES_NETHER);
        }
        if (has_element_resist(creature, ElementRealmType::CHAOS, 1)) {
            flags.set(TR_RES_CONF);
        }
        if (has_element_resist(creature, ElementRealmType::CHAOS, 30)) {
            flags.set(TR_RES_CHAOS);
        }
        if (has_element_resist(creature, ElementRealmType::EARTH, 1)) {
            flags.set(TR_RES_SHARDS);
        }
        if (has_element_resist(creature, ElementRealmType::EARTH, 30)) {
            flags.set(TR_REFLECT);
        }
        if (has_element_resist(creature, ElementRealmType::DEATH, 1)) {
            flags.set(TR_RES_POIS);
        }
        if (has_element_resist(creature, ElementRealmType::DEATH, 30)) {
            flags.set(TR_RES_DISEN);
        }
        break;
    default:
        break;
    }

    return flags;
}

TrFlags CreatureClass::stance_tr_flags() const
{
    if (!this->creature.is_player()) {
        return TrFlags();
    }

    TrFlags flags;

    switch (this->get_samurai_stance()) {
    case SamuraiStanceType::FUUJIN:
        if (!creature.is_blind()) {
            flags.set(TR_REFLECT);
        }
        break;
    case SamuraiStanceType::MUSOU:
        flags.set({ TR_RES_ACID, TR_RES_ELEC, TR_RES_FIRE, TR_RES_COLD, TR_RES_POIS });
        flags.set({ TR_REFLECT, TR_RES_FEAR, TR_RES_LITE, TR_RES_DARK, TR_RES_BLIND, TR_RES_CONF,
            TR_RES_SOUND, TR_RES_SHARDS, TR_RES_NETHER, TR_RES_NEXUS, TR_RES_CHAOS, TR_RES_DISEN,
            TR_RES_WATER, TR_RES_TIME, TR_RES_CURSE });
        flags.set({ TR_HOLD_EXP, TR_FREE_ACT, TR_LEVITATION, TR_LITE_1, TR_SEE_INVIS, TR_TELEPATHY, TR_SLOW_DIGEST, TR_REGEN });
        flags.set({ TR_SH_FIRE, TR_SH_ELEC, TR_SH_COLD });
        flags.set({ TR_SUST_STR, TR_SUST_INT, TR_SUST_WIS, TR_SUST_DEX, TR_SUST_CON, TR_SUST_CHR });
        break;
    case SamuraiStanceType::KOUKIJIN:
        flags.set({ TR_VUL_ACID, TR_VUL_ELEC, TR_VUL_FIRE, TR_VUL_COLD });
        break;
    default:
        break;
    }

    switch (this->get_monk_stance()) {
    case MonkStanceType::GENBU:
        flags.set(TR_REFLECT);
        break;
    case MonkStanceType::SUZAKU:
        flags.set(TR_LEVITATION);
        break;
    case MonkStanceType::SEIRYU:
        flags.set({ TR_RES_ACID, TR_RES_ELEC, TR_RES_FIRE, TR_RES_COLD, TR_RES_POIS });
        flags.set({ TR_SH_FIRE, TR_SH_ELEC, TR_SH_COLD });
        flags.set(TR_LEVITATION);
        break;
    default:
        break;
    }

    return flags;
}

bool CreatureClass::has_stun_immunity() const
{
    if (!this->creature.is_player()) {
        return false;
    }
    return this->equals(PlayerClassType::BERSERKER) && (creature.get_level() > 34);
}

bool CreatureClass::has_poison_resistance() const
{
    if (!this->creature.is_player()) {
        return false;
    }
    return this->equals(PlayerClassType::NINJA) && (creature.get_level() > 44);
}

/*!
 * @brief 加速ボーナスのある種族かを返す
 * @return 加速ボーナスのある種族か否か
 * @details
 * 種族と職業の両方で特性による加速が得られる場合、重複して加速することはない.
 * 代りに経験値補正が軽くなる.
 */
bool CreatureClass::has_additional_speed() const
{
    auto has_additional_speed = this->equals(PlayerClassType::MONK);
    has_additional_speed |= this->equals(PlayerClassType::FORCETRAINER);
    has_additional_speed |= this->equals(PlayerClassType::NINJA);
    return has_additional_speed;
}

bool CreatureClass::is_soldier() const
{
    auto is_soldier = this->equals(PlayerClassType::WARRIOR);
    is_soldier |= this->equals(PlayerClassType::ARCHER);
    is_soldier |= this->equals(PlayerClassType::CAVALRY);
    is_soldier |= this->equals(PlayerClassType::BERSERKER);
    is_soldier |= this->equals(PlayerClassType::SMITH);
    return is_soldier;
}

bool CreatureClass::is_wizard() const
{
    auto is_wizard = this->equals(PlayerClassType::MAGE);
    is_wizard |= this->equals(PlayerClassType::HIGH_MAGE);
    is_wizard |= this->equals(PlayerClassType::SORCERER);
    is_wizard |= this->equals(PlayerClassType::MAGIC_EATER);
    is_wizard |= this->equals(PlayerClassType::BLUE_MAGE);
    is_wizard |= this->equals(PlayerClassType::ELEMENTALIST);
    return is_wizard;
}

bool CreatureClass::is_tamer() const
{
    auto is_tamer = this->equals(PlayerClassType::BEASTMASTER);
    is_tamer |= this->equals(PlayerClassType::CAVALRY);
    return is_tamer;
}

bool CreatureClass::can_browse() const
{
    auto can_browse = this->equals(PlayerClassType::MINDCRAFTER);
    can_browse |= this->equals(PlayerClassType::BERSERKER);
    can_browse |= this->equals(PlayerClassType::NINJA);
    can_browse |= this->equals(PlayerClassType::MIRROR_MASTER);
    can_browse |= this->equals(PlayerClassType::DANCER);
    return can_browse;
}

bool CreatureClass::has_listed_magics() const
{
    auto has_listed_magics = this->can_browse();
    has_listed_magics |= this->equals(PlayerClassType::FORCETRAINER);
    has_listed_magics |= this->equals(PlayerClassType::ELEMENTALIST);
    return has_listed_magics;
}

/*!
 * @brief プレイ日記のタイトルが「最高の肉体を求めて」になり得るクラスを判定する
 * @return 該当のクラスか否か
 */
bool CreatureClass::is_tough() const
{
    auto is_tough = this->equals(PlayerClassType::WARRIOR);
    is_tough |= this->equals(PlayerClassType::MONK);
    is_tough |= this->equals(PlayerClassType::SAMURAI);
    is_tough |= this->equals(PlayerClassType::BERSERKER);
    return is_tough;
}

bool CreatureClass::is_martial_arts_pro() const
{
    auto is_martial_arts_pro = this->equals(PlayerClassType::MONK);
    is_martial_arts_pro |= this->equals(PlayerClassType::FORCETRAINER);
    return is_martial_arts_pro;
}

/*!
 * @brief クリーチャー (プレイヤー) の職業が、領域を選ばずに魔法の全領域を使う職業かどうか
 * @return 全領域を使う職業なら true (プレイヤーでなければ false)
 */
bool CreatureClass::is_every_magic() const
{
    return this->creature.is_player() && is_every_magic(this->creature.pclass);
}

/*!
 * @brief 領域を選ばずに魔法の全領域を使う職業かどうか
 * @param pclass 職業
 * @return ソーサラーか赤魔道師なら true
 * @details 職業魔法の定義の読み込み (MagicReader::check_realm_choices) とスポイラーも、この関数を見て
 * 全領域を使う職業を決める。
 */
bool CreatureClass::is_every_magic(PlayerClassType pclass)
{
    return (pclass == PlayerClassType::SORCERER) || (pclass == PlayerClassType::RED_MAGE);
}

/*!
 * @brief 「覚えた呪文の数」という概念を持つクラスかをチェックする.
 * @return 呪文の数を持つか否か
 */
bool CreatureClass::has_number_of_spells_learned() const
{
    auto has_number_of_spells_learned = this->equals(PlayerClassType::MAGE);
    has_number_of_spells_learned |= this->equals(PlayerClassType::PRIEST);
    has_number_of_spells_learned |= this->equals(PlayerClassType::ROGUE);
    has_number_of_spells_learned |= this->equals(PlayerClassType::RANGER);
    has_number_of_spells_learned |= this->equals(PlayerClassType::PALADIN);
    has_number_of_spells_learned |= this->equals(PlayerClassType::WARRIOR_MAGE);
    has_number_of_spells_learned |= this->equals(PlayerClassType::CHAOS_WARRIOR);
    has_number_of_spells_learned |= this->equals(PlayerClassType::MONK);
    has_number_of_spells_learned |= this->equals(PlayerClassType::HIGH_MAGE);
    has_number_of_spells_learned |= this->equals(PlayerClassType::TOURIST);
    has_number_of_spells_learned |= this->equals(PlayerClassType::BEASTMASTER);
    has_number_of_spells_learned |= this->equals(PlayerClassType::BARD);
    has_number_of_spells_learned |= this->equals(PlayerClassType::FORCETRAINER);
    return has_number_of_spells_learned;
}

bool CreatureClass::lose_balance()
{
    if (!this->creature.is_player()) {
        return false;
    }
    if (creature.pclass != PlayerClassType::SAMURAI) {
        return false;
    }

    if (this->samurai_stance_is(SamuraiStanceType::NONE)) {
        return false;
    }

    this->set_samurai_stance(SamuraiStanceType::NONE);
    auto &dur = DeferredUpdateRequests::get_instance();
    static constexpr auto flags_srf = {
        StatusRecalculatingFlag::BONUS,
        StatusRecalculatingFlag::MONSTER_STATUSES,
    };
    dur.set_flags(flags_srf);
    static constexpr auto flags_mwrf = {
        MainWindowRedrawingFlag::ACTION,
        MainWindowRedrawingFlag::TIMED_EFFECT,
    };
    dur.set_flags(flags_mwrf);
    creature.set_action(ACTION_NONE);
    return true;
}

SamuraiStanceType CreatureClass::get_samurai_stance() const
{
    auto samurai_data = this->get_specific_data<samurai_data_type>();
    if (!samurai_data) {
        return SamuraiStanceType::NONE;
    }

    return samurai_data->stance;
}

bool CreatureClass::samurai_stance_is(SamuraiStanceType stance) const
{
    return this->get_samurai_stance() == stance;
}

/**
 * @brief 剣術家の型を崩す
 *
 * @param stance_list 崩す型を指定する。取っている型が指定された型に含まれない場合は崩さない。
 * @details 型は能力値や攻撃回数などに影響する。型を崩した後の処理 (直後の攻撃やアイテムの使用など) が
 * 型を崩した後の値を使えるよう、崩したときはその場で再計算する。
 */
void CreatureClass::break_samurai_stance(std::initializer_list<SamuraiStanceType> stance_list)
{
    auto samurai_data = this->get_specific_data<samurai_data_type>();
    if (!samurai_data) {
        return;
    }

    for (auto stance : stance_list) {
        if (samurai_data->stance == stance) {
            set_action(this->creature, ACTION_NONE);
            samurai_data->stance = SamuraiStanceType::NONE;
            handle_stuff(this->creature);
            break;
        }
    }
}

void CreatureClass::set_samurai_stance(SamuraiStanceType stance) const
{
    auto samurai_data = this->get_specific_data<samurai_data_type>();
    if (!samurai_data) {
        return;
    }

    samurai_data->stance = stance;
}

MonkStanceType CreatureClass::get_monk_stance() const
{
    auto monk_data = this->get_specific_data<monk_data_type>();
    if (!monk_data) {
        return MonkStanceType::NONE;
    }

    return monk_data->stance;
}

bool CreatureClass::monk_stance_is(MonkStanceType stance) const
{
    return this->get_monk_stance() == stance;
}

void CreatureClass::set_monk_stance(MonkStanceType stance) const
{
    auto monk_data = this->get_specific_data<monk_data_type>();
    if (!monk_data) {
        return;
    }

    monk_data->stance = stance;
}

/**
 * @brief プレイヤーの職業にで使用する職業固有データ領域を初期化する
 * @details 事前条件: PlayerType の職業や領域が決定済みであること
 */
void CreatureClass::init_specific_data()
{
    if (!this->creature.is_player()) {
        return;
    }

    switch (creature.pclass) {
    case PlayerClassType::SMITH:
        creature.class_specific_data = std::make_shared<smith_data_type>();
        break;
    case PlayerClassType::FORCETRAINER:
        creature.class_specific_data = std::make_shared<force_trainer_data_type>();
        break;
    case PlayerClassType::BLUE_MAGE:
        creature.class_specific_data = std::make_shared<bluemage_data_type>();
        break;
    case PlayerClassType::MAGIC_EATER:
        creature.class_specific_data = std::make_shared<MagicEaterDataList>();
        break;
    case PlayerClassType::BARD:
        creature.class_specific_data = std::make_shared<bard_data_type>();
        break;
    case PlayerClassType::IMITATOR:
        creature.class_specific_data = std::make_shared<mane_data_type>();
        break;
    case PlayerClassType::SNIPER:
        creature.class_specific_data = std::make_shared<SniperData>();
        break;
    case PlayerClassType::SAMURAI:
        creature.class_specific_data = std::make_shared<samurai_data_type>();
        break;
    case PlayerClassType::MONK:
        creature.class_specific_data = std::make_shared<monk_data_type>();
        break;
    case PlayerClassType::NINJA:
        creature.class_specific_data = std::make_shared<ninja_data_type>();
        break;
    case PlayerClassType::DANCER:
        creature.class_specific_data = std::make_shared<dancer_data_type>();
        break;
    case PlayerClassType::HIGH_MAGE:
        if (PlayerRealm(creature).is_realm_hex()) {
            creature.class_specific_data = std::make_shared<spell_hex_data_type>();
        } else {
            creature.class_specific_data = no_class_specific_data();
        }
        break;
    default:
        creature.class_specific_data = no_class_specific_data();
        break;
    }
}

/*!
 * @brief モンスターに付与されたプレイヤー職業に応じて class_specific_data を初期化する (提案C7)
 * @details C1 で pclass を付与されたモンスターのうち、モンスター運用に意味のある
 *          クラス (青魔=学習呪文 / 侍・僧=構え / 忍者=潜伏) のみ variant を初期化する。
 *          鍛冶・魔道具等のプレイヤーインベントリ/UI 前提のクラスは対象外
 *          (no_class_specific_data のまま)。現状は groundwork で、モンスター側での
 *          実効果反映は将来の提案で段階導入する。プレイヤー経路には影響しない。
 */
void CreatureClass::init_monster_specific_data()
{
    if (this->creature.is_player()) {
        return;
    }

    switch (this->creature.get_pclass()) {
    case PlayerClassType::BLUE_MAGE:
        this->creature.class_specific_data = std::make_shared<bluemage_data_type>();
        break;
    case PlayerClassType::SAMURAI:
        this->creature.class_specific_data = std::make_shared<samurai_data_type>();
        break;
    case PlayerClassType::MONK:
        this->creature.class_specific_data = std::make_shared<monk_data_type>();
        break;
    case PlayerClassType::NINJA:
        this->creature.class_specific_data = std::make_shared<ninja_data_type>();
        break;
    default:
        // 他クラスはモンスター運用に意味が薄いため no_class_specific_data のまま
        break;
    }
}

bool CreatureClass::has_ninja_speed() const
{
    if (!this->creature.is_player()) {
        return false;
    }

    auto has_ninja_speed_main = !creature.inventory[INVEN_MAIN_HAND]->is_valid();
    has_ninja_speed_main |= can_attack_with_main_hand(creature);
    auto has_ninja_speed_sub = !creature.inventory[INVEN_SUB_HAND]->is_valid();
    has_ninja_speed_sub |= can_attack_with_sub_hand(creature);
    return has_ninja_speed_main && has_ninja_speed_sub;
}

/*!
 * @brief 日記のサブタイトルの候補一覧を取得する
 *
 * 候補一覧の先頭は「最高の肉体を求めて」、末尾は「最高の頭脳を求めて」で
 * あるため、プレイヤーの職業に従い範囲を決定する。
 *
 * @return 候補一覧を参照するstd::spanオブジェクト
 */
std::span<const std::string> CreatureClass::get_subtitle_candidates() const
{
    const std::span candidates(diary_subtitles);
    const auto max = diary_subtitles.size();
    if (this->is_tough()) {
        return candidates.subspan(0, max - 1);
    }

    if (this->is_wizard()) {
        return candidates.subspan(1);
    }

    return candidates.subspan(1, max - 2);
}
