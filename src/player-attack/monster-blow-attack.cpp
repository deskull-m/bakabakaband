/*!
 * @brief モンスタープレイで素手のときに種族の打撃で攻撃する処理
 * @details モンスターとしてゲームを始めた場合 (player_birth_as_monster)、両手とも近接武器を持たないときは
 * プレイヤーの素手打撃の代わりに、その種族 (monrace) の打撃 (最大 MAX_NUM_BLOWS 回) で攻撃する。
 * 命中判定は敵モンスターの打撃と同じ check_hit_from_monster_to_monster()、効果も敵の打撃
 * (decide_monster_attack_effect()) と同じ属性で project() する。
 */

#include "player-attack/monster-blow-attack.h"
#include "combat/ac-damage-reduction.h"
#include "combat/attack-accuracy.h"
#include "effect/attribute-types.h"
#include "effect/effect-characteristics.h"
#include "effect/effect-processor.h"
#include "hpmp/hp-mp-processor.h"
#include "inventory/inventory-slot-types.h"
#include "lore/combat-types-setter.h"
#include "lore/lore-output-factory.h"
#include "lore/lore-util.h"
#include "main/sound-definitions-table.h"
#include "main/sound-of-music.h"
#include "melee/melee-switcher.h"
#include "melee/melee-util.h"
#include "monster-attack/monster-attack-effect.h"
#include "monster-attack/monster-attack-table.h"
#include "monster/monster-describer.h"
#include "monster/monster-status-setter.h"
#include "player-info/equipment-info.h"
#include "player/player-damage.h"
#include "system/creature-entity.h"
#include "system/floor/floor-info.h"
#include "system/grid-type-definition.h"
#include "system/monrace/monrace-definition.h"
#include "util/string-processor.h"
#include "view/display-messages.h"
#include "view/view-event.h"
#include <algorithm>
#include <fmt/format.h>

