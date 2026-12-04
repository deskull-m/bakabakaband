#include "mspell/mspell-summon.h"
#include "alliance/alliance.h"
#include "core/disturbance.h"
#include "effect/attribute-types.h"
#include "effect/effect-characteristics.h"
#include "effect/effect-processor.h"
#include "game-option/birth-options.h"
#include "monster-floor/monster-summon.h"
#include "monster-floor/place-monster-types.h"
#include "monster/monster-describer.h"
#include "monster/monster-description-types.h"
#include "monster/monster-info.h"
#include "monster/monster-status.h"
#include "mspell/mspell-result.h"
#include "mspell/mspell-util.h"
#include "mspell/specified-summon.h"
#include "spell-kind/spells-launcher.h"
#include "spell/spells-summon.h"
#include "spell/summon-types.h"
#include "system/creature-entity.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/floor/floor-info.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "util/bit-flags-calculator.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include <fmt/format.h>
#include <string_view>

//! 盲目のときに、モンスターが召喚呪文を唱えたことを伝えるメッセージ
constexpr MSpellMessageFormat MUMBLES = _("{}が何かをつぶやいた。", "{} mumbles.");

/* summoning number */
constexpr int S_NUM_6 = 6;
constexpr int S_NUM_4 = 4;

//! 1 体を召喚する呪文で、盲目のプレイヤーに召喚されたことを伝えるメッセージ (S_ANGEL は 1 体だけ召喚できたときに使う)
constexpr std::string_view HEAR_SOMETHING_APPEAR = _("何かが間近に現れた音がする。", "You hear something appear nearby.");

//! 複数を召喚しようとする呪文で、盲目のプレイヤーに召喚されたことを伝えるメッセージ (1 体だけ召喚できたときも使う。S_ANGEL は 2 体以上召喚できたときに使う)
constexpr std::string_view HEAR_MANY_THINGS_APPEAR = _("多くのものが間近に現れた音がする。", "You hear many things appear nearby.");

/*!
 * @brief モンスターが召喚呪文を使った際にプレイヤーの連続行動を止める処理 /
 * @param creature クリーチャーへの参照
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @param known モンスターが近くにいる場合TRUE
 * @param see_either モンスターを視認可能な場合TRUE
 */
static void summon_disturb(CreatureEntity &creature, int target_type, bool known, bool see_either)
{
    bool mon_to_mon = target_type == MONSTER_TO_MONSTER;
    bool mon_to_player = target_type == MONSTER_TO_PLAYER;
    if (mon_to_player || (mon_to_mon && known && see_either)) {
        disturb(creature, true, true);
    }
}

/*!
 * @brief 特定条件のモンスター召喚のみPM_ALLOW_UNIQUEを許可する /
 * @param floor フロアへの参照
 * @param m_idx モンスターID
 * @return 召喚可能であればPM_ALLOW_UNIQUEを返す。
 */
static BIT_FLAGS monster_u_mode(const FloorType &floor, MONSTER_IDX m_idx)
{
    BIT_FLAGS u_mode = 0L;
    const auto &monster = floor.get_monster(m_idx);
    bool pet = monster.is_pet();
    if (!pet) {
        u_mode |= PM_ALLOW_UNIQUE;
    }
    return u_mode;
}

/*!
 * @brief 召喚でユニーク・モンスターを許すかを決める
 * @param floor フロアへの参照
 * @param m_idx 呪文を唱えるモンスターID
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @return 許すならPM_ALLOW_UNIQUE
 * @details プレイヤーが対象なら常に許し、モンスターが対象なら唱えたモンスターがペットでないときだけ許す。
 */
static BIT_FLAGS decide_unique_mode(const FloorType &floor, MONSTER_IDX m_idx, int target_type)
{
    if ((target_type == MONSTER_TO_PLAYER) || !floor.get_monster(m_idx).is_pet()) {
        return PM_ALLOW_UNIQUE;
    }

    return 0;
}

/*!
 * @brief 召喚呪文を唱えたメッセージを出し、プレイヤーの連続行動を止める
 * @param creature クリーチャーへの参照
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @param to_player プレイヤーが対象で盲目でないときのメッセージ
 * @param to_mons モンスターが対象で盲目でないときのメッセージ
 * @details 盲目のときは、対象にかかわらず何かをつぶやいたと伝える。
 */
static void announce_summon_spell(CreatureEntity &creature, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type, MSpellMessageFormat to_player, MSpellMessageFormat to_mons)
{
    const auto see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    const auto known = monster_near_player(creature, m_idx, t_idx);
    const mspell_cast_msg_blind msg(MUMBLES, to_player, to_mons);
    monspell_message(creature, m_idx, t_idx, msg, target_type);
    summon_disturb(creature, target_type, known, see_either);
}

