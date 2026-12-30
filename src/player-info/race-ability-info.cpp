#include "player-info/race-ability-info.h"
#include "player-info/race-types.h"
#include "player-info/self-info-util.h"
#include "system/creature-entity.h"
#include <fmt/format.h>

/*!
 * @brief レイシャルパワーの説明文を表示する
 * @param creature クリーチャーへの参照
 * @param self_ptr 自己分析情報へのポインタ
 * @details
 *  使用可能レベル以上を条件とする。
 */
void set_race_ability_info(CreatureEntity &creature, self_info_type *self_ptr)
{
    switch (creature.prace) {
    case PlayerRaceType::DWARF:
        if (creature.get_level() >= 5) {
            self_ptr->info_list.emplace_back(_("あなたは罠とドアと階段を感知できる。(5 MP)", "You can find traps, doors and stairs (cost 5)."));
        }

        break;
    case PlayerRaceType::NIBELUNG:
        if (creature.get_level() >= 10) {
            self_ptr->info_list.emplace_back(_("あなたは罠とドアと階段を感知できる。(5 MP)", "You can find traps, doors and stairs (cost 5)."));
        }

        break;
    case PlayerRaceType::HOBBIT:
        if (creature.get_level() >= 15) {
            self_ptr->info_list.emplace_back(_("あなたは食料を生成できる。(10 MP)", "You can produce food (cost 10)."));
        }

        break;
    case PlayerRaceType::GNOME:
        if (creature.get_level() >= 5) {
            self_ptr->info_list.emplace_back(_("あなたは範囲 10 以内にテレポートできる。(5 MP)", "You can teleport, range 10 (cost 5)."));
        }

        break;
    case PlayerRaceType::HALF_ORC:
        if (creature.get_level() >= 3) {
            self_ptr->info_list.emplace_back(_("あなたは恐怖を除去できる。(5 MP)", "You can remove fear (cost 5)."));
        }

        break;
    case PlayerRaceType::HALF_TROLL:
        if (creature.get_level() >= 10) {
            self_ptr->info_list.emplace_back(_("あなたは狂暴化することができる。(12 MP) ", "You can enter a berserk fury (cost 12)."));
        }

        break;
    case PlayerRaceType::AMBERITE:
        if (creature.get_level() >= 30) {
            self_ptr->info_list.emplace_back(_("あなたはシャドウシフトすることができる。(50 MP)", "You can Shift Shadows (cost 50)."));
        }

        if (creature.get_level() >= 40) {
            self_ptr->info_list.emplace_back(_("あなたは「パターン」を心に描いて歩くことができる。(75 MP)", "You can mentally Walk the Pattern (cost 75)."));
        }

        break;
    case PlayerRaceType::CHOASIAN:
        if (creature.get_level() >= 30) {
            self_ptr->info_list.emplace_back(_("あなたはシャドウシフトすることができる。(50 MP)", "You can Shift Shadows (cost 50)."));
        }

        if (creature.get_level() >= 40) {
            constexpr auto fmt = _("あなたは {} ダメージの純ログルスを呼び出すことができる。(75 MP)", "You can summon the raw Logrus, dam. {} (cost 75).");
            const auto dam = 6 * creature.get_level();
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        }

        break;
    case PlayerRaceType::BARBARIAN:
    case PlayerRaceType::SAIYAN:
        if (creature.get_level() >= 8) {
            self_ptr->info_list.emplace_back(_("あなたは狂暴化することができる。(10 MP) ", "You can enter a berserk fury (cost 10)."));
        }

        break;
    case PlayerRaceType::HALF_OGRE:
        if (creature.get_level() >= 25) {
            self_ptr->info_list.emplace_back(_("あなたは爆発のルーンを仕掛けることができる。(35 MP)", "You can set an Explosive Rune (cost 35)."));
        }

        break;
    case PlayerRaceType::HALF_GIANT:
        if (creature.get_level() >= 20) {
            self_ptr->info_list.emplace_back(_("あなたは石の壁を壊すことができる。(10 MP)", "You can break stone walls (cost 10)."));
        }

        break;
    case PlayerRaceType::HALF_TITAN:
        if (creature.get_level() >= 15) {
            self_ptr->info_list.emplace_back(_("あなたはモンスターをスキャンすることができる。(10 MP)", "You can probe monsters (cost 10)."));
        }

        break;
    case PlayerRaceType::CYCLOPS:
        if (creature.get_level() >= 20) {
            constexpr auto fmt = _("あなたは {} ダメージの岩石を投げることができる。(15 MP)", "You can throw a boulder, dam. {} (cost 15).");
            const auto dam = (3 * creature.get_level()) / 2;
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        }

        break;
    case PlayerRaceType::YEEK:
        if (creature.get_level() >= 15) {
            self_ptr->info_list.emplace_back(_("あなたは恐怖を呼び起こす叫び声を発することができる。(15 MP)", "You can make a terrifying scream (cost 15)."));
        }

        break;
    case PlayerRaceType::KLACKON:
        if (creature.get_level() >= 9) {
            constexpr auto fmt = _("あなたは {} ダメージの酸を吹きかけることができる。(9 MP)", "You can spit acid, dam. {} (cost 9).");
            const auto dam = creature.get_level();
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        }

        break;
    case PlayerRaceType::KOBOLD:
        if (creature.get_level() >= 12) {
            constexpr auto fmt = _("あなたは {} ダメージの毒矢を投げることができる。(8 MP)", "You can throw a dart of poison, dam. {} (cost 8).");
            const auto dam = creature.get_level();
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        }

        break;
    case PlayerRaceType::DARK_ELF:
        if (creature.get_level() >= 2) {
            constexpr auto fmt = _("あなたは {} ダメージのマジック・ミサイルの呪文を使える。(2 MP)", "You can cast a Magic Missile, dam {} (cost 2).");
            const auto dam = 3 + ((creature.get_level() - 1) / 5);
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        }

        break;
    case PlayerRaceType::DRACONIAN:
    case PlayerRaceType::DRAGON: {
        constexpr auto fmt = _("あなたは {} ダメージのブレスを吐くことができる。({} MP)", "You can breathe, dam. {} (cost {}).");
        const auto dam = 2 * creature.get_level();
        const auto cost = creature.get_level();
        self_ptr->info_list.push_back(fmt::format(fmt, dam, cost));
        break;
    }
    case PlayerRaceType::MIND_FLAYER:
        if (creature.get_level() >= 15) {
            constexpr auto fmt = _("あなたは {} ダメージの精神攻撃をすることができる。(12 MP)", "You can mind blast your enemies, dam {} (cost 12).");
            const auto dam = creature.get_level();
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        }

        break;
    case PlayerRaceType::IMP:
        if (creature.get_level() >= 30) {
            constexpr auto fmt = _("あなたは {} ダメージのファイア・ボールの呪文を使える。(15 MP)", "You can cast a Fire Ball, dam. {} (cost 15).");
            const auto dam = creature.get_level();
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
            break;
        }

        if (creature.get_level() >= 9) {
            constexpr auto fmt = _("あなたは {} ダメージのファイア・ボルトの呪文を使える。(15 MP)", "You can cast a Fire Bolt, dam. {} (cost 15).");
            const auto dam = creature.get_level();
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        }

        break;
    case PlayerRaceType::GOLEM:
        if (creature.get_level() >= 20) {
            self_ptr->info_list.emplace_back(_("あなたは d20+30 ターンの間肌を石に変化させられる。(15 MP)", "You can turn your skin to stone, dur d20+30 (cost 15)."));
        }

        break;
    case PlayerRaceType::ZOMBIE:
    case PlayerRaceType::SKELETON:
        if (creature.get_level() >= 30) {
            self_ptr->info_list.emplace_back(_("あなたは失った経験値を回復することができる。(30 MP)", "You can restore lost experience (cost 30)."));
        }

        break;
    case PlayerRaceType::VAMPIRE:
        if (creature.get_level() >= 2) {
            constexpr auto fmt = _("あなたは敵から {} HP の生命力を吸収できる。({} MP)", "You can steal life from a foe, dam. {} (cost {}).");
            const auto dam = creature.get_level() * 2;
            const auto cost = 1 + (creature.get_level() / 3);
            self_ptr->info_list.push_back(fmt::format(fmt, dam, cost));
        }

        break;
    case PlayerRaceType::SPECTRE:
        if (creature.get_level() >= 4) {
            self_ptr->info_list.emplace_back(_("あなたは泣き叫んで敵を恐怖させることができる。(6 MP)", "You can wail to terrify your enemies (cost 6)."));
        }

        break;
    case PlayerRaceType::SPRITE:
        if (creature.get_level() >= 12) {
            self_ptr->info_list.emplace_back(_("あなたは敵を眠らせる魔法の粉を投げることができる。(12 MP)", "You can throw magical dust which induces sleep (cost 12)."));
        }

        break;
    case PlayerRaceType::BALROG: {
        constexpr auto fmt = _("あなたは {} ダメージの地獄か火炎のブレスを吐くことができる。({} MP)", "You can breathe nether, dam. {} (cost {}).");
        const auto dam = 3 * creature.get_level();
        const auto cost = 10 + creature.get_level() / 3;
        self_ptr->info_list.push_back(fmt::format(fmt, dam, cost));
        break;
    }
    case PlayerRaceType::KUTAR:
        if (creature.get_level() >= 20) {
            self_ptr->info_list.emplace_back(_("あなたは d20+30 ターンの間横に伸びることができる。(15 MP)", "You can expand horizontally, dur d20+30 (cost 15)."));
        }

        break;
    case PlayerRaceType::ANDROID:
        if (creature.get_level() < 10) {
            constexpr auto fmt = _("あなたは {} ダメージのレイガンを撃つことができる。(7 MP)", "You can fire a ray gun with damage {} (cost 7).");
            const auto dam = (creature.get_level() + 1) / 2;
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        } else if (creature.get_level() < 25) {
            constexpr auto fmt = _("あなたは {} ダメージのブラスターを撃つことができる。(13 MP)", "You can fire a blaster with damage {} (cost 13).");
            const auto dam = creature.get_level();
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        } else if (creature.get_level() < 35) {
            constexpr auto fmt = _("あなたは {} ダメージのバズーカを撃つことができる。(26 MP)", "You can fire a bazooka with damage {} (cost 26).");
            const auto dam = creature.get_level() * 2;
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        } else if (creature.get_level() < 45) {
            constexpr auto fmt = _("あなたは {} ダメージのビームキャノンを撃つことができる。(40 MP)", "You can fire a beam cannon with damage {} (cost 40).");
            const auto dam = creature.get_level() * 2;
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        } else {
            constexpr auto fmt = _("あなたは {} ダメージのロケットを撃つことができる。(60 MP)", "You can fire a rocket with damage {} (cost 60).");
            const auto dam = creature.get_level() * 5;
            self_ptr->info_list.push_back(fmt::format(fmt, dam));
        }

        break;
    default:
        break;
    }
}
