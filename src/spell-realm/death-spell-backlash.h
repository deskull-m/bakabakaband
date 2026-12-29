/*!
 * @file death-spell-backlash.h
 * @brief 暗黒の呪文に失敗したときの逆流の定義
 */

#pragma once

#include "util/dice.h"
#include <tl/optional.hpp>

class CreatureEntity;

//! 暗黒の呪文に失敗したときの逆流。巻が進むほど、受ける害の種類が増える
class DeathSpellBacklash {
public:
    DeathSpellBacklash(int book_index, int spell_id);

    bool can_blast_sanity() const;
    Dice get_damage_dice() const;
    bool causes_confusion() const;
    tl::optional<int> get_exp_loss_odds() const;
    int get_exp_loss() const;
    bool can_lower_constitution() const;
    void inflict(CreatureEntity &creature) const;

private:
    int book_index; //!< 魔法書の巻 (1 冊目が 0)
    int spell_id; //!< 領域の中の呪文の通し番号

    void inflict_bad_status(CreatureEntity &creature) const;
    void drain(CreatureEntity &creature) const;
};