/*!
 * @brief 召喚呪文を唱えたメッセージを出し、プレイヤーの連続行動を止める (プレイヤーとモンスターのどちらが対象でも同じメッセージ)
 * @param creature クリーチャーへの参照
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @param message 盲目でないときのメッセージ
 */
static void announce_summon_spell(CreatureEntity &creature, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type, MSpellMessageFormat message)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, message, message);
}

/*!
 * @brief 指定したレベルでモンスターを召喚する
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param rlev 召喚のレベル
 * @param m_idx 呪文を唱えるモンスターID
 * @param type 召喚するモンスターの種類
 * @param num 召喚を試みる回数
 * @param mode 召喚のモード
 * @return 召喚できたモンスターの数
 */
static int summon_monsters(CreatureEntity &creature, POSITION y, POSITION x, DEPTH rlev, MONSTER_IDX m_idx, summon_type type, int num, BIT_FLAGS mode)
{
    auto count = 0;
    for (auto k = 0; k < num; k++) {
        if (summon_specific(creature, y, x, rlev, type, mode, m_idx)) {
            count++;
        }
    }

    return count;
}

/*!
 * @brief 呪文を唱えたモンスターのレベルでモンスターを召喚する
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param type 召喚するモンスターの種類
 * @param num 召喚を試みる回数
 * @param mode 召喚のモード
 * @return 召喚できたモンスターの数
 */
static int summon_monsters(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, summon_type type, int num, BIT_FLAGS mode)
{
    const auto rlev = monster_level_idx(*creature.get_floor(), m_idx);
    return summon_monsters(creature, y, x, rlev, m_idx, type, num, mode);
}

/*!
 * @brief 召喚した後に、盲目のプレイヤーに召喚されたことを伝え、モンスター同士なら物音を立てる (近くにいるかを渡す版)
 * @param creature クリーチャーへの参照
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @param count 召喚できたモンスターの数
 * @param known 唱えたモンスターと対象のどちらかがプレイヤーの近くにいるか
 * @param blind_message プレイヤーが対象で盲目のときに伝えるメッセージ
 * @return 呪文の結果。プレイヤーが対象ならラーニング可。
 */
static MonsterSpellResult finish_summon_spell_with_nearness(CreatureEntity &creature, MONSTER_IDX t_idx, int target_type, int count, bool known, std::string_view blind_message)
{
    auto res = MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
    if (count == 0) {
        return res;
    }

    if (target_type == MONSTER_TO_PLAYER) {
        if (creature.is_blind()) {
            msg_print(blind_message);
        }

        return res;
    }

    if (known && !see_monster(creature, t_idx)) {
        creature.get_floor()->monster_noise = true;
    }

    return res;
}

/*!
 * @brief 召喚した後に、盲目のプレイヤーに召喚されたことを伝え、モンスター同士なら物音を立てる
 * @param creature クリーチャーへの参照
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @param count 召喚できたモンスターの数
 * @param blind_message プレイヤーが対象で盲目のときに伝えるメッセージ
 * @return 呪文の結果。プレイヤーが対象ならラーニング可。
 * @details 近くにいるかは、召喚した後に求める。
 */
static MonsterSpellResult finish_summon_spell(CreatureEntity &creature, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type, int count, std::string_view blind_message)
{
    const auto known = monster_near_player(creature, m_idx, t_idx);
    return finish_summon_spell_with_nearness(creature, t_idx, target_type, count, known, blind_message);
}

/*!
 * @brief 救援召喚の同アライアンス処理。同じアライアンスのモンスターを召喚する。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param rlev 呪法を唱えるモンスターのレベル
 * @param m_idx 呪文を唱えるモンスターID
 * @return 召喚したモンスターの数を返す。
 */
static MONSTER_NUMBER summon_Alliance(CreatureEntity &creature, POSITION y, POSITION x, int rlev, MONSTER_IDX m_idx)
{
    int count = 0;
    for (int k = 0; k < 4; k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_ALLIANCE, PM_ALLOW_GROUP, m_idx) ? 1 : 0;
    }

    return count;
}

