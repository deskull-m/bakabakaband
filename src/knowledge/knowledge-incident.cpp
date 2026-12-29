/*!
 * @brief これまでの行いを表示する
 */

#include "alliance/alliance.h"
#include "flavor/flavor-describer.h"
#include "flavor/object-flavor-types.h"
#include "io-dump/dump-util.h"
#include "io/temp-file.h"
#include "market/loot-notoriety.h"
#include "monster-attack/monster-attack-table.h"
#include "monster-floor/monster-death-recorder.h"
#include "monster-race/monster-kind-type-name.h"
#include "monster-race/race-kind-flags.h"
#include "object/tval-types.h"
#include "system/baseitem/baseitem-key.h"
#include "system/creature-entity.h"
#include "system/dungeon/dungeon-definition.h"
#include "system/dungeon/dungeon-list.h"
#include "system/enums/monrace/monrace-id.h"
#include "system/item-entity.h"
#include "system/monrace/monrace-definition.h"
#include "system/monrace/monrace-list.h"
#include "util/enum-converter.h"
#include <algorithm>
#include <fmt/printf.h>
#include <ostream>
#include <string>
#include <vector>

/*!
 * @brief これまでの出来事 (インシデント) の一覧を任意のファイルへ書き出す
 * @param creature クリーチャーへの参照
 * @param fff 出力先のストリーム
 * @details 知識画面 (do_cmd_knowledge_incident) とキャラクタダンプ (dump_aux_incident) の
 * 双方から呼ぶ。インシデントは CreatureEntity::incident_tree に貯まった記録を
 * 項目ごとに整形したもので、全キーを機械的に並べるのではなく意味のある単位で集計する。
 */
