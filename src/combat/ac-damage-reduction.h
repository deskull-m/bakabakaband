/*!
 * @file ac-damage-reduction.h
 * @brief AC による打撃のダメージの軽減と、痛恨の一撃のダメージの計算
 */

#pragma once

#include <algorithm>

//! AC がこの値まではダメージの AC/250 を直線的に軽減する (最大で 6 割軽減)。
constexpr int AC_LINEAR_REDUCTION_THRESHOLD = 150;
//! 直線軽減の分母。AC_LINEAR_REDUCTION_THRESHOLD / この値 が最大軽減率。
constexpr int AC_LINEAR_REDUCTION_DENOMINATOR = 250;
//! AC が閾値を超えた領域での残存ダメージの分子。
//! 閾値で直線軽減と連続する値 = THRESHOLD * (DENOMINATOR - THRESHOLD) / DENOMINATOR。
constexpr int AC_HIGH_SURVIVING_NUMERATOR = AC_LINEAR_REDUCTION_THRESHOLD * (AC_LINEAR_REDUCTION_DENOMINATOR - AC_LINEAR_REDUCTION_THRESHOLD) / AC_LINEAR_REDUCTION_DENOMINATOR;

/*!
 * @brief AC による軽減を引いた打撃のダメージを返す
 * @param damage 軽減する前のダメージ
 * @param ac 打撃を受ける側の AC
 * @return 軽減した後のダメージ
 * @details
 * AC 150 まではダメージの AC/250 を軽減する (最大で 6 割軽減)。ここは従来どおりで、
 * 通常のゲームバランス帯 (AC 0〜150) の被ダメージは一切変わらない。
 *
 * AC 150 を超えると、残った 4 割ぶんを AC に反比例してさらに削る
 * (残存ダメージ = damage * 60 / ac)。AC 150 で damage*60/150 = damage*0.4 と
 * 直線軽減に連続し、AC が大きいほど 0 に漸近する。これにより、はぐれメタルの
 * ような極端な AC (10000 等) を持つクリーチャーは近接・射撃の物理ダメージを
 * ほぼ無効化し、毒針の固定ダメージや AC を無視する魔法でしか倒せなくなる。
 * 本来 AC 150 で頭打ちだったため AC 10000 でも 4 割が貫通していた挙動を改めたもの。
 *
 * AC が負ならダメージは増える (直線軽減側で負の AC をそのまま使う)。
 */
constexpr int reduce_damage_by_ac(int damage, int ac)
{
    if (ac <= AC_LINEAR_REDUCTION_THRESHOLD) {
        return damage - damage * ac / AC_LINEAR_REDUCTION_DENOMINATOR;
    }

    return damage * AC_HIGH_SURVIVING_NUMERATOR / ac;
}

/*!
 * @brief AC が閾値を超えた分だけ軽減したダメージを返す
 * @param damage 軽減する前のダメージ
 * @param ac 攻撃を受ける側の AC
 * @return 軽減した後のダメージ
 * @details 属性・特殊効果の打撃や射撃に使う。AC 150 までは軽減せず、超えた領域では AC に反比例して減る。
 */
constexpr int reduce_damage_by_high_ac(int damage, int ac)
{
    if (ac <= AC_LINEAR_REDUCTION_THRESHOLD) {
        return damage;
    }

    return damage * AC_LINEAR_REDUCTION_THRESHOLD / ac;
}

/*!
 * @brief モンスターの打撃が痛恨の一撃になったときのダメージを返す
 * @param damage 軽減する前のダメージ
 * @param ac 打撃を受ける側の AC
 * @return 痛恨の一撃のダメージ
 * @details AC で軽減したダメージの 2 倍。AC が高くても、軽減する前のダメージは下回らない。
 */
constexpr int calc_superhurt_damage(int damage, int ac)
{
    return std::max(damage, reduce_damage_by_ac(damage, ac) * 2);
}