static void decide_summon_kin_caster(
    CreatureEntity &creature, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type, std::string_view m_name, const bool known)
{
    auto &floor = *creature.get_floor();
    const auto &monster = floor.get_monster(m_idx);
    bool see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    bool mon_to_mon = target_type == MONSTER_TO_MONSTER;
    bool mon_to_player = target_type == MONSTER_TO_PLAYER;

    if (monster.get_r_idx() == MonraceId::SERPENT || monster.get_r_idx() == MonraceId::ZOMBI_SERPENT) {
        mspell_cast_msg_blind msg(MUMBLES,
            _("{}がダンジョンの主を召喚した。", "{} magically summons guardians of dungeons."),
            _("{}がダンジョンの主を召喚した。", "{} magically summons guardians of dungeons."));

        monspell_message(creature, m_idx, t_idx, msg, target_type);
        return;
    }

    summon_disturb(creature, target_type, known, see_either);

    if (creature.is_blind()) {
        if (mon_to_player) {
            msg_print(_("{}が何かをつぶやいた。", "{} mumbles."), str_upcase_first(m_name));
        }
    } else if (mon_to_player || (mon_to_mon && known && see_either)) {
#ifdef JP
        msg_print("{}が魔法で{}を召喚した。", m_name, monster.get_monrace().get_pronoun_of_summoned_kin());
#else
        const auto m_poss = monster_desc(creature, monster, MD_PRON_VISIBLE | MD_POSSESSIVE);
        msg_print("{} magically summons {} {}.", str_upcase_first(m_name), m_poss, monster.get_monrace().get_pronoun_of_summoned_kin());
#endif
    }

    if (mon_to_mon && known && !see_either) {
        floor.monster_noise = true;
    }
}

