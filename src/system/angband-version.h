/*!
 * @file angband-version.h
 * @brief ゲームとセーブファイルの版の定義
 */

#pragma once

#include <cstdint>
#include <string>

/*!
 * @brief 現在のバリアント名
 */
constexpr std::string_view VARIANT_NAME("Bakabaka");

/*!
 * @brief セーブファイル上のバージョン定義
 * @details v1.1.1以上にのみ適用.
 * angband.rc に影響があるため、constexpr ではなくdefine 定数のままにしておくこと.
 */
#define H_VER_MAJOR 0 //!< ゲームのバージョン定義(メジャー番号)
#define H_VER_MINOR 0 //!< ゲームのバージョン定義(マイナー番号)
#define H_VER_PATCH 4 //!< ゲームのバージョン定義(パッチ番号)
#define H_VER_EXTRA 2 //!< ゲームのバージョン定義(エクストラ番号)

/*!
 * @brief セーブファイルのバージョン(3.0.0から導入)
 * @details
 * 47: XOR 鎖チェックサム修復 (hengband#1372 相当)。本バージョン以降は
 * verify_checksum() / verify_encoded_checksum() の失敗をエラーとして扱う。
 * 48: モンスタープレイヤーの種族 ID (r_idx / ap_r_idx) を保存。
 * 49: 最大プレイヤーレベルを 50 → 60 に拡張。クイックスタート情報の
 *     player_hp 配列が PY_MAX_LEVEL (件数非保持) で保存されるため、
 *     旧バージョン (<49) は 50 件として読む差分処理が必要。
 * 54: prace / pclass を CreatureEntity 共通ブロック (wr_creature_common) へ集約。
 *     従来プレイヤー writer (byte) / モンスター writer (s16b) で個別保存していた
 *     ものを統一 (s16b)。旧バージョンは各固有経路で読む (rd_creature_common /
 *     rd_base_info / rd_monster_v50 に older_than(54) ガード)。
 * 55: 世界情報の訪問済フラグを s16b から bool へ変更 (world-loader に
 *     older_than(55) ガード)。
 * 56: モンスターが視認されているか (visible_on_map / 旧 ml) を保存 (hengband#6060 相当)。
 *     旧バージョン (<56) のモンスターは視認されていない状態で読み込む
 *     (rd_monster_v50 に older_than(56) ガード)。
 * 57: アイテムに「正当な所有権」(ItemEntity::rightful_owner, モンスター種族 ID) を
 *     追加。wr_item() の末尾へ s16b で無条件追記し、rd_item() は
 *     older_than(57) なら MonraceId::PLAYER (= 記録なし) で埋める。
 *     **注意: アイテムのビットマスク (SaveDataItemFlagType) は 0x80000000 のみ
 *     未使用で実質満杯のため、本フィールドはフラグビットを使わず末尾無条件
 *     書込 + バージョンガードの形を採った。以降のアイテムフィールド追加も
 *     同じ形にすること。**
 * 58: 最後にターゲットしたもの (Target の last_target) とペット・乗馬の攻撃対象
 *     (pet_t_m_idx / riding_t_m_idx) を保存 (hengband#6069 相当)。wr_player() 末尾へ
 *     追記し、rd_extra() は older_than(58) なら未ターゲット状態で埋める。
 * 59: モンスターのパーティ所属 (party_id / party_leader_m_idx) を保存。
 *     旧バージョン (<59) のモンスターは非所属で読み込む
 *     (rd_monster_v50 に older_than(59) ガード)。
 * 60: 共通シリアライザの時限効果ダンプへ件数 (u16) を前置。
 *     **v59 以前は件数を持たず、読込側が当時の `CreatureTimedEffect::MAX` では
 *     なく「現在の」MAX でループしていたため、enum に値を追加すると
 *     セーブデータバージョンを上げても旧セーブが読めなくなる構造だった。**
 *     v53〜v59 は凍結定数 (TIMED_EFFECT_COUNT_UNTIL_V59 = 56) で読み、
 *     v60 以降は件数を自己記述にしたので、以降 CreatureTimedEffect へ値を
 *     追加してもバージョン更新は不要。
 * 61: 休憩・釣り・コマンドの繰り返しの続き (resting / fishing_dir /
 *     command_cmd / command_arg / command_rep / command_dir) と、画面に
 *     表示している範囲 (panel_row_min / panel_col_min) を保存 (hengband#6085 相当)。
 *     wr_player() 末尾の wr_continuous_actions() で追記し、rd_extra() は
 *     older_than(61) なら休憩・釣りをやめ繰り返し無し・表示範囲を決め直す状態で埋める。
 * 62: フロアに遺されたモンスターの死体 (FloorType::corpses) を保存。
 *     wr_saved_floor() のモンスターの直後へ件数 (u16) + 各死体の実体
 *     (MonsterWriter と同形式) を書き、rd_dungeon_object() は older_than(62) なら
 *     死体なしで読み込む。グリッド側のチェイン (Grid::corpse_idx /
 *     MonsterCorpse::next_corpse_idx) は保存せず、座標から再構築する。
 * 63: 死体の亡骸の形 (MonsterCorpse::remains_sval = 死体 / 骨) を各死体の実体の直後に
 *     byte で保存。取り除かれた死体 (released) は書かない。rd_dungeon_object() は
 *     older_than(63) なら死体の所持品に入っている同種族の死体・骨のアイテムを
 *     取り出して亡骸の形へ移す (v62 は死体・骨をアイテムとして死体の中に入れていた)。
 * 64: 閉じて再開しても状態が失われないように、次の 2 系統を追加で保存する
 *     (hengband#6106 相当)。(1) 呪術 (HEX) の中断して再開を待っている呪文
 *     (spell_hex_data->interrupting_spells) を HEX クラス固有データの末尾に
 *     FlagGroup で保存。(2) 次の行動に影響する一時状態 (dtrap / suppress_multi_reward /
 *     riding_pinch / warning_damage / wild_regen) を rd_extra の末尾に保存。
 *     どちらも older_than(64) なら読まず、起動時の値のままにする。
 * 65: プレイヤーの匂い (scent) を保存する (hengband#6113 相当)。フロアの scent_when を
 *     wr_dungeon で dungeon_id の直後に byte で、匂いの付いたグリッド (grid.when != 0) を
 *     wr_saved_floor の末尾 (死体の後) に件数 (u16) + 各 (y,x,when) で保存。読込は
 *     older_than(65) なら読まず、匂いなしとする。階を離れるときは forget_flow() で匂いを
 *     消してから保存する。
 * 66: 種族変化の履歴 (CreatureEntity::old_races) を全種族 (MAX_RACES) 分記録できるようにした。
 *     旧 old_race1/2 (32 ビット 2 つ = 種族 0〜63 のみ) の代わりに FlagGroup (先頭にバイト数) で
 *     保存する。読込は older_than(66) なら旧 2 ワードを読んで種族 0〜63 に写す。
 * 67: クエストの標的アライアンス (QuestType::target_alliance) を保存。KILL_ANY_LEVEL
 *     (アライアンス討伐クエスト) で使う。実行中クエストブロックの r_idx の直後に s32b で
 *     書く。読込は older_than(67) なら AllianceType::NONE とする。
 * 68: 踊り子の職業固有データ (dancer_data_type) を保存 (hengband#6314 相当)。
 * 69: 保存する内容は 68 と同じ。メル子くんを倒しても勝利者にならない不具合のあった版の
 *     セーブデータを、最初に読み込んだときに 1 回だけ救済するために上げた
 *     (restore_winner_by_melko_quest())。勝利者は死ぬと資格を失うので、毎回は判定しない。
 * 70: 死体をプレイヤーが見つけたか (MonsterCorpse::found) を、各死体の亡骸の形の直後に
 *     bool で保存 (Issue #10050)。読込は older_than(70) なら、地形を覚えているマス
 *     (CAVE_MARK) の死体だけを見つけたことにする。
 * 71: 暗黒領域の呪文を入れ替えて並べ直した (hengband#6395 相当)。セーブデータは呪文の
 *     習得状態を呪文番号で持つため、older_than(71) なら DeathSpellRelocator::relocate_player()
 *     で第1・第2領域の暗黒領域の習得・試行・忘却フラグ・熟練度・習得順を今の番号へ読み替える。
 *     削除した呪文の習得枠は呪文1つにつき1戻し、足した呪文は未習得・熟練度0から始まる。
 *     保存フォーマット自体は変えておらず、読込時の読み替えのみ。
 *
 * **採番の衝突に注意**: 作業ブランチごとに独立して番号を進めると、同じ番号で
 * 別フォーマットのセーブデータが 2 種類生まれ、どちらのビルドでも読めなくなる
 * (実際に develop の 58 = ターゲット保存 と、パーティ所属の 58 が衝突した)。
 * **バージョンを上げる前に必ず develop の最新を取り込み、この一覧の末尾に
 * 追記すること。**
 */