void write_incident_report(CreatureEntity &creature, std::ostream &fff)
{
    if (creature.incident_tree.count("WALK")) {
        fff << fmt::sprintf(_("あなたはこれまで%d歩進んだ。\n", "You walked %d steps\n"), creature.incident_tree["WALK"]);

        // 8方向の歩数を表示
        static constexpr struct {
            const char *key;
            const char *name_jp;
            const char *name_en;
        } directions[8] = {
            { "WALK/N", "北", "north" },
            { "WALK/NE", "北東", "northeast" },
            { "WALK/E", "東", "east" },
            { "WALK/SE", "南東", "southeast" },
            { "WALK/S", "南", "south" },
            { "WALK/SW", "南西", "southwest" },
            { "WALK/W", "西", "west" },
            { "WALK/NW", "北西", "northwest" },
        };

        for (const auto &dir : directions) {
            if (creature.incident_tree.count(dir.key)) {
                fff << fmt::sprintf(_("    %sに%d歩\n", "    %d steps to %s\n"),
#ifdef JP
                    dir.name_jp, creature.incident_tree[dir.key]
#else
                    creature.incident_tree[dir.key], dir.name_en
#endif
                );
            }
        }
    }

    // ダンジョンに入った回数を表示
    if (creature.incident_tree.count("ENTER_DUNGEON")) {
        fff << fmt::sprintf(_("\nあなたはこれまで%d回ダンジョンに入った。\n", "\nYou have entered dungeons %d times.\n"), creature.incident_tree["ENTER_DUNGEON"]);

        // 各ダンジョンへの入場回数を表示
        const auto &dungeons = DungeonList::get_instance();
        for (const auto &entry : creature.incident_tree) {
            if (entry.first.find("ENTER_DUNGEON/") == 0 && entry.first.length() > 14) {
                const char *dungeon_tag = entry.first.c_str() + 14; // "ENTER_DUNGEON/" の後

                // タグからダンジョン名を検索
                std::string dungeon_name = _("不明なダンジョン", "Unknown Dungeon");
                for (const auto &[dungeon_id, dungeon_ptr] : dungeons) {
                    if (dungeon_ptr->tag == dungeon_tag) {
                        dungeon_name = dungeon_ptr->name;
                        break;
                    }
                }

                fff << fmt::sprintf(_("    %s: %d回\n", "    %s: %d times\n"), dungeon_name.c_str(), entry.second);
            }
        }
    }

    if (creature.incident_tree.count("TRAPPED")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回罠にかかった。\n", "You have been trapped %d times.\n"), creature.incident_tree["TRAPPED"]);
    }
    if (creature.incident_tree.count("ATTACK_ACT_COUNT")) {
        // 攻撃動作だけで実行に至らなかった場合 ATTACK_EXE_COUNT は無い。operator[] で読むと 0 の項目が
        // 記録に挿入されてセーブデータに残るので、無ければ 0 として読むだけにする
        const auto exe_it = creature.incident_tree.find("ATTACK_EXE_COUNT");
        const auto exe_count = (exe_it != creature.incident_tree.end()) ? exe_it->second : 0;
        fff << fmt::sprintf(_("あなたはこれまで%d回攻撃動作を行い、%d回攻撃を実行した。\n", "You have prepared %d attack action and execute %d attacks. \n"),
            creature.incident_tree["ATTACK_ACT_COUNT"], exe_count);

        // 脱糞させた回数を表示
        if (creature.incident_tree.count("ATTACK_EXE_COUNT/DEFECATION")) {
            fff << fmt::sprintf(_("    うち%d回モンスターを脱糞させた。\n", "    of which %d times caused monsters to defecate.\n"), creature.incident_tree["ATTACK_EXE_COUNT/DEFECATION"]);
        }
    }
    if (creature.incident_tree.count("SHOOT")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回射撃を行った。\n", "You have fired %d times. \n"), creature.incident_tree["SHOOT"]);
    }
    if (creature.incident_tree.count("THROW")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回投擲を行った。\n", "You have thrown %d times. \n"), creature.incident_tree["THROW"]);
    }
    if (creature.incident_tree.count("READ_SCROLL")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回巻物を読んだ。\n", "You have read scroll %d times. \n"), creature.incident_tree["READ_SCROLL"]);
    }
    if (creature.incident_tree.count("ZAP_STAFF")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回魔法の杖を振るった。\n", "You have zapped magic staff %d times. \n"), creature.incident_tree["ZAP_STAFF"]);
    }
    if (creature.incident_tree.count("ZAP_WAND")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回魔法棒を振るった。\n", "You have zapped magic wand %d times. \n"), creature.incident_tree["ZAP_WAND"]);
    }
    if (creature.incident_tree.count("ZAP_ROD")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回ロッドを振るった。\n", "You have zapped magic rod %d times. \n"), creature.incident_tree["ZAP_ROD"]);
    }
    if (creature.incident_tree.count("STORE_BUY")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回アイテムを購入した。\n", "You have buy item %d times. \n"), creature.incident_tree["STORE_BUY"]);
    }
    if (creature.incident_tree.count("STORE_SELL")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回アイテムを売却した。\n", "You have sold item %d times. \n"), creature.incident_tree["STORE_SELL"]);
    }

    // 店舗に入った回数を表示
    if (creature.incident_tree.count("STORE/ENTER")) {
        fff << fmt::sprintf(_("\nあなたはこれまで%d回店舗に入った。\n", "\nYou have entered stores %d times.\n"), creature.incident_tree["STORE/ENTER"]);

        // 各店舗への入場回数を表示
        static const struct {
            const char *tag;
            const char *name;
        } store_types[] = {
            { "GENERAL", _("雑貨屋", "General Store") },
            { "ARMOURY", _("防具屋", "Armoury") },
            { "WEAPON", _("武器屋", "Weapon Smiths") },
            { "TEMPLE", _("寺院", "Temple") },
            { "ALCHEMIST", _("錬金術の店", "Alchemy Shop") },
            { "MAGIC", _("魔道具屋", "Magic Shop") },
            { "BLACK", _("ブラック・マーケット", "Black Market") },
            { "HOME", _("我が家", "Home") },
            { "BOOK", _("書店", "Book Store") },
            { "MUSEUM", _("博物館", "Museum") },
            { "MELINLAITO", _("メリンライトの薬品庫", "Melinlaito's Apothecary") },
            { "HUNAHYANDA", _("フナヒヤンダの武器蔵", "Hunahyanda's Armory") },
        };

        for (const auto &store : store_types) {
            const std::string key = "STORE/ENTER/" + std::string(store.tag);
            if (creature.incident_tree.count(key)) {
                fff << fmt::sprintf(_("    %s: %d回\n", "    %s: %d times\n"), store.name, creature.incident_tree[key]);
            }
        }
    }

    if (creature.incident_tree.count("STAY_INN")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回宿屋に宿泊した。\n", "You have stayed inn %d times. \n"), creature.incident_tree["STAY_INN"]);
    }
    if (creature.incident_tree.count("KILL")) {
        fff << fmt::sprintf(_("あなたはこれまで%d体のモンスターを倒した。\n", "You have killed %d monsters.\n"), creature.incident_tree["KILL"]);

        // Display kills by MonsterKindType
        for (size_t i = 0; i < static_cast<size_t>(MonsterKindType::MAX); i++) {
            const auto kind = static_cast<MonsterKindType>(i);
            const std::string tag = get_monster_kind_type_tag(kind);
            const std::string key = "KILL/RACE/" + tag;
            if (creature.incident_tree.count(key)) {
                const auto kind_name = get_monster_kind_type_name(kind);
                fff << fmt::sprintf(_("    %sを%d体殺した\n", "    killed %d %s\n"),
#ifdef JP
                    kind_name.c_str(), creature.incident_tree[key]
#else
                    creature.incident_tree[key], kind_name.c_str()
#endif
                );
            }
        }

        // Display kills by Alliance
        fff << fmt::sprintf(_("\n", "\n"));
        bool has_alliance_kills = false;
        for (const auto &entry : creature.incident_tree) {
            if (entry.first.find("KILL/ALLIANCE/") == 0) {
                has_alliance_kills = true;
                break;
            }
        }

        if (has_alliance_kills) {
            for (const auto &[alliance_type, alliance_ptr] : alliance_list) {
                if (alliance_type == AllianceType::NONE) {
                    continue;
                }
                const std::string tag = get_alliance_type_tag(alliance_type);
                const std::string key = "KILL/ALLIANCE/" + tag;
                if (creature.incident_tree.count(key)) {
                    fff << fmt::sprintf(_("    %sに属する者を%d体殺した\n", "    killed %d members of %s\n"),
#ifdef JP
                        alliance_ptr->name.c_str(), creature.incident_tree[key]
#else
                        creature.incident_tree[key], alliance_ptr->name.c_str()
#endif
                    );
                }
            }
        }
    }

    // プレイヤー以外の手 (モンスター同士の争い・自滅等) で死んだモンスターの記録
    if (const auto deaths = get_death_by_others_count(creature); deaths > 0) {
        fff << fmt::sprintf(_("\nあなた以外の手で%d体のモンスターが死んだ (うち%d体が死ぬのを見た)。\n", "\n%d monsters have died by other hands than yours (%d of them before your eyes).\n"),
            deaths, get_witnessed_death_by_others_count(creature));
        for (const auto &[alliance_type, alliance_ptr] : alliance_list) {
            if (alliance_type == AllianceType::NONE) {
                continue;
            }

            const auto count = get_death_by_others_count_of_alliance(creature, alliance_type);
            if (count <= 0) {
                continue;
            }

            fff << fmt::sprintf(_("    %sに属する者が%d体死んだ\n", "    %s lost %d members\n"), alliance_ptr->name.c_str(), count);
        }
    }

    if (creature.incident_tree.count("EAT")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回食事を摂った。\n", "You have eaten %d times.\n"), creature.incident_tree["EAT"]);
        if (creature.incident_tree.count("EAT_FECES")) {
            fff << fmt::sprintf(_("    うち%d回は糞便や汚物を食った。\n", "    of which %d times ate feces and dirts\n"), creature.incident_tree["EAT_FECES"]);
        }
        if (creature.incident_tree.count("EAT_POISON")) {
            fff << fmt::sprintf(_("    うち%d回中毒症状を起こした。\n", "    of which %d times had addiction symptoms\n"), creature.incident_tree["EAT_POISON"]);
        }

        // 死体を食べた記録を表示
        std::map<std::string, int> corpse_eaten;
        for (const auto &entry : creature.incident_tree) {
            if (entry.first.find("EAT/CORPSE/") == 0) {
                corpse_eaten[entry.first] = entry.second;
            }
        }

        if (!corpse_eaten.empty()) {
            fff << fmt::sprintf(_("    死体を食べた記録:\n", "    Corpses eaten:\n"));
            for (const auto &entry : corpse_eaten) {
                // キーから tval/sval/pval を抽出
                int tval, sval, pval;
                if (sscanf(entry.first.c_str(), "EAT/CORPSE/%d/%d/%d", &tval, &sval, &pval) == 3) {
                    // アイテムを再構成
                    ItemEntity item;
                    item.bi_key = BaseitemKey(static_cast<ItemKindType>(tval), sval);
                    item.pval = static_cast<PARAMETER_VALUE>(pval);
                    item.mark_as_known();

                    auto item_name = describe_flavor(creature, item, 0);
                    fff << fmt::sprintf(_("        %s を %d 回\n", "        %s %d times\n"),
                        item_name.data(), entry.second);
                }
            }
        }
    }
    if (creature.incident_tree.count("QUAFF")) {
        fff << fmt::sprintf(_("あなたはこれまで薬を%d回服用した。\n", "You have taken the drug %d times.\n"), creature.incident_tree["QUAFF"]);
    }
    if (creature.incident_tree.count("OPEN_DOOR")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回扉を開いた。\n", "You have opened door %d times.\n"), creature.incident_tree["OPEN_DOOR"]);
    }
    if (creature.incident_tree.count("CLOSE_DOOR")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回扉を閉じた。\n", "You have closed door %d times.\n"), creature.incident_tree["CLOSE_DOOR"]);
    }
    if (creature.incident_tree.count("TUNNEL")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回掘削を行った。\n", "You have tunneled %d times.\n"), creature.incident_tree["TUNNEL"]);
    }
    if (creature.incident_tree.count("REST")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回休憩を取った。\n", "You have rested %d times.\n"), creature.incident_tree["REST"]);
    }
    if (creature.incident_tree.count("CAST_SPELL")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回魔法を唱えた。\n", "You have cast spell %d times.\n"), creature.incident_tree["CAST_SPELL"]);
    }
    if (creature.incident_tree.count("USE_MIND")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回特殊能力を使用した。\n", "You have used mind power %d times.\n"), creature.incident_tree["USE_MIND"]);
    }
    if (creature.incident_tree.count("USE_HISSATSU")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回必殺技を使用した。\n", "You have used hissatsu %d times.\n"), creature.incident_tree["USE_HISSATSU"]);
    }
    if (creature.incident_tree.count("USE_RACIAL")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回種族能力を使用した。\n", "You have used racial power %d times.\n"), creature.incident_tree["USE_RACIAL"]);
    }
    if (creature.incident_tree.count("DEFECATE")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回脱糞した。\n", "You have defecated %d times.\n"), creature.incident_tree["DEFECATE"]);
    }
    if (creature.incident_tree.count("HEADBUTT")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回頭突きした。\n", "You have headbutted %d times.\n"), creature.incident_tree["HEADBUTT"]);
    }
    if (creature.incident_tree.count("HIT_BY_MONSTER")) {
        fff << fmt::sprintf(_("あなたはこれまで%d回モンスターの打撃を受けた。\n", "You have been hit by monsters %d times.\n"), creature.incident_tree["HIT_BY_MONSTER"]);

        // Display hits by method
        for (int i = 0; i < static_cast<int>(RaceBlowMethodType::MAX); i++) {
            const auto method = static_cast<RaceBlowMethodType>(i);
            if (method == RaceBlowMethodType::NONE || method == RaceBlowMethodType::MAX) {
                continue;
            }
            const std::string tag = get_blow_method_tag(method);
            const std::string key = "HIT_BY_MONSTER/METHOD/" + tag;
            if (creature.incident_tree.count(key)) {
                const std::string name = get_blow_method_name(method);
                fff << fmt::sprintf(_("    %d回 %s\n", "    %d times by %s\n"),
#ifdef JP
                    creature.incident_tree[key], name.c_str()
#else
                    creature.incident_tree[key], tag.c_str()
#endif
                );
            }
        }

        // Display hits by effect
        for (int i = 0; i < static_cast<int>(RaceBlowEffectType::MAX); i++) {
            const auto effect = static_cast<RaceBlowEffectType>(i);
            if (effect == RaceBlowEffectType::NONE || effect == RaceBlowEffectType::MAX) {
                continue;
            }
            const std::string tag = get_blow_effect_tag(effect);
            const std::string key = "HIT_BY_MONSTER/EFFECT/" + tag;
            if (creature.incident_tree.count(key)) {
                const std::string name = get_blow_effect_name(effect);
                fff << fmt::sprintf(_("    %d回 %s\n", "    %d times by %s\n"),
#ifdef JP
                    creature.incident_tree[key], name.c_str()
#else
                    creature.incident_tree[key], tag.c_str()
#endif
                );
            }
        }
    }

    // 死亡回数を表示
    if (creature.incident_tree.count("DEAD")) {
        fff << fmt::sprintf(_("\nあなたはこれまで%d回死亡した。\n", "\nYou have died %d times.\n"), creature.incident_tree["DEAD"]);

        // 死因となったモンスターを表示
        const auto &monraces = MonraceList::get_instance();
        std::vector<std::pair<int, int>> death_list; // (MonraceId, count)のペア

        for (const auto &entry : creature.incident_tree) {
            if (entry.first.find("DEAD/") == 0 && entry.first.length() > 5) {
                try {
                    int monrace_id = std::stoi(entry.first.substr(5));
                    death_list.push_back({ monrace_id, entry.second });
                } catch (...) {
                    // パース失敗は無視
                }
            }
        }

        if (!death_list.empty()) {
            // 死亡回数でソート（降順）
            std::sort(death_list.begin(), death_list.end(),
                [](const auto &a, const auto &b) { return a.second > b.second; });

            fff << fmt::sprintf(_("    死因:\n", "    Killed by:\n"));
            for (const auto &[monrace_id_int, count] : death_list) {
                const auto monrace_id = i2enum<MonraceId>(monrace_id_int);
                if (MonraceList::is_valid(monrace_id)) {
                    const auto &monrace = monraces.get_monrace(monrace_id);
                    fff << fmt::sprintf(_("        %s: %d回\n", "        %s: %d times\n"),
                        monrace.name.data(), count);
                }
            }
        }
    }

    // 他者の正当な所有物を略奪した記録と、それによる社会的問題 (market/loot-notoriety.h)
    if (const auto looted = get_looted_item_count(creature); looted > 0) {
        fff << fmt::sprintf(_("\nあなたはこれまで他者の持ち物を%d個略奪した (総額 $%d)。\n", "\nYou have looted %d items belonging to others (worth $%d in total).\n"),
            looted, get_looted_value(creature));

        if (const auto lost = creature.incident_tree.count(INCIDENT_LOOT_PRESTIGE_LOST) ? creature.incident_tree[INCIDENT_LOOT_PRESTIGE_LOST] : 0; lost > 0) {
            fff << fmt::sprintf(_("    その悪評で社会的地位を%d失った。\n", "    Your social standing has fallen by %d from the notoriety.\n"), lost);
        }

        if (const auto bounty_level = get_loot_bounty_level(creature); bounty_level > 0) {
            fff << fmt::sprintf(_("    あなたの首には賞金が懸かっている (ランク%d/%d)。\n", "    There is a bounty on your head (rank %d/%d).\n"),
                bounty_level, get_loot_bounty_level_max());
        }

        if (const auto refused = creature.incident_tree.count(INCIDENT_LOOT_STORE_REFUSED) ? creature.incident_tree[INCIDENT_LOOT_STORE_REFUSED] : 0; refused > 0) {
            fff << fmt::sprintf(_("    盗品の買取を%d回断られた。\n", "    Stores have refused your stolen goods %d times.\n"), refused);
        }

        for (const auto &[alliance_type, alliance_ptr] : alliance_list) {
            if (alliance_type == AllianceType::NONE) {
                continue;
            }

            const auto count = get_looted_count_of_alliance(creature, alliance_type);
            if (count <= 0) {
                continue;
            }

            fff << fmt::sprintf(_("    %sに属する者から%d個剥いだ (印象値 %+d)\n", "    stripped %d items from members of %s (impression %+d)\n"),
#ifdef JP
                alliance_ptr->name.c_str(), count, -get_loot_alliance_impression_penalty(creature, alliance_type)
#else
                count, alliance_ptr->name.c_str(), -get_loot_alliance_impression_penalty(creature, alliance_type)
#endif
            );
        }
    }

    // 死体を漁った記録 (market/loot-notoriety.h の系統 5)。刻印の有無に依らず
    // 「漁った回数」を数えるため、上の略奪の記録とは別立てにする。
    if (const auto rummaged = get_rummaged_corpse_count(creature); rummaged > 0) {
        fff << fmt::sprintf(_("\nあなたはこれまで死体を%d体漁り、%d個の品を剥ぎ取った。\n", "\nYou have rummaged %d corpses and stripped %d items from them.\n"),
            rummaged, get_rummaged_corpse_item_count(creature));

        // 種族別の内訳は多い順に並べる (死因の一覧と同じ要領)
        const std::string prefix = INCIDENT_RUMMAGE_CORPSE_MONRACE_PREFIX;
        std::vector<std::pair<int, int>> rummage_list; // (MonraceId, count)
        for (const auto &entry : creature.incident_tree) {
            if (entry.first.compare(0, prefix.length(), prefix) != 0) {
                continue;
            }

            try {
                rummage_list.emplace_back(std::stoi(entry.first.substr(prefix.length())), entry.second);
            } catch (...) {
                // パース失敗は無視
            }
        }

        std::sort(rummage_list.begin(), rummage_list.end(), [](const auto &a, const auto &b) { return a.second > b.second; });
        const auto &monraces_rummaged = MonraceList::get_instance();
        for (const auto &[monrace_id_int, count] : rummage_list) {
            const auto monrace_id = i2enum<MonraceId>(monrace_id_int);
            if (!MonraceList::is_valid(monrace_id) || !monraces_rummaged.contains(monrace_id)) {
                continue;
            }

            fff << fmt::sprintf(_("    %sの死体を%d体漁った。\n", "    rummaged %d corpses of %s.\n"),
#ifdef JP
                monraces_rummaged.get_monrace(monrace_id).name.data(), count
#else
                count, monraces_rummaged.get_monrace(monrace_id).name.data()
#endif
            );
        }
    }
}

void do_cmd_knowledge_incident(CreatureEntity &creature)
{
    TempFile fff;
    write_incident_report(creature, fff);
    show_temp_file(creature.name, fff, _("これまでの出来事", "Incidents"));
}