/*!
 * @brief RF6_S_KINの処理。救援召喚。使用するモンスターの種類により、実処理に分岐させる。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_KIN(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    const auto &monster = floor.get_monster(m_idx);
    DEPTH rlev = monster_level_idx(floor, m_idx);
    const auto m_name = monster_name(creature, m_idx);

    bool see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    bool known = monster_near_player(creature, m_idx, t_idx);

    summon_disturb(creature, target_type, known, see_either);

    decide_summon_kin_caster(creature, m_idx, t_idx, target_type, m_name, known);
    int count = 0;
    auto alliance_id = MonraceList::get_instance().get_monrace(monster.get_r_idx()).alliance_idx;

    if (alliance_id == AllianceType::NONE) {

        switch (monster.get_r_idx()) {
        case MonraceId::MENELDOR:
        case MonraceId::GWAIHIR:
        case MonraceId::THORONDOR:
            count += summon_EAGLE(creature, y, x, rlev, m_idx);
            break;
        case MonraceId::BULLGATES:
            count += summon_EDGE(creature, y, x, rlev, m_idx);
            break;
        case MonraceId::SERPENT:
        case MonraceId::ZOMBI_SERPENT:
            count += summon_guardian(creature, y, x, rlev, m_idx, t_idx, target_type);
            break;
        case MonraceId::TIAMAT:
            count += summon_HIGHEST_DRAGON(creature, y, x, m_idx);
            break;
        case MonraceId::CALDARM:
            count += summon_LOCKE_CLONE(creature, y, x, m_idx);
            break;
        case MonraceId::LOUSY:
            count += summon_LOUSE(creature, y, x, rlev, m_idx);
            break;
        case MonraceId::VAIF:
            count += summon_MOAI(creature, y, x, rlev, m_idx);
            break;
        case MonraceId::DESLAYER_SENIOR:
            count += summon_DEMON_SLAYER(creature, y, x, m_idx);
            break;
        case MonraceId::ALDUIN:
            count += summon_HIGHEST_DRAGON(creature, y, x, m_idx);
            break;
        case MonraceId::MIRAAK:
            count += summon_APOCRYPHA(creature, y, x, m_idx);
            break;
        case MonraceId::IMHOTEP:
            count += summon_PYRAMID(creature, y, x, rlev, m_idx);
            break;
        case MonraceId::JOBZ:
            count += summon_EYE_PHORN(creature, y, x, rlev, m_idx);
            break;
        case MonraceId::QUEEN_VESPOID:
            count += summon_VESPOID(creature, y, x, rlev, m_idx);
            break;
        case MonraceId::YENDOR_WIZARD_1:
            count += summon_YENDER_WIZARD(creature, y, x, m_idx);
            break;
        case MonraceId::LEE_QIEZI:
            msg_print(_("しかし、誰も来てくれなかった…。", "However, no one answered the call..."));
            break;
        case MonraceId::THUNDERS:
            count += summon_THUNDERS(creature, y, x, rlev, m_idx);
            break;
        case MonraceId::OOTSUKI:
            count += summon_PLASMA(creature, y, x, rlev, m_idx);
            break;
        case MonraceId::LAFFEY_II:
            count += summon_LAFFEY_II(creature, Pos2D(y, x), m_idx);
            break;
        case MonraceId::HUNGRY_OLD_MAN:
            count += summon_POLYGON(creature, y, x, m_idx);
            break;
        default:
            count += summon_monsters(creature, y, x, rlev, m_idx, SUMMON_KIN, S_NUM_4, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT);
            break;
        }
    } else {
        count += summon_Alliance(creature, y, x, rlev, m_idx);
    }

    return finish_summon_spell_with_nearness(creature, t_idx, target_type, count, known, HEAR_MANY_THINGS_APPEAR);
}

/*!
 * @brief RF6_S_CYBERの処理。サイバー・デーモン召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_CYBER(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}がサイバーデーモンを召喚した！", "{} magically summons Cyberdemons!"));

    const auto &monster = creature.get_floor()->get_monster(m_idx);
    const auto is_friendly_to_monster = monster.is_friendly() && (target_type == MONSTER_TO_MONSTER);
    const auto count = is_friendly_to_monster ? summon_monsters(creature, y, x, m_idx, SUMMON_CYBER, 1, PM_ALLOW_GROUP) : summon_cyber(creature, y, x, m_idx);

    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, _("重厚な足音が近くで聞こえる。", "You hear heavy steps nearby."));
}

/*!
 * @brief RF6_S_MONSTERの処理。モンスター一体召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_MONSTER(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法で仲間を召喚した！", "{} magically summons help!"));

    // モンスターが対象のときは、群れでの召喚を許さない
    auto mode = PM_ALLIANCE_LIMIT | decide_unique_mode(*creature.get_floor(), m_idx, target_type);
    if (target_type == MONSTER_TO_PLAYER) {
        mode |= PM_ALLOW_GROUP;
    }

    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_NONE, 1, mode);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, HEAR_SOMETHING_APPEAR);
}

/*!
 * @brief RF6_S_MONSTERSの処理。モンスター複数召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_MONSTERS(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法でモンスターを召喚した！", "{} magically summons monsters!"));
    const auto mode = PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT | decide_unique_mode(*creature.get_floor(), m_idx, target_type);
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_NONE, S_NUM_6, mode);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, HEAR_MANY_THINGS_APPEAR);
}

/*!
 * @brief RF6_S_ANTの処理。アリ召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_ANT(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法でアリを召喚した。", "{} magically summons ants."));
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_ANT, S_NUM_6, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, HEAR_MANY_THINGS_APPEAR);
}

/*!
 * @brief RF6_S_SPIDERの処理。クモ召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_SPIDER(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法でクモを召喚した。", "{} magically summons spiders."));
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_SPIDER, S_NUM_6, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, HEAR_MANY_THINGS_APPEAR);
}

/*!
 * @brief RF6_S_HOUNDの処理。ハウンド召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_HOUND(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法でハウンドを召喚した。", "{} magically summons hounds."));
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_HOUND, S_NUM_4, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, HEAR_MANY_THINGS_APPEAR);
}

/*!
 * @brief RF6_S_HYDRAの処理。ヒドラ召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_HYDRA(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法でヒドラを召喚した。", "{} magically summons hydras."));
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_HYDRA, S_NUM_4, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, HEAR_MANY_THINGS_APPEAR);
}

/*!
 * @brief RF6_S_FAIRYの処理。フェアリー召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_FAIRY(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    DEPTH rlev = monster_level_idx(floor, m_idx);
    bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    bool mon_to_player = (target_type == MONSTER_TO_PLAYER);
    bool see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    bool known = monster_near_player(creature, m_idx, t_idx);

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法でフェアリーを召喚した。", "%s^ magically summons fairies."), _("%s^が魔法でフェアリーを召喚した。", "%s^ magically summons fairies."));

    monspell_message(creature, m_idx, t_idx, msg, target_type);
    summon_disturb(creature, target_type, known, see_either);

    int count = 0;
    for (auto k = 0; k < S_NUM_4; k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_FAIRY, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT, m_idx) ? 1 : 0;
    }

    if (creature.is_blind() && count && mon_to_player) {
        msg_print(_("多くのものが間近に現れた音がする。", "You hear many things appear nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_APEの処理。類人猿召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_APE(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    DEPTH rlev = monster_level_idx(floor, m_idx);
    bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    bool mon_to_player = (target_type == MONSTER_TO_PLAYER);
    bool see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    bool known = monster_near_player(creature, m_idx, t_idx);

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法で類人猿を召喚した。", "%s^ magically summons apes."), _("%s^が魔法で類人猿を召喚した。", "%s^ magically summons apes."));

    monspell_message(creature, m_idx, t_idx, msg, target_type);
    summon_disturb(creature, target_type, known, see_either);

    int count = 0;
    for (auto k = 0; k < S_NUM_4; k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_APE, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT, m_idx) ? 1 : 0;
    }

    if (creature.is_blind() && count && mon_to_player) {
        msg_print(_("多くのものが間近に現れた音がする。", "You hear many things appear nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_BIRDの処理。鳥召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_BIRD(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    DEPTH rlev = monster_level_idx(floor, m_idx);
    bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    bool mon_to_player = (target_type == MONSTER_TO_PLAYER);
    bool see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    bool known = monster_near_player(creature, m_idx, t_idx);

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法で鳥を召喚した。", "%s^ magically summons birds."), _("%s^が魔法で鳥を召喚した。", "%s^ magically summons birds."));

    monspell_message(creature, m_idx, t_idx, msg, target_type);
    summon_disturb(creature, target_type, known, see_either);

    int count = 0;
    for (auto k = 0; k < S_NUM_4; k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_BIRD, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT, m_idx) ? 1 : 0;
    }

    if (creature.is_blind() && count && mon_to_player) {
        msg_print(_("多くのものが間近に現れた音がする。", "You hear many things appear nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_ANGELの処理。天使一体召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_ANGEL(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法で天使を召喚した！", "{} magically summons an angel!"));

    const auto &monrace = creature.get_floor()->get_monster(m_idx).get_monrace();
    auto num = 1;
    if (monrace.kind_flags.has(MonsterKindType::UNIQUE)) {
        num += monrace.level / 40;
    }

    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_ANGEL, num, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT);
    const auto blind_message = (count < 2) ? HEAR_SOMETHING_APPEAR : HEAR_MANY_THINGS_APPEAR;
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, blind_message);
}

/*!
 * @brief RF6_S_DEMONの処理。デーモン一体召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_DEMON(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}は魔法で混沌の宮廷から悪魔を召喚した！", "{} magically summons a demon from the Courts of Chaos!"));
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_DEMON, 1, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, HEAR_SOMETHING_APPEAR);
}

/*!
 * @brief RF6_S_UNDEADの処理。アンデッド一体召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_UNDEAD(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法でアンデッドの強敵を召喚した！", "{} magically summons an undead adversary!"),
        _("{}が魔法でアンデッドを召喚した。", "{} magically summons undead."));
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_UNDEAD, 1, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, HEAR_SOMETHING_APPEAR);
}

/*!
 * @brief RF6_S_DRAGONの処理。ドラゴン一体召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_DRAGON(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法でドラゴンを召喚した！", "{} magically summons a dragon!"));
    const auto mode = PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT | decide_unique_mode(*creature.get_floor(), m_idx, target_type);
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_DRAGON, 1, mode);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, HEAR_SOMETHING_APPEAR);
}

/*!
 * @brief RF6_S_HI_UNDEADの処理。強力なアンデッド召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_HI_UNDEAD(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    const auto &monster = floor.get_monster(m_idx);
    const auto see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    const auto known = monster_near_player(creature, m_idx, t_idx);
    summon_disturb(creature, target_type, known, see_either);

    auto count = 0;
    if (monster.can_ring_boss_call_nazgul() && (target_type == MONSTER_TO_PLAYER)) {
        count = summon_NAZGUL(creature, y, x, m_idx);
    } else {
        mspell_cast_msg_blind msg(MUMBLES,
            _("{}が魔法で強力なアンデッドを召喚した！", "{} magically summons greater undead!"),
            _("{}が魔法でアンデッドを召喚した。", "{} magically summons undead."));
        monspell_message(creature, m_idx, t_idx, msg, target_type);
        const auto mode = PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT | decide_unique_mode(floor, m_idx, target_type);
        count = summon_monsters(creature, y, x, m_idx, SUMMON_HI_UNDEAD, S_NUM_6, mode);
    }

    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, _("間近で何か多くのものが這い回る音が聞こえる。", "You hear many creepy things appear nearby."));
}

/*!
 * @brief RF6_S_HI_DRAGONの処理。古代ドラゴン召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_HI_DRAGON(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法で古代ドラゴンを召喚した！", "{} magically summons ancient dragons!"));
    const auto mode = PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT | decide_unique_mode(*creature.get_floor(), m_idx, target_type);
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_HI_DRAGON, S_NUM_4, mode);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, _("多くの力強いものが間近に現れた音が聞こえる。", "You hear many powerful things appear nearby."));
}

/*!
 * @brief RF6_S_AMBERITESの処理。アンバーの王族召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_AMBERITES(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}がアンバーの王族を召喚した！", "{} magically summons Lords of Amber!"));
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_AMBERITES, S_NUM_4, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT | PM_ALLOW_UNIQUE);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, _("何者かが次元を超えて現れた気配がした。", "You feel shadow shifting by immortal beings."));
}

/*!
 * @brief RF6_S_CHOASIANSの処理。混沌の王族召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_CHOASIANS(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    DEPTH rlev = monster_level_idx(floor, m_idx);
    bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    bool mon_to_player = (target_type == MONSTER_TO_PLAYER);
    bool see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    bool known = monster_near_player(creature, m_idx, t_idx);

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が混沌の王族を召喚した！", "%s^ magically summons Lords of Chaos!"),
        _("%s^が混沌の王族を召喚した！", "%s^ magically summons Lords of Chaos!"));

    monspell_message(creature, m_idx, t_idx, msg, target_type);
    summon_disturb(creature, target_type, known, see_either);

    int count = 0;
    for (auto k = 0; k < S_NUM_4; k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_CHOASIANS, (PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT | PM_ALLOW_UNIQUE), m_idx) ? 1 : 0;
    }

    if (creature.is_blind() && count && mon_to_player) {
        msg_print(_("混沌のざわめきが響いた。", "You feel chaotic entities materializing nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_UNIQUEの処理。ユニーク・モンスター召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_UNIQUE(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法で特別な強敵を召喚した！", "{} magically summons special opponents!"));

    // 1 回目の召喚の途中で唱えたモンスターが倒れても、2 回目も同じレベルで召喚する
    const auto rlev = monster_level_idx(*creature.get_floor(), m_idx);
    constexpr BIT_FLAGS mode = PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT | PM_ALLOW_UNIQUE;
    auto count = summon_monsters(creature, y, x, rlev, m_idx, SUMMON_UNIQUE, S_NUM_4, mode);
    const auto uniques_are_summoned = count > 0;

    // ユニーク・モンスターを召喚できなかった分は、唱えたモンスターの属性に応じたモンスターを召喚する
    const auto &monster = creature.get_floor()->get_monster(m_idx);
    summon_type non_unique_type = SUMMON_HI_UNDEAD;
    if ((monster.get_sub_align() & (SUB_ALIGN_GOOD | SUB_ALIGN_EVIL)) == (SUB_ALIGN_GOOD | SUB_ALIGN_EVIL)) {
        non_unique_type = SUMMON_NONE;
    } else if (monster.get_sub_align() & SUB_ALIGN_GOOD) {
        non_unique_type = SUMMON_ANGEL;
    }

    count += summon_monsters(creature, y, x, rlev, m_idx, non_unique_type, S_NUM_4 - count, mode);
    const auto blind_message = fmt::format(_("多くの{}が間近に現れた音が聞こえる。", "You hear many {} appear nearby."),
        uniques_are_summoned ? _("力強いもの", "powerful things") : _("もの", "things"));
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, blind_message);
}

/*!
 * @brief RF6_S_DEAD_UNIQUEの処理。撃破済みユニーク・モンスターをクローンとして召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_DEAD_UNIQUE(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    announce_summon_spell(creature, m_idx, t_idx, target_type, _("{}が魔法で特別な強敵を蘇らせた！", "{} magically animates special opponents!"));
    const auto count = summon_monsters(creature, y, x, m_idx, SUMMON_DEAD_UNIQUE, S_NUM_4, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT | PM_ALLOW_UNIQUE | PM_CLONE);
    return finish_summon_spell(creature, m_idx, t_idx, target_type, count, _("多くの力強いものが間近に蘇った音が聞こえる。", "You hear many powerful things animate nearby."));
}
/*!
 * @brief RF6_S_NASTYの処理。汚いモンスターの召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @return ダメージ量を返す。
 */