constexpr uint32_t SAVEFILE_VERSION = 71;

/*!
 * @brief バージョンが開発版が安定版かを返す(廃止予定)
 */
constexpr bool IS_STABLE_VERSION = (H_VER_MINOR % 2 == 0 && H_VER_EXTRA == 0);

enum class VersionStatusType {
    ALPHA,
    BETA,
    RELEASE_CANDIDATE,
    RELEASE,
};

/*!
 * @brief バージョンの立ち位置
 */
constexpr VersionStatusType VERSION_STATUS = VersionStatusType::ALPHA;

enum class VersionExpression {
    WITHOUT_EXTRA,
    WITH_EXTRA,
    FULL,
};

/*!
 * @brief バージョン番号
 * @details
 * OpenBSD等のsys/types.hはmajor()/minor()を関数形式マクロとして定義しており、
 * ソース中に "major(" や "minor(" というトークン列があるとそこで展開されてしまう。
 * コンストラクタを持たない集成体とすることでその形の記述を避けているので、
 * メンバ初期化子リスト等でmajor/minorを関数呼び出しの形で書かないこと。
 */
class AngbandVersion {
public:
    uint8_t major = 0; //!< 変愚蛮怒バージョン(メジャー番号)
    uint8_t minor = 0; //!< 変愚蛮怒バージョン(マイナー番号)
    uint8_t patch = 0; //!< 変愚蛮怒バージョン(パッチ番号)
    uint8_t extra = 0; //!< 変愚蛮怒バージョン(エクストラ番号)

    std::string build_expression(VersionExpression expression) const;
};
