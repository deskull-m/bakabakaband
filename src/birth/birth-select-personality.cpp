#include "birth/birth-select-personality.h"
#include "birth/birth-util.h"
#include "io/input-context.h"
#include "io/input-key-acceptor.h"
#include "locale/multibyte-char.h"
#include "player/player-personality.h"
#include "system/creature-entity.h"
#include "term/screen-processor.h"
#include "term/term-color-types.h"
#include "util/int-char-converter.h"
#include "view/display-player-misc-info.h"
#include <fmt/format.h>
#include <sstream>

static std::string birth_personality_label(int cs, concptr sym)
{
    const char p2 = ')';
    std::stringstream ss;

    if (cs < 0 || cs >= MAX_SELECTABLE_PERSONALITIES) {
        ss << '*' << p2 << _("ランダム", "Random");
    } else {
        ss << sym[cs] << p2 << personality_info[cs].title;
    }
    return ss.str();
}

static void enumerate_personality_list(CreatureEntity &creature, char *sym)
{
    for (int n = 0; n < MAX_SELECTABLE_PERSONALITIES; n++) {
        sym[n] = I2AU(n);
        if (!is_personality_allowed_for_sex(n, creature.psex)) {
            continue;
        }

        put_str(birth_personality_label(n, sym), 12 + (n / 4), 2 + 18 * (n % 4));
    }
}

/*!
 * @brief 現在の性別で選べる性格のうち最後のものの添字を返す (プロンプトの範囲表示用)
 */
static int last_selectable_personality(CreatureEntity &creature)
{
    for (int n = MAX_SELECTABLE_PERSONALITIES - 1; n > 0; n--) {
        if (is_personality_allowed_for_sex(n, creature.psex)) {
            return n;
        }
    }

    return 0;
}

static std::string display_personality_stat(int cs, int *os, const std::string &cur, concptr sym)
{
    if (cs == *os) {
        return cur;
    }

    c_put_str(TERM_WHITE, cur, 12 + (*os / 4), 2 + 18 * (*os % 4));
    put_str("                                   ", 3, 40);
    auto result = birth_personality_label(cs, sym);
    if (cs == MAX_SELECTABLE_PERSONALITIES) {
        put_str("                                   ", 4, 40);
        put_str("                                   ", 5, 40);
        put_str("                                   ", 6, 40);
    } else {
        const auto *personality_ptr = &personality_info[cs];
        c_put_str(TERM_L_BLUE, personality_ptr->title, 3, 40);
        put_str(_("の性格修正", ": Personality modification"), 3, 40 + str_display_width(personality_ptr->title));
        put_str(_("腕力 知能 賢さ 器用 耐久 魅力      ", "Str  Int  Wis  Dex  Con  Chr       "), 4, 40);
        const auto stats = fmt::format("{:+3}  {:+3}  {:+3}  {:+3}  {:+3}  {:+3}       ", personality_ptr->a_adj[0], personality_ptr->a_adj[1], personality_ptr->a_adj[2], personality_ptr->a_adj[3], personality_ptr->a_adj[4], personality_ptr->a_adj[5]);
        c_put_str(TERM_L_BLUE, stats, 5, 40);

        put_str("HD", 6, 40);
        const auto hd = fmt::format("{:+3}", personality_ptr->a_mhp);
        c_put_str(TERM_L_BLUE, hd, 6, 42);

        put_str(_("隠密", "Stealth"), 6, 47);
        const auto stealth = fmt::format("{:+3}", personality_ptr->a_stl);
        c_put_str(TERM_L_BLUE, stealth, 6, _(51, 54));
    }

    c_put_str(TERM_YELLOW, result, 12 + (cs / 4), 2 + 18 * (cs % 4));
    *os = cs;
    return result;
}

/*!
 * @brief カーソルを step ずつ動かし、選べる性格か「ランダム」欄で止める
 * @details 選べない性格が続いても全て飛ばす。範囲外へ出る場合は動かない。
 */
static int step_to_selectable_personality(CreatureEntity &creature, int initial_personality, int step)
{
    auto pp_idx = initial_personality;
    while (true) {
        const auto next = pp_idx + step;
        if ((next < 0) || (next > MAX_SELECTABLE_PERSONALITIES)) {
            return initial_personality;
        }

        pp_idx = next;
        if ((pp_idx == MAX_SELECTABLE_PERSONALITIES) || is_personality_allowed_for_sex(pp_idx, creature.psex)) {
            return pp_idx;
        }
    }
}

static int interpret_personality_select_key_move(CreatureEntity &creature, char key, int initial_personality)
{
    switch (key) {
    case '8':
        return step_to_selectable_personality(creature, initial_personality, -4);
    case '4':
        return step_to_selectable_personality(creature, initial_personality, -1);
    case '6':
        return step_to_selectable_personality(creature, initial_personality, 1);
    case '2':
        return step_to_selectable_personality(creature, initial_personality, 4);
    default:
        return initial_personality;
    }
}

static bool select_personality(CreatureEntity &creature, int *k, concptr sym)
{
    int cs = creature.ppersonality;
    int os = MAX_SELECTABLE_PERSONALITIES;
    std::string cur = birth_personality_label(os, sym);
    while (true) {
        cur = display_personality_stat(cs, &os, cur, sym);
        if (*k >= 0) {
            break;
        }

        const auto buf = fmt::format(_("性格を選んで下さい ({:c}-{:c}) ('='初期オプション設定): ", "Choose a personality ({:c}-{:c}) ('=' for options): "), sym[0], sym[last_selectable_personality(creature)]);
        put_str(buf, 10, 10);
        char c;
        {
            const InputContextScope input_context({ InputKind::BIRTH, buf, BirthInputDetails{ BirthStep::PERSONALITY } });
            c = inkey();
        }

        if (c == 'Q') {
            birth_quit();
        }

        if (c == 'S') {
            return false;
        }

        if (c == ' ' || c == '\r' || c == '\n') {
            if (cs == MAX_SELECTABLE_PERSONALITIES) {
                do {
                    *k = randint0(MAX_SELECTABLE_PERSONALITIES);
                } while (!is_personality_allowed_for_sex(*k, creature.psex));

                cs = *k;
                continue;
            } else {
                *k = cs;
                break;
            }
        }

        cs = interpret_personality_select_key_move(creature, c, cs);
        if (c == '*') {
            do {
                *k = randint0(MAX_SELECTABLE_PERSONALITIES);
            } while (!is_personality_allowed_for_sex(*k, creature.psex));

            cs = *k;
            continue;
        }

        const auto index = AU2I(c);
        if (index && (*index < MAX_SELECTABLE_PERSONALITIES)) {
            if (is_personality_allowed_for_sex(*index, creature.psex)) {
                *k = *index;
                cs = *k;
                continue;
            }
        }

        *k = -1;

        birth_help_option(creature, c, BirthKind::PERSONALITY);
    }

    return true;
}

/*!
 * @brief プレイヤーの性格選択を行う / Select creature's personality
 */
bool get_player_personality(CreatureEntity &creature)
{

    clear_from(10);
    put_str(_("注意：《性格》によってキャラクターの能力やボーナスが変化します。", "Note: Your personality determines various intrinsic abilities and bonuses."),
        23, 5);
    put_str("                                   ", 6, 40);

    char sym[MAX_SELECTABLE_PERSONALITIES];
    enumerate_personality_list(creature, sym);
    int k = -1;
    if (!select_personality(creature, &k, sym)) {
        return false;
    }

    creature.ppersonality = (player_personality_type)k;
    creature.personality = &personality_info[creature.ppersonality];
    display_player_name(creature);
    return true;
}