MonsterSpellResult spell_RF6_S_NASTY(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^がクッソ汚いモンスターを召喚した！", "%s^ summons nasty monsters!"),
        _("%s^がクッソ汚いモンスターを召喚した！", "%s^ summons nasty monsters!"));

    const bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    const bool mon_to_player = (target_type == MONSTER_TO_PLAYER);

    monspell_message(creature, m_idx, t_idx, msg, target_type);

    auto rlev = monster_level_idx(floor, m_idx);
    auto count = 0;
    for (auto k = 0; k < std::min(1, rlev / 20); k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_NASTY, (PM_ALLOW_GROUP)) ? 1 : 0;
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon && mon_to_player) {
        msg_print(_("クッソ汚いものが間近にひしめく音が聞こえる。", "You hear many nasty things crowding nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_GOLEMの処理。ゴーレム召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @return ダメージ量を返す。
 */
MonsterSpellResult spell_RF6_S_GOLEM(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法でゴーレムを召喚した！", "%s^ magically summons golems!"),
        _("%s^が魔法でゴーレムを召喚した！", "%s^ magically summons golems!"));

    const bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    const bool mon_to_player = (target_type == MONSTER_TO_PLAYER);

    monspell_message(creature, m_idx, t_idx, msg, target_type);

    auto rlev = monster_level_idx(floor, m_idx);
    auto count = 0;
    for (auto k = 0; k < std::min(1, rlev / 25); k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_GOLEM, (PM_ALLOW_GROUP)) ? 1 : 0;
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon && mon_to_player) {
        msg_print(_("ゴーレムが間近にひしめく音が聞こえる。", "You hear many golems crowding nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_CATSの処理。猫召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @return ダメージ量を返す。
 */
MonsterSpellResult spell_RF6_S_CATS(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法で猫を召喚した！", "%s^ magically summons cats!"),
        _("%s^が魔法で猫を召喚した！", "%s^ magically summons cats!"));

    const bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    const bool mon_to_player = (target_type == MONSTER_TO_PLAYER);

    monspell_message(creature, m_idx, t_idx, msg, target_type);

    auto rlev = monster_level_idx(floor, m_idx);
    auto count = 0;
    for (auto k = 0; k < std::max(1, rlev / 25); k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_CATS, (PM_ALLOW_GROUP)) ? 1 : 0;
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon && mon_to_player) {
        msg_print(_("猫が間近にたくさんいる音が聞こえる。", "You hear many cats crowding nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_PERVERTSの処理。変質者召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @return ダメージ量を返す。
 */
MonsterSpellResult spell_RF6_S_PERVERTS(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法で変質者を召喚した！", "%s^ magically summons perverts!"),
        _("%s^が魔法で変質者を召喚した！", "%s^ magically summons perverts!"));

    const bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    const bool mon_to_player = (target_type == MONSTER_TO_PLAYER);

    monspell_message(creature, m_idx, t_idx, msg, target_type);

    auto rlev = monster_level_idx(floor, m_idx);
    auto count = 0;
    for (auto k = 0; k < std::max(1, rlev / 25); k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_PERVERTS, (PM_ALLOW_GROUP)) ? 1 : 0;
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon && mon_to_player) {
        msg_print(_("変質者が間近にたくさんいる気配を感じる。", "You sense many perverts crowding nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_PUYOの処理。ぷよ召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @return ダメージ量を返す。
 */
MonsterSpellResult spell_RF6_S_PUYO(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法でぷよを召喚した！", "%s^ magically summons puyo!"),
        _("%s^が魔法でぷよを召喚した！", "%s^ magically summons puyo!"));

    const bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    const bool mon_to_player = (target_type == MONSTER_TO_PLAYER);

    monspell_message(creature, m_idx, t_idx, msg, target_type);

    auto rlev = monster_level_idx(floor, m_idx);
    auto count = 0;
    for (auto k = 0; k < std::max(1, rlev / 25); k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_PUYO, (PM_ALLOW_GROUP)) ? 1 : 0;
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon && mon_to_player) {
        msg_print(_("ぷよが間近にたくさんいる音が聞こえる。", "You hear many puyo crowding nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}
/*!
 * @brief RF6_S_HOMOの処理。ホモ召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @return ダメージ量を返す。
 */
MonsterSpellResult spell_RF6_S_HOMO(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法でホモを召喚した！", "%s^ magically summons Gays!"),
        _("%s^が魔法でホモを召喚した！", "%s^ magically summons Gays!"));

    const bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    const bool mon_to_player = (target_type == MONSTER_TO_PLAYER);

    monspell_message(creature, m_idx, t_idx, msg, target_type);

    auto rlev = monster_level_idx(floor, m_idx);
    auto count = 0;
    for (auto k = 0; k < S_NUM_4; k++) {
        if (mon_to_player) {
            count += summon_specific(creature, y, x, rlev, SUMMON_HOMO, (PM_ALLOW_GROUP | PM_ALLOW_UNIQUE | PM_ALLIANCE_LIMIT), m_idx) ? 1 : 0;
        }

        if (mon_to_mon) {
            count += summon_specific(creature, y, x, rlev, SUMMON_HOMO, PM_ALLIANCE_LIMIT | (monster_u_mode(floor, m_idx)), m_idx) ? 1 : 0;
        }
    }

    if (creature.is_blind() && count && mon_to_player) {
        msg_print(_("何かが間近に現れた音がする。", "You hear something appear nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}
/*!
 * @brief RF6_S_WALLの処理。壁一体召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_WALL(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    DEPTH rlev = monster_level_idx(floor, m_idx);
    bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    bool see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    bool known = monster_near_player(creature, m_idx, t_idx);

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法で壁を召喚した！", "%s^ magically summons walls!"),
        _("%sが魔法で壁を召喚した。", "%s^ magically summons walls."));

    monspell_message(creature, m_idx, t_idx, msg, target_type);
    summon_disturb(creature, target_type, known, see_either);

    int count = 0;
    for (int k = 0; k < 1; k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_WALL, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT, m_idx) ? 1 : 0;
    }

    const auto mon_to_player = (target_type == MONSTER_TO_PLAYER);
    if (creature.is_blind() && count && mon_to_player) {
        msg_print(_("何かが間近に現れた音がする。", "You hear something appear nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_INSECTの処理。昆虫召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 *
 * プレイヤーが対象ならラーニング可。
 */
MonsterSpellResult spell_RF6_S_INSECT(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    DEPTH rlev = monster_level_idx(floor, m_idx);
    bool mon_to_mon = (target_type == MONSTER_TO_MONSTER);
    bool see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    bool known = monster_near_player(creature, m_idx, t_idx);

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法で昆虫を召喚した！", "%s^ magically summons insects!"),
        _("%sが魔法で昆虫を召喚した。", "%s^ magically summons insects."));

    monspell_message(creature, m_idx, t_idx, msg, target_type);
    summon_disturb(creature, target_type, known, see_either);

    int count = 0;
    for (int k = 0; k < 1; k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_INSECT, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT, m_idx) ? 1 : 0;
    }

    const auto mon_to_player = (target_type == MONSTER_TO_PLAYER);
    if (creature.is_blind() && count && mon_to_player) {
        msg_print(_("何かが間近に現れた音がする。", "You hear something appear nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_ROBOTの処理。ロボット召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @return ダメージ量を返す。
 */
MonsterSpellResult spell_RF6_S_ROBOT(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    const auto rlev = monster_level_idx(floor, m_idx);
    const auto known = monster_near_player(creature, m_idx, t_idx);
    const auto see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    const auto mon_to_mon = (target_type == MONSTER_TO_MONSTER);

    mspell_cast_msg_blind msg(_("%s^が何かをつぶやいた。", "%s^ mumbles."),
        _("%s^が魔法でロボットを召喚した！", "%s^ magically summons robots!"),
        _("%s^が魔法でロボットを召喚した。", "%s^ magically summons robots."));

    monspell_message(creature, m_idx, t_idx, msg, target_type);
    summon_disturb(creature, target_type, known, see_either);

    auto count = 0;
    for (auto k = 0; k < std::max(1, rlev / 25); k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_ROBOT, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT, m_idx) ? 1 : 0;
    }

    const auto mon_to_player = (target_type == MONSTER_TO_PLAYER);
    if (creature.is_blind() && count && mon_to_player) {
        msg_print(_("何か機械的なものが間近に現れた音がする。", "You hear something mechanical appear nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}

/*!
 * @brief RF6_S_ELDRAZIの処理。エルドラージ召喚。 /
 * @param creature クリーチャーへの参照
 * @param y 対象の地点のy座標
 * @param x 対象の地点のx座標
 * @param m_idx 呪文を唱えるモンスターID
 * @param t_idx 呪文を受けるモンスターID。プレイヤーの場合はdummyで0とする。
 * @param target_type プレイヤーを対象とする場合MONSTER_TO_PLAYER、モンスターを対象とする場合MONSTER_TO_MONSTER
 * @return ダメージ量を返す。
 */
MonsterSpellResult spell_RF6_S_ELDRAZI(CreatureEntity &creature, POSITION y, POSITION x, MONSTER_IDX m_idx, MONSTER_IDX t_idx, int target_type)
{
    auto &floor = *creature.get_floor();
    auto rlev = monster_level_idx(floor, m_idx);
    const auto known = monster_near_player(creature, m_idx, t_idx);
    const auto see_either = see_monster(creature, m_idx) || see_monster(creature, t_idx);
    const auto mon_to_mon = (target_type == MONSTER_TO_MONSTER);

    mspell_cast_msg_blind msg(_("%sが何かをつぶやいた。", "%s^ mumbles."),
        _("%sが魔法でエルドラージを召喚した！", "%s^ magically summons Eldrazi!"),
        _("%sが魔法でエルドラージを召喚した。", "%s^ magically summons Eldrazi."));

    monspell_message(creature, m_idx, t_idx, msg, target_type);
    summon_disturb(creature, target_type, known, see_either);

    int count = 0;
    for (int k = 0; k < std::max(1, rlev / 30); k++) {
        count += summon_specific(creature, y, x, rlev, SUMMON_ELDRAZI, PM_ALLOW_GROUP | PM_ALLIANCE_LIMIT, m_idx) ? 1 : 0;
    }

    const auto mon_to_player = (target_type == MONSTER_TO_PLAYER);
    if (creature.is_blind() && count && mon_to_player) {
        msg_print(_("何かが間近に現れた音がする。", "You hear something appear nearby."));
    }

    if (monster_near_player(creature, m_idx, t_idx) && !see_monster(creature, t_idx) && count && mon_to_mon) {
        floor.monster_noise = true;
    }

    return MonsterSpellResult::make_learnable(target_type == MONSTER_TO_PLAYER);
}
