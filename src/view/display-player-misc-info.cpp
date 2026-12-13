#include "view/display-player-misc-info.h"
#include "locale/multibyte-char.h"
#include "player-info/class-info.h"
#include "player-info/mimic-info-table.h"
#include "player/player-personality.h"
#include "player/player-sex.h"
#include "system/creature-entity.h"
#include "term/screen-processor.h"
#include "term/term-color-types.h"
#include "view/display-player-stat-info.h"
#include <fmt/format.h>
#include <sstream>

/*!
 * @brief 画面上部にプレイヤーの名前を表示する
 *
 * @param creature クリーチャーへの参照
 * @param name_only trueならば名前のみ表示する。falseならばプレイヤーの性格も表示する。
 */
void display_player_name(CreatureEntity &creature, bool name_only)
{
    std::stringstream ss;
    // 性格が「なし」(未設定の NONE / 無心 EMPTY、いずれも表示名「なし」) の場合は
    // 二つ名 (「○○の」) を一切付けない。
    const auto ppersonality = creature.get_ppersonality();
    const auto has_personality_title = (creature.personality != nullptr) && (ppersonality != PERSONALITY_NONE) && (ppersonality != PERSONALITY_EMPTY);
    if (!name_only && has_personality_title) {
        ss << (*creature.get_personality_info()).title << _((*creature.get_personality_info()).no == 1 ? "の" : "", " ");
    }
    // 無名モンスター（または匿名プレイヤー）の場合は「名無し」表記へフォールバック
    if (creature.name.empty()) {
        ss << _("名無し", "No Name");
    } else {
        ss << creature.name;
    }
    const auto display_name = ss.str();

    constexpr std::string_view header = _("名前  : ", "Name  : ");
    const auto length = str_display_width(header) + str_display_width(display_name);

    const auto &[wid, hgt] = term_get_size();
    const auto center_col = (wid - length) / 2 - 4; // ヘッダがあるぶん少し左に寄せたほうが見やすい
    constexpr auto row = 1;

    term_erase(0, row);
    term_putstr(center_col, row, -1, TERM_WHITE, header);
    term_putstr(center_col + str_display_width(header), row, -1, TERM_L_BLUE, display_name);
}

/*!
 * @brief プレイヤーの特性フラグ一覧表示2a /
 * @param creature クリーチャーへの参照
 * Special display, part 2a
 */
void display_player_misc_info(CreatureEntity &creature)
{
    display_player_name(creature);

    put_str(_("性別  :", "Sex   :"), 3, 1);
    put_str(_("種族  :", "Race  :"), 4, 1);
    put_str(_("職業  :", "Class :"), 5, 1);

    c_put_str(TERM_L_BLUE, creature.get_sex_info().title, 3, 9);
    if (creature.race != nullptr) {
        c_put_str(TERM_L_BLUE, (creature.get_mimic_form() != MimicKindType::NONE ? mimic_info.at(creature.get_mimic_form()).title : creature.get_race_info()->title), 4, 9);
    } else {
        c_put_str(TERM_SLATE, _("なし", "None"), 4, 9);
    }
    if (creature.pclass_ref != nullptr) {
        c_put_str(TERM_L_BLUE, (*creature.get_class_info()).title, 5, 9);
    } else {
        c_put_str(TERM_SLATE, _("なし", "None"), 5, 9);
    }

    put_str(_("レベル:", "Level :"), 6, 1);
    put_str(_("ＨＰ  :", "Hits  :"), 7, 1);
    put_str(_("ＭＰ  :", "Mana  :"), 8, 1);

    c_put_str(TERM_L_BLUE, fmt::format("{}", creature.get_level()), 6, 9);
    c_put_str(TERM_L_BLUE, fmt::format("{}/{}", creature.get_current_hp(), creature.get_max_hp()), 7, 9);
    c_put_str(TERM_L_BLUE, fmt::format("{}/{}", creature.get_current_mp(), creature.get_max_mp()), 8, 9);
}