namespace {
/*!
 * @brief その打撃をプレイヤーが使えるか
 * @details 爆発 (EXPLODE) は自爆なので使わない。効果の無い打撃 (NONE / DR_MANA) はダメージを与えないので使わない。
 */
bool is_usable_blow(const MonsterBlow &blow)
{
    if ((blow.method == RaceBlowMethodType::NONE) || (blow.method == RaceBlowMethodType::EXPLODE)) {
        return false;
    }

    return (blow.effect != RaceBlowEffectType::NONE) && (blow.effect != RaceBlowEffectType::DR_MANA);
}

bool is_playing_as_monster(const CreatureEntity &creature)
{
    return creature.is_player() && (creature.get_r_idx() != MonraceId::PLAYER);
}

/*!
 * @brief 打撃の実効レベル
 * @details 敵モンスターの打撃は種族レベルに、生成時の基準 (種族レベルの半分) を超えて成長した分を加える
 * (get_melee_proficiency_bonus())。プレイヤーも同じ式で、プレイヤーレベルを成長分として扱う。
 */
int calc_blow_level(const CreatureEntity &creature)
{
    const auto &monrace = creature.get_monrace();
    const auto growth = std::max(0, creature.get_level() - monrace.level / 2);
    return std::max(1, monrace.level + growth);
}

std::string describe_blow_damage(const CreatureEntity &creature, const MonsterBlow &blow)
{
    const auto to_d = creature.get_dis_to_d(0);
    if (to_d == 0) {
        return blow.damage_dice.to_string();
    }

    return fmt::format("{}{:+d}", blow.damage_dice.to_string(), to_d);
}

/*!
 * @brief 打撃の効果を決める (敵モンスターの打撃 decide_monster_attack_effect() と同じ対応)
 */
void decide_blow_effect(mam_type &mam)
{
    switch (mam.effect) {
    case RaceBlowEffectType::SUPERHURT:
        if ((randint1(mam.rlev * 2 + 250) > (mam.ac + 200)) || one_in_(13)) {
            const auto reduced = reduce_damage_by_ac(mam.damage, mam.ac);
            mam.damage = std::max(mam.damage, reduced * 2);
            break;
        }

        [[fallthrough]];
    case RaceBlowEffectType::HURT:
    case RaceBlowEffectType::SHATTER:
        mam.damage = reduce_damage_by_ac(mam.damage, mam.ac);
        break;
    case RaceBlowEffectType::POISON:
    case RaceBlowEffectType::DISEASE:
        mam.pt = AttributeType::POIS;
        break;
    case RaceBlowEffectType::UN_BONUS:
    case RaceBlowEffectType::UN_POWER:
        mam.pt = AttributeType::DISENCHANT;
        break;
    case RaceBlowEffectType::ACID:
        mam.pt = AttributeType::ACID;
        break;
    case RaceBlowEffectType::ELEC:
        mam.pt = AttributeType::ELEC;
        break;
    case RaceBlowEffectType::FIRE:
        mam.pt = AttributeType::FIRE;
        break;
    case RaceBlowEffectType::COLD:
        mam.pt = AttributeType::COLD;
        break;
    case RaceBlowEffectType::CONFUSE:
        mam.pt = AttributeType::CONFUSION;
        break;
    case RaceBlowEffectType::TERRIFY:
        mam.attribute = BlowEffectType::FEAR;
        break;
    case RaceBlowEffectType::PARALYZE:
        mam.attribute = BlowEffectType::SLEEP;
        break;
    case RaceBlowEffectType::EXP_10:
    case RaceBlowEffectType::EXP_20:
    case RaceBlowEffectType::EXP_40:
    case RaceBlowEffectType::EXP_80:
        mam.pt = AttributeType::NETHER;
        break;
    case RaceBlowEffectType::TIME:
        mam.pt = AttributeType::TIME;
        break;
    case RaceBlowEffectType::DR_LIFE:
        mam.pt = AttributeType::HYPODYNAMIA;
        mam.attribute = BlowEffectType::HEAL;
        break;
    case RaceBlowEffectType::INERTIA:
        mam.pt = AttributeType::INERTIAL;
        break;
    case RaceBlowEffectType::STUN:
        mam.pt = AttributeType::SOUND;
        break;
    case RaceBlowEffectType::HUNGRY:
        mam.pt = AttributeType::HUNGRY;
        break;
    case RaceBlowEffectType::CHAOS:
        // 敵の打撃と同じく 3/5 で生命力吸収、残りは混乱。対象の変身は行わない。
        if (randint1(5) < 3) {
            mam.pt = AttributeType::HYPODYNAMIA;
            mam.attribute = BlowEffectType::HEAL;
        } else {
            mam.pt = AttributeType::CONFUSION;
        }
        break;
    case RaceBlowEffectType::FLAVOR:
        mam.pt = AttributeType::NONE;
        break;
    default:
        break;
    }
}
}

/*!
 * @brief 種族の打撃で攻撃するか
 * @details モンスタープレイで、両手とも近接武器を持たず、使える打撃が 1 つ以上あるとき
 */
bool can_use_monster_blows_as_player(CreatureEntity &creature)
{
    if (!is_playing_as_monster(creature)) {
        return false;
    }

    if (has_melee_weapon(creature, enum2i(INVEN_MAIN_HAND)) || has_melee_weapon(creature, enum2i(INVEN_SUB_HAND))) {
        return false;
    }

    const auto &blows = creature.get_monrace().blows;
    return std::any_of(blows.begin(), blows.end(), is_usable_blow);
}

/*!
 * @brief キャラクター画面 (ダンプ) に出す種族の打撃
 * @return 使える打撃 (最大 MAX_NUM_BLOWS 個)
 */
std::vector<MonsterBlowSummary> describe_monster_blows_as_player(CreatureEntity &creature)
{
    std::vector<MonsterBlowSummary> summaries;
    const auto &monrace = creature.get_monrace();
    std::string lore_text;
    const auto lore_output = LoreOutputFactory::create_text(lore_text);
    lore_type lore(creature.get_r_idx(), MONSTER_LORE_NONE, *lore_output);
    const auto blow_count = std::min(static_cast<int>(monrace.blows.size()), MAX_NUM_BLOWS);
    for (auto i = 0; i < blow_count; i++) {
        const auto &blow = monrace.blows[i];
        if (!is_usable_blow(blow)) {
            continue;
        }

        set_monster_blow_method(&lore, i);
        summaries.push_back({ lore.p ? lore.p : "", describe_blow_damage(creature, blow) });
    }

    return summaries;
}

