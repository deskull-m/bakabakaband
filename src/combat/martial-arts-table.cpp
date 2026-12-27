#include "combat/martial-arts-table.h"

/*!
 * @brief マーシャルアーツの技を定義する
 * @param desc_fmt 打撃の説明の書式 ({} に対象の名前が入る)
 * @param min_lev 使える最低のレベル
 * @param success_chance 成功しやすさ
 * @param dice ダメージのダイス
 * @param special_effect 特殊効果のID
 * @details 打撃の説明の書式 (fmt::format_string) は既定のコンストラクタを持たないので、
 * 集成体のままだと既定のコンストラクタが暗黙に削除され MSVC の警告 C4623 になる。
 */
martial_arts::martial_arts(fmt::format_string<std::string_view> desc_fmt, PLAYER_LEVEL min_lev, int success_chance, const Dice &dice, int special_effect)
    : desc(desc_fmt)
    , min_level(min_lev)
    , chance(success_chance)
    , damage_dice(dice)
    , effect(special_effect)
{
}

/*!
 * @brief マーシャルアーツ打撃テーブル（伝統派）
 */
const martial_arts ma_blows[MAX_MA] = {
    { _("{}を殴った。", "You punch {}."), 1, 0, Dice(1, 5), 0 },
    { _("{}を蹴った。", "You kick {}."), 2, 0, Dice(1, 7), 0 },
    { _("{}に正拳突きをくらわした。", "You strike {}."), 3, 0, Dice(1, 9), 0 },
    { _("{}に膝蹴りをくらわした。", "You hit {} with your knee."), 5, 5, Dice(2, 4), MA_KNEE },
    { _("{}に肘打ちをくらわした。", "You hit {} with your elbow."), 7, 5, Dice(1, 12), 0 },
    { _("{}に体当りした。", "You butt {}."), 9, 10, Dice(2, 6), 0 },
    { _("{}を蹴った。", "You kick {}."), 11, 10, Dice(3, 6), MA_SLOW },
    { _("{}にアッパーをくらわした。", "You uppercut {}."), 13, 12, Dice(5, 5), 6 },
    { _("{}に二段蹴りをくらわした。", "You double-kick {}."), 16, 15, Dice(5, 6), 8 },
    { _("{}に猫爪撃をくらわした。", "You hit {} with a Cat's Claw."), 20, 20, Dice(5, 8), 0 },
    { _("{}に跳空脚をくらわした。", "You hit {} with a jump kick."), 24, 25, Dice(6, 8), 10 },
    { _("{}に鷲爪襲をくらわした。", "You hit {} with an Eagle's Claw."), 28, 25, Dice(7, 9), 0 },
    { _("{}に回し蹴りをくらわした。", "You hit {} with a circle kick."), 32, 30, Dice(8, 10), 10 },
    { _("{}に鉄拳撃をくらわした。", "You hit {} with an Iron Fist."), 35, 35, Dice(8, 11), 10 },
    { _("{}に飛空脚をくらわした。", "You hit {} with a flying kick."), 39, 35, Dice(8, 12), 12 },
    { _("{}に昇龍拳をくらわした。", "You hit {} with a Dragon Fist."), 43, 35, Dice(9, 12), 16 },
    { _("{}に石破天驚拳をくらわした。", "You hit {} with a Crushing Blow."), 48, 40, Dice(10, 13), 18 },
};

/*!
 * @brief ストリートファイト流派の技テーブル
 */
const martial_arts ma_street_fighting[MAX_MA] = {
    { _("{}を殴った。", "You punch {}."), 1, 0, Dice(1, 6), 0 },
    { _("{}を蹴り飛ばした。", "You kick {} hard."), 2, 0, Dice(1, 8), 0 },
    { _("{}に頭突きをかました。", "You headbutt {}."), 3, 5, Dice(1, 10), 0 },
    { _("{}の顔面を殴った。", "You punch {} in the face."), 5, 10, Dice(2, 5), 0 },
    { _("{}に肘鉄をくらわした。", "You elbow {} brutally."), 7, 10, Dice(2, 7), 0 },
    { _("{}を投げ飛ばした。", "You throw {} down."), 9, 15, Dice(2, 8), 0 },
    { _("{}の急所を蹴った。", "You kick {} in a vital spot."), 11, 15, Dice(3, 7), MA_KNEE },
    { _("{}をボコボコにした。", "You pummel {}."), 13, 20, Dice(4, 6), 0 },
    { _("{}にコンボ攻撃をした。", "You combo attack {}."), 16, 20, Dice(4, 8), 0 },
    { _("{}を叩きのめした。", "You beat {} down."), 20, 25, Dice(5, 8), 0 },
    { _("{}にブルータル攻撃をした。", "You brutally attack {}."), 24, 30, Dice(6, 9), 0 },
    { _("{}をフルボッコにした。", "You completely destroy {}."), 28, 30, Dice(7, 10), 0 },
    { _("{}に地獄の連打をした。", "You unleash hell on {}."), 32, 35, Dice(8, 11), 0 },
    { _("{}を完全に破壊した。", "You completely annihilate {}."), 35, 40, Dice(9, 12), 0 },
    { _("{}に必殺の一撃をした。", "You deliver a killing blow to {}."), 39, 40, Dice(10, 13), 0 },
    { _("{}を完膚なきまでに叩きのめした。", "You utterly demolish {}."), 43, 40, Dice(11, 14), 0 },
    { _("{}に最終奥義をかました。", "You unleash your ultimate technique on {}."), 48, 45, Dice(12, 15), 0 },
};