/*!
 * @brief 種族の打撃で隣のモンスターを攻撃する
 * @param creature プレイヤーへの参照
 * @param y 攻撃対象の Y 座標
 * @param x 攻撃対象の X 座標
 * @param fear 攻撃対象が恐怖したか (project() 側で処理するので変更しない)
 * @param mdeath 攻撃対象が死んだか
 */
void exe_monster_blows_as_player(CreatureEntity &creature, POSITION y, POSITION x, bool *fear, bool *mdeath)
{
    (void)fear;
    auto &floor = *creature.get_floor();
    const auto &grid = floor.grid_array[y][x];
    const auto m_idx = grid.m_idx;
    auto &monster = floor.m_list[m_idx];
    const auto &monrace = creature.get_monrace();
    const auto rlev = calc_blow_level(creature);
    const auto blow_count = std::min(static_cast<int>(monrace.blows.size()), MAX_NUM_BLOWS);

    (void)set_monster_csleep(floor, m_idx, 0);
    for (auto i = 0; i < blow_count; i++) {
        const auto &blow = monrace.blows[i];
        if (!is_usable_blow(blow)) {
            continue;
        }

        if (creature.is_dead() || (grid.m_idx != m_idx) || !monster.is_valid()) {
            break;
        }

        creature.plus_incident_tree("ATTACK_EXE_COUNT", 1);
        const auto m_name = monster_desc(creature, monster, 0);
        const auto ac = static_cast<ARMOUR_CLASS>(monster.get_ac());
        const auto power = mbe_info[enum2i(blow.effect)].power + creature.get_to_h(0);
        const auto is_hit = check_hit_from_monster_to_monster(power, rlev, ac, creature.get_remaining_stun());
        notify_view_melee(creature, monster, is_hit, enum2i(blow.method));
        if (!is_hit) {
            sound(SoundKind::MISS);
            msg_print(_("ミス！ {}にかわされた。", "You miss {}."), m_name);
            continue;
        }

        mam_type mam{};
        mam.method = blow.method;
        mam.effect = blow.effect;
        mam.rlev = rlev;
        mam.ac = ac;
        mam.attribute = BlowEffectType::NONE;
        mam.pt = AttributeType::MONSTER_MELEE;
        mam.damage = std::max(0, blow.damage_dice.roll() + creature.get_to_d(0));
        describe_melee_method(&mam);

        sound(SoundKind::HIT);
#ifdef JP
        if (mam.act) {
            msg_print("あなたは{}", fmt::format(*mam.act, std::string_view(m_name)));
        }
#else
        std::string lore_text;
        const auto lore_output = LoreOutputFactory::create_text(lore_text);
        lore_type lore(creature.get_r_idx(), MONSTER_LORE_NONE, *lore_output);
        set_monster_blow_method(&lore, i);
        msg_print("You {} {}.", lore.p ? lore.p : "hit", m_name);
#endif

        const auto is_target_living = monster.has_living_flag();
        decide_blow_effect(mam);
        constexpr auto flags = PROJECT_KILL | PROJECT_STOP | PROJECT_AIMED;
        if (mam.pt != AttributeType::NONE) {
            project(creature, 0, 0, y, x, mam.damage, mam.pt, flags);
        }

        const auto is_alive = (grid.m_idx == m_idx) && monster.is_valid();
        switch (mam.attribute) {
        case BlowEffectType::FEAR:
            if (is_alive) {
                project(creature, 0, 0, y, x, mam.damage, AttributeType::TURN_ALL, flags);
            }
            break;
        case BlowEffectType::SLEEP:
            if (is_alive) {
                project(creature, 0, 0, y, x, monrace.level, AttributeType::OLD_SLEEP, flags);
            }
            break;
        case BlowEffectType::HEAL:
            if (is_target_living && (mam.damage > 2)) {
                hp_player(creature, Dice::roll(4, mam.damage / 6));
            }
            break;
        default:
            break;
        }

        if ((grid.m_idx != m_idx) || !monster.is_valid()) {
            *mdeath = true;
            break;
        }

        if (mam.touched) {
            touch_zap_player(monster, creature);
        }
    }
}