/*!
 * @brief 空手流派の技テーブル
 */
const martial_arts ma_karate[MAX_MA] = {
    { _("{}に直突きをした。", "You straight punch {}."), 1, 0, Dice(1, 5), 0 },
    { _("{}に前蹴りをした。", "You front kick {}."), 2, 0, Dice(1, 7), 0 },
    { _("{}に逆突きをした。", "You reverse punch {}."), 3, 0, Dice(1, 9), 0 },
    { _("{}に中段蹴りをした。", "You middle kick {}."), 5, 5, Dice(2, 5), 0 },
    { _("{}に肘撃ちをした。", "You elbow strike {}."), 7, 5, Dice(2, 6), 0 },
    { _("{}に横蹴りをした。", "You side kick {}."), 9, 10, Dice(2, 7), 0 },
    { _("{}に回し蹴りをした。", "You roundhouse kick {}."), 11, 10, Dice(3, 7), MA_SLOW },
    { _("{}に裏拳をくらわした。", "You backfist {}."), 13, 12, Dice(4, 6), 0 },
    { _("{}に上段蹴りをした。", "You high kick {}."), 16, 15, Dice(4, 8), 8 },
    { _("{}に手刀打ちをした。", "You chop {}."), 20, 20, Dice(5, 8), 0 },
    { _("{}に後ろ蹴りをした。", "You back kick {}."), 24, 25, Dice(6, 9), 10 },
    { _("{}に膝蹴り上げをした。", "You knee strike {}."), 28, 25, Dice(7, 10), MA_KNEE },
    { _("{}に連続突きをした。", "You rapid punch {}."), 32, 30, Dice(7, 11), 0 },
    { _("{}に三段蹴りをした。", "You triple kick {}."), 35, 35, Dice(8, 12), 12 },
    { _("{}に正拳二段突きをした。", "You double punch {}."), 39, 35, Dice(9, 13), 0 },
    { _("{}に昇龍撃をした。", "You rising dragon strike {}."), 43, 35, Dice(10, 14), 16 },
    { _("{}に秘奥義をくらわした。", "You unleash secret technique on {}."), 48, 40, Dice(11, 15), 20 },
};

/*!
 * @brief カンフー流派の技テーブル
 */
const martial_arts ma_kung_fu[MAX_MA] = {
    { _("{}に虎拳をした。", "You tiger punch {}."), 1, 0, Dice(1, 4), 0 },
    { _("{}に蛇拳をした。", "You snake strike {}."), 2, 0, Dice(1, 6), 0 },
    { _("{}に猿拳をした。", "You monkey strike {}."), 3, 0, Dice(1, 8), 0 },
    { _("{}に鶴拳をした。", "You crane strike {}."), 5, 5, Dice(2, 4), 0 },
    { _("{}に龍拳をした。", "You dragon punch {}."), 7, 5, Dice(2, 5), 0 },
    { _("{}に豹拳をした。", "You leopard strike {}."), 9, 10, Dice(2, 6), 0 },
    { _("{}に螳螂拳をした。", "You mantis strike {}."), 11, 10, Dice(3, 5), 0 },
    { _("{}に鷹爪功をした。", "You eagle claw {}."), 13, 12, Dice(3, 7), 0 },
    { _("{}に酔拳をした。", "You drunken fist {}."), 16, 15, Dice(4, 7), 0 },
    { _("{}に白鶴拳をした。", "You white crane {}."), 20, 20, Dice(4, 9), 0 },
    { _("{}に黒虎拳をした。", "You black tiger {}."), 24, 25, Dice(5, 9), 0 },
    { _("{}に金剛拳をした。", "You diamond fist {}."), 28, 25, Dice(6, 10), 0 },
    { _("{}に太極拳をした。", "You tai chi {}."), 32, 30, Dice(7, 11), 0 },
    { _("{}に少林拳をした。", "You shaolin fist {}."), 35, 35, Dice(8, 12), 0 },
    { _("{}に武当拳をした。", "You wudang fist {}."), 39, 35, Dice(9, 13), 0 },
    { _("{}に天龍八部をした。", "You heavenly dragon {}."), 43, 35, Dice(10, 14), 18 },
    { _("{}に九陰真経をくらわした。", "You Nine Yin Manual {}."), 48, 40, Dice(12, 16), 22 },
};
