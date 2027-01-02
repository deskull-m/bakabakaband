# CLAUDE.md — bakabakaband 開発ガイド

## プロジェクト概要

bakabakaband は Hengband をベースにした日本語ローグライクゲーム（C++）。
Hengband 派生プロジェクトとして、プレイヤー（`PlayerType`）とモンスター
(かつての `MonsterEntity`) を共通の `CreatureEntity` スーパークラスで
扱えるようにする **CreatureEntity 統合リファクタリング** が長期方針として
進行しており、現在は概ね完了している（詳細はロードマップ節参照）。

---

## CreatureEntity 統合リファクタリング

### 目的

プレイヤー（`PlayerType`）とモンスター（旧 `MonsterEntity`）を共通の
`CreatureEntity` スーパークラスで扱えるようにし、ダメージ処理・状態効果・
行動 AI などのロジックを両者で共通化する。

**最終目標:** `MonsterEntity` を `CreatureEntity` に完全吸収し、
モンスター固有データは `MonsterProfile` 構造体に分離する。

→ 現状 `MonsterEntity` クラスは既に削除済み。モンスターは
`CreatureEntity` インスタンスとして `monster_profile`
(`tl::optional<MonsterProfile>`) を伴って存在する。

### クラス階層（現状）

```
CreatureEntity  (基底クラス)  src/system/creature-entity.h
└── PlayerType               src/system/player-type-definition.h
```

モンスターは `CreatureEntity` を直接インスタンス化し、
`CreatureEntity::monster_profile` に `MonsterProfile`
（`src/system/monster-profile.h`）を詰めて使用する。

**`PlayerType` はデータメンバを一切持たない**（11 個の virtual override と 2 個の
static アクセサのみの薄い殻）。実測で `sizeof(PlayerType) == sizeof(CreatureEntity)`
（いずれも 2224 バイト）であり、コンストラクタも `= default`。よって
「`PlayerType` を軽量な `CreatureEntity` に置き換えて軽量化する」類の変更には
**一切の効果が無い**（`is_player()` が反転するぶんリスクだけが残る。提案 D6 参照）。

### 純粋仮想メソッド（必ず両クラスで実装）

| メソッド | 説明 |
|---|---|
| `get_current_hp()` | 現在 HP |
| `get_max_hp()` | 最大 HP |
| `is_valid()` | 生存中かどうか |
| `is_dead()` | 死亡しているか |
| `is_player()` | プレイヤーなら true |

### CreatureEntity が持つ主なフィールド（移動済み）

- 座標: `x`, `y`, `oldpx`, `oldpy`
- HP: `hp`, `maxhp`, `max_maxhp`, `hp_frac`
- MP: `current_mp`, `max_mp`, `current_mp_frac` (旧 `csp` / `msp` / `csp_frac`、提案 6 で改名)
- 能力値: `stat_cur[]`, `stat_max[]`, `stat_use[]` 等
- スキル: `skill_dis`, `skill_dev`, `skill_sav` 等
- タイムドエフェクト: `invuln`, `hero`, `oppose_fire` 等多数
- 経験値: `exp`, `max_exp`, `max_max_exp`, `exp_frac`
- 速度・エネルギー: `speed`, `energy_need`
- AC: `ac`, `to_a`
- レベル: `level`
- 名前: `name`

---

## コーディング規約

### 関数シグネチャ

```cpp
// NG: 古い形式（プレイヤーのみ）
void some_function(PlayerType *player_ptr);

// OK: 新しい形式（プレイヤー・モンスター共用）
void some_function(CreatureEntity &creature);
```

新規関数、または既存関数を修正する際は可能な限り `CreatureEntity &` を使うこと。

### 型キャスト・型分岐

型の分岐が必要な場合は `is_player()` で判定する：

```cpp
if (creature.is_player()) {
    auto &player = static_cast<PlayerType &>(creature);
    // プレイヤー固有の処理（class_specific_data 等にアクセスしたい場合など）
} else {
    // モンスター固有の処理
    auto &profile = creature.get_monster_profile(); // MonsterProfile
    // ...
}
```

`MonsterEntity` クラスは既に廃止済みのため、モンスター側は
`creature.get_monster_profile()` 経由で固有データ (`MonsterProfile`) に
アクセスする。`CreatureEntity` 基底からキャストする必要はない。

キャストは最小限に。可能な限り virtual メソッド (`is_confused()` /
`get_timed_effect()` / `is_pet()` 等) で処理すること。

### GCC ビルド注意事項

ヘッダファイルで `uint8_t` 等の固定幅整数型を使う場合は、`<cstdint>` を明示的にインクルードすること。
GCC は MSVC と異なり、他のヘッダ経由での暗黙インクルードに依存できない。

```cpp
// NG: <cstdint> なしで uint8_t を使うとGCCエラー
tl::optional<MonraceId> select_pit_nest_monrace_id(CreatureEntity &creature, uint8_t &sub_align, int boost);

// OK: <cstdint> を明示的にインクルード
#include <cstdint>
tl::optional<MonraceId> select_pit_nest_monrace_id(CreatureEntity &creature, uint8_t &sub_align, int boost);
```

### CI コンパイラ固有の注意事項

CI (`.github/workflows/pull-request-status-check.yml`) は **clang++-18 (`-stdlib=libc++`) /
clang++-18 (libstdc++) / g++-14 / MSVC** の 4 系統を回す。いずれも **C++23**
(`-std=c++23` / MSVC `stdcpp23`) + `-Werror` 相当なので、手元のコンパイラで通っても
CI だけで落ちるパターンがある。以下は実際に踏んだもの。

**内部の文字コードは UTF-8 に一本化済み** (変愚 #6140 相当)。日本語版の内部文字コードは
Unix 系・Windows 版とも UTF-8 だけで、**これまで仮に選べた EUC-JP・Shift_JIS のビルド構成と
その専用 CI ジョブ (`build_test_japanese_euc_internal` / MSVC の `Debug-SJIS`) は撤去済み**
(段階7 第1弾・hengband#6192 相当)。`--disable-utf8-internal` / `/p:BakabakabandUtf8Internal=false`
/ `-fexec-charset=euc-jp-ms` / `nkf` (旧 `src/gcc-wrap`) も廃止した。**本体コード・テスト・ヘッダに
残っていた `#ifdef EUC` / `#ifdef SJIS` の分岐と `UTF8` マクロも撤去済み** (本体 = hengband#6193 /
テスト = #6194 / マクロ = #6195 相当)。日本語版は `JP` のみを無条件に定義し、`UTF8` マクロは
もう存在しない (JP ⟹ UTF8 だったので `defined(UTF8)` は全て `defined(JP)` へ畳んだ)。文字コードに
関わるコード (多バイト文字処理・テストが期待するバイト列) を変えたら、UTF-8 の既定構成で確かめること
(EUC-JP・Shift_JIS ではもうビルドできない)。

**Windows 版の日本語版は内部文字コードが UTF-8** (hengband#6186 / #6189 相当)。日本語版は
`JP` を定義して文字列リテラルを UTF-8 のままビルドし (`UTF8` マクロは #6195 で撤去済み。MSVC の
実行文字セットは英語版・日本語版とも `/execution-charset:utf-8`)、
exe と ini はリポジトリのトップの `Bakabakaband.exe` / `Bakabakaband.INI`、中間ファイルとテストの
出力先は `<構成>`。日本語版 (`$(BakabakabandJapanese)`) では
`utf8-code-page.manifest` が ANSI コードページを UTF-8 にする。これは
**Windows 10 1903 以降でのみ有効**で、起動の初めに `GetACP() != CP_UTF8` なら起動を
断る。ini は A 版プロファイル API が CP932 と UTF-8 を取り違えないよう、`load_prefs()` で
`prepare_utf16_ini_file()` が **UTF-16LE (BOM 付き)** に一度だけ変換し、変換できなければ
`save_prefs()` は設定を保存しない。描画 (`term_text_win`) とキー入力 (`keypress_wm_char`、
サロゲートペア対応) とクリップボード (CF_UNICODETEXT) も UTF-8 構成に対応済み。
`src/main-win/` は Windows 専用で g++/clang/GDExtension ではビルドされないため、
これらの検証は MSVC CI のみ。**MSVC CI は UTF-8 の `Debug` 構成だけをビルド・テストする**
(旧 `Debug-SJIS` 行列は段階7 第1弾・hengband#6192 相当で撤去済み)。かつて `#ifdef SJIS` /
`#ifdef UTF8` で分岐していた Windows コード (MultiByteToWideChar での文字コード変換・描画・
ini ファイル等) は、マクロ撤去 (hengband#6195 相当) で UTF-8 経路へ一本化済み。
**起動時のロケールとコードページの判定は `StartupLocale` / `CodePageFailure`
(`main-win-startup-plan`) が決める** (hengband#6317 相当)。`UTF8` マクロ撤去後は
`ProcessSetup::prepare_locale()` が常に `StartupLocale(true)`、コードページ判定
`StartupRefusal::refuse_unsupported_code_page()` は `#ifdef JP` の日本語版専用。`main-win.cpp` にはエントリポイントだけがあり、起動の順は
`StartupSchedule`、各段階を実行するクラス (`ProcessSetup` 等) は `main-win-game-main.cpp` にある。
ウィンドウ手続き (`main-win-wndproc.cpp`) はメッセージの振り分けと終了処理だけを持ち、キー入力・
マウス選択・クリップボードは `main-win-window-input`、寸法・描画・BGM・サブウィンドウの表示は
`main-win-window-frame`、windows.h の型を使わない判定は `main-win-wndproc-decision` (テストあり) に
置く (hengband#6325 相当)。移行を終えたら行列から撤去する。

#### `std::ranges` の全面採用と range-v3 の撤去 (hengband#6217 相当)

**同梱していた range-v3 ライブラリ (`src/external-lib/include/{range,concepts,meta,std}` /
`module.modulemap`) を撤去し、全ての `ranges::` 使用を標準の `std::ranges` / `std::views`
へ移行済み。** あわせて:

- **C++ 標準を C++20 → C++23 に引き上げた** (`configure.ac` の
  `AX_CXX_COMPILE_STDCXX(23)` / MSVC props `stdcpp23`)。`std::ranges::to` /
  `std::ranges::contains` / `std::views::join_with` は C++23 の機能。
- **CI コンパイラを更新した**: 旧 clang++-15 (libc++) / clang++-14 は `std::ranges` の
  アルゴリズム・`std::ranges::to` を欠く (libc++-15 は `_LIBCPP_HAS_NO_INCOMPLETE_RANGES`
  で封印、libstdc++-13 も `std::ranges::to` 未収録) ため、両ジョブとも
  **clang++-18 (ubuntu-24.04)** へ上げた (libc++-18 / libstdc++-14 とも C++23 ranges 完備)。
  g++-14 (libstdc++-14) は据え置きで C++23 対応済み。

新規コードは `std::ranges::find` / `find_if` / `sort`、`std::views::filter` / `transform`、
`rng | std::ranges::to<std::vector>()` 等をそのまま使ってよい (`#include <ranges>` /
`<algorithm>` を明示)。**かつて libc++-15 制約で避けていた `std::ranges` アルゴリズム・
`std::advance` / `std::ranges::next` 等の制限は全て解消済み** (`z-rand.h` の
`random_access_range` 分岐も歴史的理由のまま残置で構わない)。

**range-v3 固有で std に等価名が無いものの置換**:

| range-v3 | std |
|---|---|
| `rng \| ranges::to_vector` | `rng \| std::ranges::to<std::vector>()` |
| `ranges::to<T>` (括弧なしの CPO) | `std::ranges::to<T>()` (呼び出し括弧が必須) |
| `ranges::views::cycle \| views::take(n)` | `std::views::iota(0, n) \| std::views::transform([](int i){ return i % size; })` |
| `ranges::views::remove_if(pred)` | `std::views::filter(述語の否定)` (`has_not` 等) |
| `ranges::views::join(delim)` (区切り結合) | `std::views::join_with(delim)` (C++23) |
| `namespace ranges { enable_view<T> = true; }` | `namespace std::ranges { enable_view<T> = true; }` |

**上流マージ時**: 上流も range-v3 撤去済み (`std::ranges` / `std::views` に統一) なので、
上流コードはそのまま取り込める。bakaba 側に残る `ranges::` (range-v3) 参照は無い。

#### ヘッダでの `std::numeric_limits<T>::max()` (MSVC)

**ヘッダ**に `std::numeric_limits<T>::max()` を素で書くと、`windows.h` を先に読んだ TU で
`max` が関数形式マクロとして展開され、`C4003` / `C2589` になる (MSVC ビルドは
`-warnAsError` なので即失敗)。**括弧で囲んで展開を抑止すること**。

```cpp
// NG: windows.h の後に読まれる TU で壊れる
if (total > std::numeric_limits<int>::max()) {

// OK: マクロ展開されない
if (total > (std::numeric_limits<int>::max)()) {
```

- `.cpp` は自身の include 順を制御できるので従来形のままでよい
  (`src/definitions-reader/` 等の既存コードは素で書いている)。
- vendor の `fmt` / `nlohmann` も同じ理由で括弧形を採っている。
  なお `src/external-lib/include/xoshiro.h` は素で書いているが、
  現行の include 経路では `windows.h` より先に読まれるため顕在化していない。

#### 素の値を並べる CTAD の `std::array` (MSVC)

`std::array` のテンプレート引数を省略 (CTAD) して**素の値を並べる**と、`std::array` 内部の
`_Elems` へのブレース省略にあたり **`C5246`** になる (`/Wall` + `-warnAsError` で
`C2220` に昇格して即失敗)。**型を明示して二重波括弧で書くこと**。

```cpp
// NG: C5246 '_Elems': サブオブジェクトの初期化は中かっこで囲む必要があります
constexpr std::array edges = { FloorEdge::NORTH, FloorEdge::SOUTH, FloorEdge::WEST, FloorEdge::EAST };

// OK: CTAD では二重波括弧が書けないので型を明記する
constexpr std::array<FloorEdge, 4> edges = { { FloorEdge::NORTH, FloorEdge::SOUTH, FloorEdge::WEST, FloorEdge::EAST } };
```

- **要素が関数呼出なら CTAD のままでよい**。`wizard/` のメニュー表 4 件
  (`debug_menu_table` 等) は要素が `std::make_tuple(...)` でブレース省略が起きないため
  警告は出ない (実コンパイルで確認済)。**引っかかるのは列挙値のような素の値を並べた場合だけ**。
- 二重波括弧の既存例は `src/artifact/random-art-misc.cpp` / `src/floor/geometry.h` 等。
- **テストプロジェクトも同じ `Bakabakaband.Common.props` を import している**ので、
  `src/test/` 側に同じ書き方があれば一緒に直すこと。

---

## 統合ロードマップ進捗

### Phase 1: 関数シグネチャの統一 ✅ 完了

`PlayerType *player_ptr` を引数に取る関数を `CreatureEntity &creature` に
変更する作業は完了済み。

- `PlayerType *player_ptr` 引数は `PlayerType::get_instance_ptr()` の
  静的アクセサ以外には存在しない
- `player_ptr` / `p_ptr` 識別子はローカル変数・クラスメンバ・doxygen
  コメントまで含めて全て `creature` / `creature_ptr` に統一済み

新規コードでは引き続き `CreatureEntity &creature` を基本形とすること。

### Phase 2: 状態チェックの仮想化 ✅ 完了

`is_confused()`, `is_stunned()`, `is_fearful()`, `is_invulnerable()`,
`is_blind()`, `is_paralyzed()`, `is_fast()`, `is_accelerated()`,
`is_decelerated()`, `is_blessed()`, `is_hero()`, `is_shero()`,
`is_asleep()` 等はすべて `CreatureEntity` の virtual メソッドとして
実装済み（`src/system/creature-entity.h`）。

旧 `is_hero(player_ptr)` / `is_blessed(creature)` 等の自由関数は削除済み
(13 個)。全ての呼出は `creature.is_hero()` 形式に移行済み。

### Phase 3: タイムドエフェクトの統一 ✅ 完了

全てのタイムドエフェクトは `CreatureEntity::timed_effects_map`
（`std::map<CreatureTimedEffect, TIME_EFFECT>`）に**単一管理**されている。

- 共通列挙型: `CreatureTimedEffect`（`src/system/creature-timed-effect-types.h`）
- 共通 API: `get_timed_effect(effect)` / `set_timed_effect(effect, value)`
  (virtual, プレイヤー・モンスター完全同一経路)
- プレイヤーの旧 41 個の直接 `TIME_EFFECT` フィールド (`hero` / `invuln` 等)
  および `word_recall` / `alter_reality` は削除済み
- モンスター側の旧 `MonsterProfile::mtimed` も削除済み
- 旧 `TimedEffects` オブジェクトおよび配下 9 簡易ヘルパクラス
  (`PlayerAcceleration` / `PlayerBlindness` / `PlayerConfusion` /
  `PlayerDeceleration` / `PlayerFear` / `PlayerHallucination` /
  `PlayerParalysis` / `PlayerPoison` / `PlayerProtection`) は
  **提案 5 完了で削除済み**。残る `PlayerStun` / `PlayerCut` は
  stateless static utility (`get_rank(short value)` 等) に変換済み
- 全セーブ/ロード・ステータスセッター等が統一 API 経由で動作

### Phase 4: ダメージ処理の完全統一 ✅ 完了

共通基盤は既に整備済み:

- `CreatureEntity::apply_raw_damage(damage)` が HP 減算と `on_take_hit()`
  呼出を行う共通プリミティブとして実装済み。`take_hit()` (プレイヤー経路)
  と `MonsterDamageProcessor::mon_take_hit()` (モンスター経路) の両方から
  呼ばれる
- `on_take_hit(damage)` / `on_death(cause)` は `CreatureEntity` の
  virtual フックとして実装済み。`PlayerType` が自身のセーブ・ゲームオーバー
  処理等をこれで行う（`src/player/player-damage.cpp`）

呼出経路は依然プレイヤー専用 (`take_hit`) とモンスター専用
(`MonsterDamageProcessor`) に分かれているが、これは両者の副次処理
（プレイヤー: ダメージタイプ別 autosave / インベントリ破壊 / モンスター:
死亡ドロップ / 経験値 / アライアンス更新）が本質的に異なるためで、
単一ディスパッチャにまとめても call site は型を分けて使い分ける必要がある。

**当初 `src/combat/damage-dispatcher.{h,cpp}` に薄いディスパッチャ関数
`apply_damage_to_creature()` を用意していたが、どの call site でも
自分の被害者型を既に把握しており利用されなかったため削除した。**
新規コードで被害者型が実行時に不定となるケース（稀）が発生した場合は、
`is_player()` で分岐して `take_hit()` / `MonsterDamageProcessor` を
呼び分けるのが現状の方針。

### Phase 5: AC・防御の統一 ✅ 完了

`get_ac()` は `CreatureEntity` の virtual メソッドとして既に実装済み
（`src/system/creature-entity.{h,cpp}`）。`ac + to_a` をベースに
モンスターの `NAKED` フラグ等も考慮する。

### Phase 6: フロアポインタの整理 ✅ 完了

`current_floor_ptr` は `CreatureEntity` の protected メンバに整理され、
アクセスは全て `get_floor()` / `set_floor()` virtual メソッド経由。
直接参照は残っていない。

---

## モンスター固有フィールドの扱い方針

モンスター固有フィールドは `MonsterProfile`
(`src/system/monster-profile.h`) に集約する方針。

### Phase 7: 汎用化できるフィールドを CreatureEntity に移動 ✅ 完了

| フィールド | 状況 |
|---|---|
| `cdis` | 既にテンポラリ化 (`Grid::calc_distance(...)` 経由のローカル変数) |
| `target_y`, `target_x` | `CreatureEntity::target`（`Pos2D`）として統合済み |
| `mflag` (ペット/フレンドリー等) | `is_pet()` / `is_friendly()` / `is_hostile()` を
  `CreatureEntity` の virtual メソッドとして提供、実体は `MonsterProfile::mflag2` |

### Phase 8: MonsterEntity の完全吸収 ✅ 完了

`MonsterEntity` クラスは削除済み。モンスターは `CreatureEntity` インスタンス
として生成され、固有データは `CreatureEntity::monster_profile`
(`tl::optional<MonsterProfile>`) に詰める。

```
// 現状
CreatureEntity
├── 共通フィールド（HP, 座標, 速度, 状態, timed_effects_map, ...）
├── std::shared_ptr<TimedEffects> timed_effects
│       (プレイヤー用 TimedEffects オブジェクト。stun / confusion 等の
│        高機能タイマー。モンスターでは nullptr)
└── tl::optional<MonsterProfile> monster_profile
        (モンスター固有データ: alliance_idx / mflag / smart /
         transform_* 等。提案 21 で全メンバ private 化済)
```

### Phase 9-32b: MonsterProfile + CreatureEntity アクセス API の整備 ✅ 完了

提案 9 系列 (read-side virtual)、提案 14-22 系列 (write-side virtual /
共通走査 API / 一括操作 / class 化)、提案 24-27b 系列 (CreatureEntity
直下フィールドの setter / 派生情報の自動計算化 / compound assignment
の OO 化)、提案 28-29 系列 (read getter 整備と完全 private 化) により、
モンスター状態への外部アクセスはほぼ全て `CreatureEntity` の virtual
API 経由に統一された。一部フィールド (r_idx / ap_r_idx / riding) は
完全 private 化されている。

- **提案 14 / 14b**: `find_nearest_creature` / `has_visible_creature` /
  `collect_creatures` で m_list 走査を集約
- **提案 15 / 15b / 18 / 20**: `mflag2` の has/set/reset/assign/clear/
  get_all/set_all を virtual 化
- **提案 16 / 20**: `mflag` (一時フラグ) を virtual 化
- **提案 9b / 17 / 19 / 22**: `alliance_idx`/`sub_align`/`parent_m_idx`/
  `smart`/`inventory`/`transform_*`/`suicide_countdown` (旧 `death_count`)/`r_idx`/`ap_r_idx`/
  `riding` の write-side virtual
- **提案 21**: `MonsterProfile` を class 化、全メンバ private 化、
  `friend` は `CreatureEntity` / `MonsterLoader50` / `MonsterWriter`
  の 3 つに限定
- **提案 24**: `age` / `ht` / `wt` / `prestige` 等の setter virtual
- **提案 25**: `inven_cnt` / `equip_cnt` フィールドを廃止し
  inventory[] から自動計算 (`get_inven_cnt()` / `get_equip_cnt()`)
- **提案 26**: `ambush_flag` / `food` / `town_num` / `level` の setter
  virtual
- **提案 27**: `max_plv` / `msp` / 経験値系 (exp / max_exp /
  max_max_exp) の setter virtual
- **提案 27b**: `au` (所持金) / `csp` (現在 MP) の set/add/sub/divide
  virtual。約 110 箇所の compound assignment (`+=` / `-=`) を OO 化
- **提案 28 / 28b**: `r_idx` / `ap_r_idx` / `riding` の getter virtual
  整備と全 read site (約 290 箇所、参照とポインタ経由両方) の getter
  経由化
- **提案 29**: `r_idx` / `ap_r_idx` / `riding` を CreatureEntity の
  private 化。CreatureEntity 直下フィールドの完全 private 化に成功
  した最初の例。これらフィールドへのアクセスは get_*() / set_*() /
  polymorph_to() / ride_monster() の virtual API 経由でのみ可能
- **提案 30**: 戦闘ボーナス (to_h_b / to_h_m / to_d_m / to_a) と
  能力値配列 (stat_max / stat_cur / stat_max_max / stat_use / stat_top /
  stat_add / stat_index) の setter virtual 整備、約 55 箇所 migration
- **提案 31**: 残り plain field 14 種 (au / csp / food / town_num /
  age / ht / wt / prestige / max_plv / msp / exp / max_exp /
  max_max_exp / ambush_flag) の getter virtual 整備と read site 約
  350 箇所の migration
- **提案 31b**: 能力値配列 `stat_*[]` (7 種) と戦闘ボーナス
  (`to_h_b` / `to_h_m` / `to_d_m` / `to_a` / `to_h[hand]` /
  `to_d[hand]`) の getter virtual 整備と read site 約 270 箇所の
  migration
- **提案 31c**: `level` read site 628 箇所を `get_level()` virtual
  経由に統一 (175 ファイル migration)
- **提案 32**: 安全な 7 フィールド (ambush_flag / prestige /
  max_max_exp / max_plv / to_h_b / to_h_m / to_d_m) を CreatureEntity
  の private 化。他クラス (ItemEntity / MonraceDefinition /
  ArtifactType / 等) と名前が衝突しないものに限定した縮小スコープ
- **提案 32b**: 残り 14 個の plain field (age / ht / wt / stat_*[] /
  max_exp / exp / msp / csp / town_num / level / au / food /
  to_h[] / to_d[]) を個別 fix で完全 private 化。**合計 37 フィールド
  が完全 private 化**に到達し、CreatureEntity のフィールドカプセル化
  は事実上最終形
- **提案 33**: ESP 系 15 個 + 装備集計系 19 個 + special_attack の合計
  35 個の BIT_FLAGS フィールドを private 化。`set_X(BIT_FLAGS)` setter,
  `get_X_flags()` getter (差分検出キャッシュ用), `add_special_attack(flag)`
  / `remove_special_attack(flag)` 等の compound assignment 用 virtual を
  整備し、約 70 箇所の write/read site を migration。**合計 private 化
  フィールド数: 37 → 72** (約 2 倍に到達)
- **提案 34**: 表示用既知値 5 個 (dis_to_h[2] / dis_to_h_b / dis_to_d[2]
  / dis_to_a / dis_ac) を private 化。`get_dis_X()` / `set_dis_X()`
  virtual を整備し、19 箇所の access site を migration。提案 30
  (to_h/d/a 本体) と対称な仕上げタスク。**合計 private 化フィールド数:
  72 → 77**
- **提案 35**: `is_player()` 分岐の削減を試みたが、コードベース調査
  の結果、機械的削減可能な冗長ガードは 1 サイトのみと判明 (現コード
  ベースの 83 サイトのうち約 63 は型契約を表す早期 return ガード、
  残りは真の振る舞い分岐)。`monster-attack-monster.cpp:365` の
  `if (creature.is_player() && ...) disturb(...)` を `disturb` 内部
  ガードに委ねる形に簡素化。さらなる削減は signature 変更
  (`bool foo(PlayerType &)`) が必要で別提案として扱う方針。
- **提案 41**: 呪文マスク 6 個 (spell_learned1/2 / spell_worked1/2 /
  spell_forgotten1/2) を private 化。realm_idx (0/1) と spell_id (0..31)
  ベースの virtual API 12 個を整備し、`is_realm1 ? *_1 : *_2` の
  三項演算子パターン 24 箇所を意図明示形 (`has_X_spell(realm, idx)`)
  に簡素化。savefile load/save の API も統一。**合計 private 化
  フィールド数: 77 → 83**
- **提案 39**: 装備派生キャッシュフィールド 11 個 (num_blow[2] / num_fire /
  to_m_chance / cur_lite / cumber_armor / cumber_glove / heavy_wield[2] /
  icky_wield[2] / icky_riding_wield[2] / riding_ryoute / monlite) を private
  化。get/set virtual 23 個を整備し、31 ファイルの read/write site を移行。
  メソッド名衝突回避のため `is_icky_wield[2]` → `icky_wield[2]`,
  `is_icky_riding_wield[2]` → `icky_riding_wield[2]` にフィールドをリネーム。
  `ac` は書込のみ `set_ac()` virtual に統一し、フィールドは public のまま
  残置 (io-dump で raw 値が JSON 出力されるため意味が異なる)。
  **合計 private 化フィールド数: 83 → 94**
- **提案 44**: 突然変異/呪い系フラグ 5 個 (`muta` / `trait` /
  `cursed` / `cursed_special` / `patron`) を private 化。23 個の virtual
  API (`has_mutation` / `add_mutation` / `remove_mutation` /
  `clear_mutations` / `set_mutations`、同様に trait / curse /
  curse_special) を整備し、29 ファイルで約 97 サイト
  (`muta` 52 + `trait` 2 + `cursed` 27 + `cursed_special` 4 +
  `patron` 12) の read/write を migration。`get_X_flags()` 系の
  const ref getter は savefile save 用に残置。**合計 private 化
  フィールド数: 94 → 99**
- **提案 40**: ペット関連フィールド 4 個 (`pet_extra_flags` /
  `pet_follow_distance` / `pet_t_m_idx` / `riding_t_m_idx`) を private
  化。11 個の virtual API (`has_pet_extra_flag` / `add_pet_extra_flag` /
  `remove_pet_extra_flag` / `get_pet_extra_flags` /
  `set_pet_extra_flags`、scalar 系の get/set) を整備し、19 ファイル
  約 102 サイトを migration。`(flags & MASK) != MASK` の全ビットセット
  セマンティクスは個別 `has_X()` 2 連検査に分解。さらにデッド
  フィールド `health_who` (宣言以外で未使用) を削除。
  **合計 private 化フィールド数: 99 → 103**
- **提案 42**: 旧差分検出キャッシュ `old_*` 系 12 個 (`old_lite` /
  `old_race1/2` / `old_realm` / `old_spells` / `old_cumber_armor/glove` /
  `old_heavy_wield[2]` / `old_heavy_shoot` / `old_icky_wield[2]` /
  `old_riding_wield[2]` / `old_riding_ryoute` / `old_monlite`) を private
  化。25 個の virtual API (`get_old_X()` / `set_old_X()`、bool 系は意図
  明示のため `was_X()` / `set_was_X()` 命名) を整備し、11 ファイル
  約 46 サイトを migration。さらにデッドフィールド `old_food_aux`
  (宣言以外で未使用) を削除。**合計 private 化フィールド数: 103 → 115**
- **提案 43**: 行動状態フラグ 14 個 (`action` / `running` / `resting` /
  `fired` (旧 `is_fired`) / `level_up_message` / `timewalk` / `now_damaged` /
  `playing` / `leaving` / `monk_notify_aux` / `teleport_town` / `yoiyami` /
  `sutemi` / `fishing_dir`) を private 化。28 個の virtual API (scalar 系は
  `get_X()` / `set_X()`、bool 系は意図明示のため `is_X()` / `has_X()` /
  `set_X()` 命名) を整備し、73 ファイル約 180 サイトを migration。
  メソッド名衝突回避のため `is_fired` フィールドを `fired` にリネーム。
  `.action` / `.running` / `.leaving` の他構造体での同名フィールドは慎重に
  除外。**合計 private 化フィールド数: 115 → 129**
- **提案 47**: その他小規模フィールド 6 個 (`dealt_damage` /
  `run_py` / `run_px` / `vanish_stairs_flag` / `suppress_multi_reward` /
  `tracking_bi_id`) を private 化。15 個の virtual API (scalar/bool 系の
  get/set、`dealt_damage` には `+=` パターン用 `add_dealt_damage(delta)`)
  を整備し、10 ファイル約 24 サイトを migration。さらにデッドフィールド
  `tval_xtra` (Unused、宣言以外で未使用) を削除。**合計 private 化
  フィールド数: 129 → 135**
- **提案 48**: 追加の小規模フィールド 6 個 (`tval_ammo` / `dtrap` /
  `autopick_autoregister` / `recall_dungeon` / `enchant_energy_need` /
  `energy_use`) を private 化。18 個の virtual API を整備し (ENERGY 系
  は compound assignment 用に `add_X/sub_X/mul_X/div_X` も整備)、25
  ファイル約 61 サイトを migration。`PlayerEnergy` ラッパークラスの
  内部実装も virtual API 経由に切替え、フィールド直接アクセスを完全
  排除。**合計 private 化フィールド数: 135 → 141**
- **提案 1/2**: プレイヤー専用フィールドのモンスター運用化基盤完了。
  種族 (`prace`) / 職業 (`pclass`) / 魔法領域 (`realm1` / `realm2` /
  `element_realm`) / パトロン (`patron`) / 変身形態 (`mimic_form`)
  の get/set virtual を追加。表示系の主要 access site 約 24 箇所を
  `creature.get_X()` 形式に migration。残約 177 直接 access は player
  専用 path で型契約済として残置 (機械的 sed の構造的価値が低いため)。
  モンスター個別運用 (種族や職業の付与) を実装する将来提案でこの
  基盤を利用可能。提案 2 (能力問合せ系 virtual の共通化) も提案 10/36
  / 30 / 31b / 32b / 33 等で実質完了。

今後の残作業としては、現在 `CreatureEntity` 直下に残存するプレイヤー
固有フィールド群（種族・職業・熟練度等）を、モンスターにも
共通で持たせて運用できる形に整備していく方針。プレイヤー専用構造体
（`PlayerProfile` のようなもの）に切り出してモンスターから隔離する
方向は取らない。

**残タスク詳細は [`docs/creature-entity-refactoring-roadmap.md`](docs/creature-entity-refactoring-roadmap.md) 参照。**
Phase 1-32b 完了後の継続提案（プレイヤー専用フィールドのクリーチャー
共通化、プレイヤー専用仮想メソッドの共通化、TimedEffects 二重管理
解消、戦闘ボーナス系の compound assignment 移行、その他フィールドの
read 側アクセサ化と private 化等）を同書で管理する。
新規の統合作業に着手する際は先に同書を参照し、作業完了後は同書と
本ファイルの両方に進捗を反映すること。

**移行しない（モンスター種族定義側に残す）フィールド:**

| フィールド | 残す場所 |
|---|---|
| `sub_align` | モンスター種族定義（`MonraceDefinition`）に近い概念 |
| `mtimed` | `MonsterProfile` 内 |
| `mflag`, `mflag2` | `MonsterProfile` 内 |
| `hold_o_idx_list` | `MonsterProfile` 内 |
| `alliance_idx` | `MonsterProfile` 内 |
| `smart` | `MonsterProfile` 内 |
| `parent_m_idx` | `MonsterProfile` 内 |
| `transform_r_idx` 等 | `MonsterProfile` 内 |

---

## bakabakaband 独自仕様 (CreatureEntity 統合派生)

### モンスター能力値補正 (`stat_modifiers`)

`MonraceDefinition` に `std::array<tl::optional<int>, A_MAX> stat_modifiers` を持ち、
JSON `lib/edit/MonraceDefinitions.jsonc` で個別モンスターの 6 能力値補正値を指定できる。

```jsonc
"stat_modifiers": { "STR": -3, "INT": -5, "WIS": -2, "DEX": -4, "CON": -1, "CHR": -2 }
```

各値は表示単位 (1 = +1.0 = 内部 10 単位)、`-40〜+40` の範囲。適用は
`place_monster_one()` 内の `apply_monrace_stat_modifiers()` が行い、chameleon 判定後の
`new_monrace` を参照して `stat_max/stat_cur/stat_use` を更新（`stat_max_max` は必要に
応じて拡張）、最終的に `[STAT_MIN_VALUE, STAT_MAX_VALUE]` = `[30, 2000]`
(表示 3.0〜200.0) にクランプする。

**JSON で指定の無い能力値には種族レベル比例の既定補正が入る**
(`CreatureEntity::DEFAULT_STAT_MODIFIER_PER_LEVEL`)。既定係数 1 は
「表示単位で `monrace.level` × 1.0」を意味し、Lv40 のモンスターは指定の無い
全能力値が +40.0 される。モンスターの素のロールはプレイヤーと同じ 8.0〜17.0 しか
出ないため、格上のモンスターでも能力値だけは新米冒険者並みという不自然さを
解消する狙い。バランス調整はこの定数で行う。

- 波及先: CON → 最大HP (`calc_max_hp_con_bonus`)、INT → 最大MP
  (`calc_creature_mana`)、CHR → 所持金 (`get_money_for_creature`)。
  STR/DEX/WIS は C2 opt-in (`applies_stat_combat_bonus`) の戦闘反映で効く。
  実データでの最大HP は Lv10 以上の帯で概ね 1.25〜1.8 倍になる。
- **既定補正は「指定の無い能力値」にのみ入る**ため、JSON で明示指定した能力値は
  レベルスケールしない。一部だけ指定した個体では、指定した能力値の方が指定の無い
  能力値より低くなる逆転が起きる (例: エルダー・マインドフレイヤー Lv35 は
  `INT +5` / `WIS +3` の指定により INT 21.0 / WIS 16.0 に留まり、指定の無い
  STR/DEX/CON/CHR は 45〜49 になる)。該当は全 6 能力値指定の 16 体と部分指定の
  33 体。レベルスケールさせたい個体は指定を外すこと。
- 適用は `CreatureEntity::apply_monrace_stat_modifiers(monrace)` に集約し、
  **敵としての生成 (`place_monster_one`) とモンスターとしてのゲーム開始
  (`player_birth_as_monster`) の双方から同じ式で呼ぶ**。後者では
  `get_max_stats()` が `stat_max_max` を 25.0〜31.0 に引き直して `stat_max` を
  そこへ切り詰めるため、**`get_max_stats()` より後**に適用して補正が消えない
  ようにしている (補正後の値まで `stat_max_max` を引き上げる点は敵生成と同じ)。
  プレイヤーの最大HPは `update_creature()` → `update_max_hitpoints()` が
  能力値確定後に算出するため、CON 補正はそのまま反映される
  (実測: 黒衣の騎士『アシュラム』 Lv40 で開始 → 全能力値 49.0〜57.0 /
  プレイヤーレベル 20 / CON 56.0 が最大HPへ +400)。

街の `WILD_TOWN` フラグ付き `t` 系人間モンスター 44 体には負の補正値が一括付与済み
(`fewer monsters... but tougher` ではなく flavor 重視のバランス)。これらは Lv0 が
中心のため既定補正もほぼ 0 で、従来どおりの弱さを保つ。

### モンスター能力値の固定指定 (`fixed_stats`)

`stat_modifiers` がロール結果への加算なのに対し、`fixed_stats` は**生成時の能力値そのもの**を
表示単位 (3.0〜200.0、0.1 刻み) で指定する。

```jsonc
"fixed_stats": { "STR": 12.0, "INT": 12.0, "WIS": 12.0, "DEX": 12.0, "CON": 12.0, "CHR": 12.0 }
```

- 指定した能力値では、ロール結果・`stat_modifiers`・種族レベル比例の既定補正をいずれも使わない。
  キーごとに独立で、省略した能力値は従来どおり。未知のキーは読込時エラー。
- 適用は `CreatureEntity::apply_monrace_stat_modifiers()` なので、敵としての生成と
  モンスターとしてのゲーム開始の双方に効く。後段の材質・突然変異の補正は固定値に加算される。
- **適用済み**: 「見習〜」の 16 体 (全能力 12.0)。

### UNIQUE モンスターの個体名

UNIQUE フラグ付きモンスターは生成時に `creature.name = monrace.name.string()` で
種族名を個体名フィールドに自動セット。これにより:

- `CreatureEntity::name` が ペットのニックネームと UNIQUE の個体名の双方で同形管理
- `creature.is_named()` が UNIQUE でも true を返す (floor-leaver の保存判定で活用)
- `monster_desc()` は UNIQUE 表示が「X「X」」とならないよう、`monster.name == monrace.name`
  なら "called" 表記を抑止

### HP/MP 自然回復計算の統一

`compute_regen_amount(CreatureEntity &)` (`src/hpmp/hp-mp-regenerator.cpp`) が
プレイヤー基準の自然回復係数を算出する共通ヘルパ:

- `PY_REGEN_NORMAL` を起点に、満腹度・スタンス・呪い・ミュータント体質などは
  `is_player()` ガードで適用
- 再生種族フラグ・毒・切り傷・行動・地形衛生はプレイヤー/モンスター共通

`process_player_hp_mp` (10 ターン毎) と `regenerate_monsters` (100 ターン毎、内部で 10
スケールアップ) の両方で同じ計算式を使用。さらに `c` ステータス画面 (`display_player`)
の `ENTRY_HP_REGEN`/`ENTRY_MP_REGEN` 表示もモンスター inspect 時に同じ式で表示される。

### 状態メッセージ seam (`notify_self`) — 提案 D2

状態異常・バフ setter 群（`BadStatusSetter` / `buff-setter.cpp`）や回復処理は本体が
既に `CreatureEntity &` の共通プリミティブのみで書かれており、モンスターにも適用できる。
唯一の障壁だった「2 人称メッセージの直書き」を `CreatureEntity::notify_self()` seam に
逃がしてある。

```cpp
// 3 人称文が意味を持たないプレイヤー固有処理 (構えの崩れ・青魔法の学習中断等)
creature.notify_self(_("型が崩れた。", "You lose your stance."));

// プレイヤー・モンスター双方に意味がある状態変化
creature.notify_self(_("あなたは混乱した！", "You are confused!"),
    _("%s^は混乱したようだ。", "%s^ seems confused."));
```

| 呼出形 | プレイヤー | モンスター |
|---|---|---|
| `notify_self(message)` | `msg_print(message)` | 無表示 |
| `notify_self(message, others_format)` | `msg_print(message)`（1 引数版と同一） | **視認時のみ** `others_format` に `monster_desc()` の名前を埋めて表示 |

- `others_format` は `"%s^"` 書式（`^` は先頭大文字化）。新規の 3 人称文は
  `effect-monster-oldies.cpp` / `mspell-status.cpp` の既存モンスター向け文言に
  語調を合わせること。
- 朦朧・切り傷のようにランク依存の文言は
  `PlayerStun::get_stun_mes_others()` / `PlayerCut::get_cut_mes_others()`
  （既存の `get_stun_mes` / `get_cut_mes` と対になる static）を使う。
- **上流マージ時**: setter 内の `msg_print(_("あなたは…", "You …"))` は
  `notify_self(...)` へ載せ替えること（プレイヤー挙動は完全に同一）。

### テレポートの統一プリミティブ (`teleport_creature`) — 提案 D3

テレポートの移動先選定アルゴリズムはプレイヤー（候補全列挙から一様抽選）と
モンスター（乱数散布のリトライ）で本質的に異なり、1 本化すると乱数消費列と
移動先分布が変わってしまう。そのため**アルゴリズムは統合せず、対象の型で既存実装へ
振り分ける薄いディスパッチャ**を用意している（`spell-kind/spells-teleport.h`）。

```cpp
bool teleport_creature(CreatureEntity &target, POSITION dis, teleport_flags mode);
void teleport_creature_to(CreatureEntity &target, const Pos2D &pos, teleport_flags mode);
```

| 対象 | 委譲先 |
|---|---|
| プレイヤー | `teleport_player()` / `teleport_player_to()` |
| モンスター | `teleport_away()` / `teleport_monster_to()`（subject は常に `PlayerType::get_instance()`、m_idx は `target.get_self_m_idx()`） |

- **被対象の型が実行時に不定な処理**（`apply_nexus` / 突然変異の RTELEPORT 等）は
  これを使うこと。型が確定している call site は従来どおり個別関数を直接呼んでよい。
- `teleport_player()` は提案 D3 で `void` → `bool`（`teleport_player_aux()` の結果を
  伝播）に変更済み。
- `teleport_level(subject, m_idx)` の第 1 引数は**視点となるプレイヤー**、第 2 引数が
  対象（`0` でプレイヤー自身）。元々モンスター対象を扱えるので統一プリミティブは不要。

### 最大HP算出の統一 (`maxhp` / `max_maxhp` の意味統一)

プレイヤーとモンスターの最大HP算出を観点ごとに `CreatureEntity` の共通メソッドへ
集約している。各補正は **プレイヤー (`update_max_hitpoints`) とモンスター生成
(`place_monster_one`) の両経路から同一メソッドを呼ぶ**ことで一致させる。

- `calc_max_hp_con_bonus()`: CON(耐久)補正 `(adj_con_mhp[idx] - 128) * level / 4`。
  索引は `stat_value_to_table_index()` で配列範囲にクランプ (モンスターは
  `stat_index[]` を計算しないため `stat_use` から都度算出)。
- `calc_min_max_hp()`: 最大HP下限 `level + 1`。
- `calc_max_hp_status_bonus()`: 一時状態補正 (英雄化/狂戦士化/つよし/呪術)。
  HEX はプレイヤー専用だが `SpellHex(monster)` は安全に常時 false。

**`maxhp` / `max_maxhp` の意味は以下に統一済み (プレイヤー・モンスター共通):**

| フィールド | 意味 |
|---|---|
| `max_maxhp` | 本来の最大HP (一時減少前のキャップ)。経験値計算・dealt_damage 上限・捕獲判定など一時減少に左右されるべきでない処理が参照。getter は `get_max_maxhp()` |
| `maxhp` | 現在の最大HP (一時減少を反映した実効値)。HP回復上限・被ダメージ・表示はこちら。getter は `get_max_hp()` |

旧来プレイヤーの `max_maxhp` は未設定 (0) だったが、本統一で
`update_max_hitpoints` が `set_max_hp(mhp)` を呼び **プレイヤーでも `max_maxhp` を
本来の最大HPとして維持**するようになった (プレイヤー専用 `on_take_hit` を持つため
従来も実害は無かったが、意味が一貫した)。

**拡張点 (将来の「最大HP一時減少」ステータス異常):**

- `get_maxhp_reduction()` (virtual, 既定 0): 一時的な最大HP減少量を返す拡張シーム。
- `set_max_hp(full)`: `max_maxhp = full` を確定し `refresh_max_hp()` を呼ぶ唯一の窓口。
- `refresh_max_hp()`: `maxhp = max(1, max_maxhp - get_maxhp_reduction())` を反映し、
  現在HPが超過していれば切り詰める。減少量が変化したら呼ぶ。

将来「最大HP一時減少」異常を追加する際は、減少量を `get_maxhp_reduction()` が
返すようにし (時限効果等から算出)、変化時に `refresh_max_hp()` を呼ぶだけで
プレイヤー・モンスター双方に反映される。`maxhp = max_maxhp` の直接代入
(polymorph/floor 変更/捕獲復元等の全回復リセット系) は現状 `reduction == 0` で
等価のため残置しているが、動的減少を導入する場合はこれらも `refresh_max_hp()`
経由に切り替えること。

#### レベル別HPテーブル (`hp_table[]`) と敵モンスターHPのテーブル式

プレイヤーとモンスターの基礎最大HPは `CreatureEntity::hp_table[PY_MAX_LEVEL]`
(旧 `player_hp`、レベル別累積HPテーブル) を共通の土台とする。

- `roll_hp_table()`: **プレイヤー (および `player_birth_as_monster` のモンスター運用)**
  用のローラー。Lv1 = `hit_dice.maxroll()` + 3 ロール、以降は各レベルで `hit_dice`
  を 1 回ずつ累積する前方加重型。`hit_dice` は職業・種族由来の per-level ダイス。
  最終レベルHPが期待値の 75〜125% に収まるまで振り直す。`roll_hitdice()` (spell)
  から呼ばれ、プレイヤー固有の UI 更新 (体力ランク / 再描画) はそちらに残す。
- **モンスターとしてのプレイの基礎最大HPは「プレイヤー式」と「敵として生成した場合の式」の
  大きい方** (#9695)。`update_max_hitpoints()` が `hp_table[level-1]` と
  `calc_monrace_base_max_hp(level)` の `max` を採る。後者は種族定義の `hit_dice` から
  `roll_monster_hp_table()` と同じ較正の per-level ダイス (`hit_point_per_level` 指定が
  あればそれ) を level 回累積した**期待値** (FORCE_MAXHP なら最大値の按分) で、乱数を
  使わないのでセーブデータに状態を持たない。`player_birth_as_monster` は `hit_dice` を
  種族定義のものにするが、直後の `get_extra()` がプレイヤー式 (種族 + 職業 + 性格) で
  上書きするため、種族定義の `hit_dice` を直接読む。CON 補正・職業補正 (ソーサラー /
  バーサーカー)・状態補正は従来どおりこの後段で掛かる。生成時のサイズ補正 (巨大 ×3 等) は
  生成ごとの乱数なので含めない。通常のプレイヤー (`r_idx == PLAYER`) は 0 を返し従来どおり。
  - **これは意図的なバランス変更 (強化)**。低レベルの種族はプレイヤー式の方が大きいことが多く
    従来どおりだが、高レベルの種族ほど強化される。実測 (開始時の最大HP、旧 → 新):
    洞窟オーク (Lv7) 86 → 84 (プレイヤー式のまま、差はロール) /
    ヤング・ブルー・ドラゴン (Lv25) 314 → 474 / 黒衣の騎士『アシュラム』(Lv40) 595 → 1920 /
    グレート・バイル・ワイアーム (Lv64) 1404 → 6016。
  - レベルアップ時も同じ式で再計算されるので、プレイヤー式を上回る種族は 1 レベルごとに
    per-level ダイスの期待値ずつ伸びる。
  - **例外として `FIXED_HP` フラグを持つ種族は最大HPを固定する** (#9647)。種族の `hit_dice` の
    期待値 (`floored_expected_value()`、`FORCE_MAXHP` なら最大値、下限 1) で、**レベル・CON 補正・
    職業補正・一時状態補正のいずれにも依らず常に同じ値**になる (`calc_fixed_max_hitpoints()`)。
    はぐれメタルのように「打たれ弱さ」そのものが種族の特徴である極端な種族用。
    **効くのはモンスターとしてのプレイだけ**で、敵として生成した個体の HP は従来どおり
    (`has_monster_fixed_hp_as_player()` が `is_playing_as_monster()` を見る)。
    付与済み: はぐれメタル (871, `3d2` → 4) / クリスタル・キューブ (1163, `1d3` → 2)。
    実測: はぐれメタルで開始して Lv40 → Lv60 に上げても最大HP 4 のまま (旧 1763)。
    トークンは `monrace_misc_flags` の `"FIXED_HP"` (`MonsterMiscType::FIXED_HP`、末尾追加)。
    `RESIST_ALL` を持つ他の種族 (『ひで』1356 / 中性子ゴーレム 1378 / キャシャリン『磯部強』1703 /
    否定の壁 1893) には付けていないので、それらは上の「大きい方」の規則に従う。
- `roll_monster_hp_table(force_max)`: **敵モンスター生成 (`place_monster_one`)** 用の
  ローラー。モンスター種族の `hit_dice` は「全HPの単発ロール」スケールなので、その
  per-level ダイス (1 レベルあたりHPダイス) を L レベル分累積して
  `hp_table[0..L-1]` を埋め `hp_table[L-1]` を返す。`L = get_level() =
  monrace.level/2`、`[1, PY_MAX_LEVEL]` にクランプ。FORCE_MAXHP は各レベル
  最大値で累積する。プレイヤー用 `roll_hp_table()` の前方加重 (Lv1 maxroll +
  3 ロール) は敵HPのスケールを膨らませるため**用いない**。

  per-level ダイスの決定 (提案: 段階移行 第 2 段):
  - **JSON 明示指定優先**: `MonraceDefinition::hit_dice_per_level`
    (JSON キー `"hit_point_per_level"`, 形式 `"ndY"`, 任意) が指定されていれば
    それをそのまま per-level ダイスに使う。アンバランスな個体の手動調節用。
  - **未指定時の既定値**: 旧 HP ダイス `hit_dice` (= `XdY`) から算出する。
    **面数は旧 `Y` を維持**し、ダイス数を期待値保存で較正する:
    `n = round(X / L)` (最低 `1dY`)。`E[n d Y] * L = X*(Y+1)/2` (旧単発ロール
    期待値) に一致させる狙い。

  - サイズ補正 (`is_huge()`/`is_large()` 等)・CON 補正 (`calc_max_hp_con_bonus()`)・
    状態補正 (`calc_max_hp_status_bonus()`)・nightmare 倍化・`MONSTER_MAXHP` クランプ
    は従来通りこの基礎HPの**後段で**乗算/加算する (一切変更なし)。
  - `calc_min_max_hp()` (= `level+1`) の下限クランプも従来通り後段で効く。

  **段階移行ステータス:**
  - **第 1 段 (完了)**: スケール保存=バランス不変で算出経路をテーブル式に統一。
    per-level ダイスは `1d s` (`s = round(X*(Y+1)/L) - 1`) を内部算出していた
    (全パイプライン検証で new/old 最終HP比 平均 1.00 / 中央値 1.00 /
    99.4% が ±10% 以内 / 1.3 倍超ゼロ)。
  - **第 2 段 (完了, 当節)**: per-level ダイスを JSON データ駆動化。既定値の
    面数を旧 `Y` に統一 (`n d Y`, `n = round(X/L)`) し、`"hit_point_per_level"`
    で個別上書き可能にした。**この既定式は第 1 段の `1d s` とは分布が異なり、
    面数 `Y` を維持する都合上、高 `Y`・低 `X` の個体 (例: `3d800` のドラゴン) は
    HP が膨張する** (全 2,300 種中 152 体が 1.5 倍超、最大 8 倍)。これらの
    アンバランス個体は `"hit_point_per_level"` で手動調節する方針。
  - **第 3 段 (完了, groundwork)**: モンスターのレベルアップに伴う HP 成長機構。
    `grow_hp_table_to_level(new_level)` が `hp_table[]` を生成時の添字より上へ
    (旧レベル→新レベルまで) per-level ダイスで累積し、基礎HP増分と CON 補正増分を
    現在の最大HPに**加算**する (生成時 1 回限りのサイズ補正乱数倍率は成長分には
    乗じない加算的成長)。per-level ダイスは `make_monster_per_level_die()` に共通化し、
    既定値の較正レベルを種族本来のレベル (`monrace.level/2`) で固定して反復成長でも
    ダイスが変動しないようにした。`set_level()` で実効レベルも更新する。
    **実際のレベルアップ発火は wizard デバッグコマンド `L`
    (`wiz_level_up_target_monster`) のみ**で、通常プレイのゲームバランスは不変。
    あわせて進化 (`monster_gain_exp`) 時の最大HP再計算も `roll_monster_hp_table()`
    のテーブル式に統一した (従来は単発ロールのままだった整合性修正)。
    モンスターの `hp_table[]` 自体は savefile 非保存だが、成長後の `max_maxhp` /
    `level` は creature-common で保存されるため成長結果は永続する。
  - **第 4 段 (完了, 実ゲーム発火・バランス変更)**: モンスターが戦闘で得た経験値で
    実際にレベルアップ (HP成長) するようにした。`monster_gain_exp()`
    (モンスターが他クリーチャーを撃破した時に発火) を拡張:
    - 従来 `next_exp == 0` (進化先なし) のモンスターは経験値を一切得なかったが、
      このゲートを進化処理の直前へ移し、**全モンスターが経験値を蓄積**するようにした。
    - 経験値加算後に `try_monster_level_up()` を呼ぶ。種族本来のレベル
      `base = monrace.level/2` を基準に、蓄積経験値が自種族の殺害時経験値
      `mexp` の整数倍に達するごとに 1 レベル成長し、`grow_hp_table_to_level()` で
      HP を伸ばす。**成長量は `base` レベル分まで** (実効レベル・HPは最大で約 2 倍)
      に制限して暴走を防ぐ。カメレオンは従来通り除外。
    - 進化を持つモンスターは進化前 (`exp < next_exp`) の間レベルアップし、進化時に
      `set_level(0)` で実効レベルを進化後種族の基準へリセットする (exp も 0 リセット)。
    - **ペース** (実データ約 2,200 種): 地下で同格を撃破し続けた場合、中央値で
      約 2 体ごとに +1 レベル、上限 (レベル 2 倍) 到達まで中央値約 17 体。主に
      ピット/増殖/召喚での同士討ち時に顕在化する有界な強化。
    - **チューニング**: 成長ペースは `try_monster_level_up()` の `exp_unit`
      (既定 `max(1, mexp)`) で調整可能。成長上限は `base_level` の係数で調整可能。
  - **今後の段**: モンスター `hp_table[]` の savefile 保存等。**注:** 当初
    「進行中の exp は非保存」としていたが、creature-common シリアライザ統合 (v52)
    により `exp` / `max_exp` / `max_max_exp` / `exp_frac` / `level` / `max_maxhp` は
    **既に保存済**（`creature-common-writer.cpp` 経由）。未保存はレベル別累積 HP の
    ロール履歴 `hp_table[]` のみで、`max_maxhp` / `level` が保存されるため成長結果
    自体は永続する（ロード後の再レベルアップは HP を再ロールするが最終値は同等）。

### `psex` の SEX_NONE

`player_sex::SEX_NONE = 4` (MAX_SEXES = 5) が追加され、`init_monster_profile()` で
モンスター生成途中の中間値として `psex = SEX_NONE` に明示初期化される。
`one_monster_placer` が `kind_flags` の MALE/FEMALE から確定値を上書きする。
`get_sex_info()` は範囲外の値を SEX_NONE にフォールバック。

`get_psex()` / `get_ppersonality()` は `CreatureEntity` の virtual アクセサ
(将来モンスター固有のオーバーライド余地)。

### モンスターの年齢・身長・体重 (`get_ahw`)

**種族が定まっているモンスターは、プレイヤーと同じ式で年齢・身長・体重を無作為に決める**
(`get_ahw()`、`src/birth/birth-body-spec.cpp`)。呼出は敵としての生成
(`place_monster_one()`) とモンスターとしてのゲーム開始 (`player_birth_as_monster()`) の 2 箇所と、
進化 (`monster_gain_exp()`) でプレイヤー種族が変わったとき。

- 「種族が定まっている」= `CreatureEntity::race` が非 null。`kind_flags` から対応する
  プレイヤー種族が引けた個体 (`initialize_equivalent_player_races()`。オーク → オーク、
  ハウンド → 犬 等) と、JSON `player_race` (C1) で固定指定された個体が該当する。
  種族が引けない個体 (ドラゴン・ダークエルフ等) は従来どおり 0 のままで、`c` の画面では `----`。
- **`assign_fixed_player_race_and_class()` は `race` ポインタも指定種族へ揃える**。
  以前は `prace` だけを書き換えて `race` は `kind_flags` 由来の種族のまま食い違っていた
  (`CreatureRace` は `prace` を読むので能力・耐性の判定は元から指定種族どおり)。
  **職業も同じく `pclass_ref` を指定職業へ揃える**。以前は `pclass` だけを書き換えて
  `pclass_ref` が職業フラグ由来 (フラグが無ければ null) のままで、敵を `c` で調べると
  職業が「なし」と出ていた (セーブ/ロード後は `pclass` から引き直すので正しかった)。
- 体格の基準は性別で選ぶ: 男性・女性はそれぞれの値、**両性は男女どちらかを無作為に、
  無性・未設定は男女の中間値**。以前は男女以外を扱わず、無性の個体
  (およびプレイヤーの両性・無性) は身長・体重が 0 のままだった。
- **身長・体重は 1 以上に切り上げる**。小柄な種族 (猫: 男女中間で身長 19±4 / 体重 7±12) では
  正規分布の裾で 0 以下が出うるため。男性の猫でも起こりうる、以前からの問題でもあった。
- 年齢はモンスターの能力に一切影響しない (表示とダンプのみ)。`c` の画面は年齢が 0 より
  大きければ表示する (以前はモンスターの年齢を常に `----` にしていた)。
- 実測: 洞窟オーク 15才 / 170cm / 69kg、エナジー・ハウンド (犬・無性) 4才 / 55cm / 9kg、
  ブランドの息子『リナルド』(`player_race: AMBERITE`) 62才 / 185cm / 77kg。

### モンスターの性格指定 (`personality`)

`MonraceDefinition` に `player_personality_type personality`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で個別モンスターの性格を固定指定できる。

```jsonc
"personality": "LUCKY"
```

指定可能なトークンは `monrace_personality`
(`src/definitions-reader/monrace-tokens-table.cpp`) を参照:
`ORDINARY` / `MIGHTY` / `SHREWD` / `PIOUS` / `NIMBLE` / `FEARLESS` /
`COMBAT` / `LAZY` / `SEXY` / `LUCKY` / `PATIENT` / `MUNCHKIN` /
`CHARGEMAN` / `TOUGH` / `SUSHI_EATER` / `MESUGAKI`。

- 未指定 (キー省略 = `PERSONALITY_NONE`) の場合は従来通り。モンスター生成時は
  `CreatureEntity::assign_random_personality()` でランダム (いかさま除外)、
  プレイヤー運用開始時は対話選択。
- 指定がある場合は**常にその性格が適用**される。モンスター生成
  (`assign_random_personality()` 内の固定指定チェック) でも、プレイヤー運用
  開始 (`apply_monrace_personality()` で対話選択をスキップ) でも同一。
- 性格適用は `CreatureEntity::set_personality(player_personality_type)` に集約。

#### 無作為に振る性格の希少度 (`player_personality::rarity`)

固定指定の無いモンスターへ性格を無作為に振るとき (`assign_random_personality()`)、
**性格テーブル (`personality_info`、`src/player/player-personality.cpp`) の `rarity` の逆数で
重み付けして抽選する**。重みは `PERSONALITY_RARITY_WEIGHT_BASE / rarity` (= `100 / rarity`、下限 1) で、
モンスター種族の出現テーブル・クリーチャーパーティと同じ換算 (`calc_personality_random_weight()`)。
抽選は `ProbabilityTable` で、性別制限 (`is_personality_allowed_for_sex()`) に合わない性格は候補に入れない。

| 希少度 | 性格 | 性別制限なしの個体での確率 |
|---|---|---|
| 1 | ふつう | 18.3% |
| 2 | ちからじまん / きれもの / しあわせもの / すばしっこい / いのちしらず / コンバット / なまけもの / がまんづよい | 各 9.2% |
| 3 | タフな | 6.1% |
| 5 | セクシーギャル (女性) / メスガキ (女性) / ラッキーマン (男性) | 性別が合う個体のみ |
| 10 | チャージマン | 1.8% |
| 50 | 寿司を食べないと死ぬ | 0.4% |
| 0 | いかさま / なし (無心) | 選ばれない |

- **希少度 0 は無作為には選ばれない**。以前の `k == PERSONALITY_MUNCHKIN` の直書きの除外はこれに置き換えた。
  「なし」(`PERSONALITY_EMPTY`) は `MAX_SELECTABLE_PERSONALITIES` の外なので元から抽選対象外
  (`EMPTY_MIND` の個体だけが充てられる)。
- **これは意図的なバランス変更**。以前は選べる性格から一様 (各 7% 前後) で、能力値補正が
  いかさま並みの「寿司を食べないと死ぬ」も同じ確率で出ていた。調整はテーブルの `rarity` 列で行う。
- **プレイヤーの性格選択には影響しない** (対話選択・`player_birth_as_monster` の固定指定とも無関係)。
- 重みの規則は `src/test/player/test-personality-sex-restriction.cpp` で検証している。

#### 施設での性格変更 (`change_personality`) — #3208

辺境の地の生体研究所 (メリンライト) で、大金を払って性格を変えられる (`src/market/building-personality.{h,cpp}`、施設の動作番号 `BACT_CHANGE_PERSONALITY` = 62)。
料金は街のデータ (`lib/edit/towns/01_Outpost_Full.txt` の `B:12:A:4`) の 500000 (研究所の所有者にあたる種族は 100000)。

- **後天的に得られない性格**: いかさま・なまけもの・寿司を食べないと死ぬ・なし (無心) と、性別の合わない性格 (`can_acquire_personality()`)。
- **変えられない性格**: いかさま・なまけもの・なし (`can_abandon_personality()`)。いかさまは初期所持金が 10000000 あり、変えるとスコアの扱いも変わってしまうため。
- 能力値・技能は性格から都度計算される。HP はダイスの面数だけ性格の差で変え、レベル別 HP テーブルを同じ比率で伸縮する (振り直しに使えないようにするため)。
- ラッキーマンになると突然変異の黒いオーラ (`BAD_LUCK`) は消える (ラッキーマンはこの突然変異を得られないため)。

### モンスターの種族・職業指定 (`player_race` / `player_class`) — 提案 C1

`MonraceDefinition` に `PlayerRaceType player_race` / `PlayerClassType player_class`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で個別モンスターにプレイヤー種族・職業を
固定指定できる。CreatureEntity 統合の C トラック（モンスターへのプレイヤー機能
付与）の第 1 弾で、**JSON オプトイン方式**（既定バランス不変・指定個体のみ）。

```jsonc
"player_race": "HIGH_ELF",
"player_class": "MAGE"
```

**モンスターごとのプレイヤー種族は `player_race` で決める** (方針)。
- 指定があれば、敵としての生成・モンスターとしてのゲーム開始の双方でその種族になる。
  指定が無ければ従来どおり kind_flags から決める (敵側は `initialize_equivalent_player_races()`、
  開始時は `determine_player_race_from_monrace()`)。
- **敵が進化したときも、進化後の種族で決め直す** (`CreatureEntity::refresh_player_race_from_monrace()`、
  `monster_gain_exp()` から呼ぶ)。規則は生成時と同じ (kind_flags から決め、`player_race` があればそれを優先)。
  種族が変わったら年齢・身長・体重も `get_ahw()` で振り直す (種族が定まらなくなったら 0)。
  以前は進化しても生成時の種族のままで、骸骨ドラゴン 941 がドラコリッチ 701 に進化しても骸骨だった。
  **職業 (`pclass`) は変えない** (領域・職業固有データの初期化を伴うため)。
- kind_flags から決まる種族が設定と合わない個体 (分類フラグが無くて人間になる 255 体等) は、
  **今後は kind_flags を足すのではなく `player_race` を書いて直す**。kind_flags は敵の
  生成時の体格・スレイ・思い出の表示等にも効くため、種族の割り当てだけを変えたいときは
  `player_race` の方が副作用が無い。
- トークンは `PlayerRaceType` の全 136 種 (ウーズ・バルログ・ゴーレム等の NPC 専用種族を含む)。
- **既存の種族に合うものが無ければ、NPC 専用の種族を新設してよい**。例: ビーブル (`BEEBLE` = 132)、
  航空機 (`AIRCRAFT` = 133。惑星封鎖機構大型武装ヘリ 2011 / 羽ばたき飛行機械 2127 用。能力値・技能・HP ダイス・
  経験値係数・体格・浮遊は鳥 (`BIRD`) と同じで、生き物ではないので `NONLIVING` / 食性は魔力 (`MANA`)。
  店の価格表は鳥の行と列を写した)。
  ビーブル 1901 専用で、体格 (身長・体重) は妖精と同じ、能力値・技能・HP ダイス・経験値係数は
  イークより少し弱くし、耐性などの特性は持たない。作成時には選べない (`playable: false`)。
  新設には `race-types.h` の enum 末尾への追加、`race_info` (`race-info-table.cpp`)、
  `race_explanations` (`birth-explanations-table.cpp`)、店の価格表 `rgold_adj`
  (`gold-magnification-table.cpp`、行と列を 1 つずつ足す。ビーブルはイークの値を写した)、
  トークン (`monrace_player_race`) の 5 箇所が要る。
- **サイヤ人は NPC 専用の種族「サイヤ人」(`SAIYAN` = 135)**。サイヤ人『ナッパ』1022・惑星戦士『ラディッツ』1653・原始サイヤ人 1938 が該当する。
  野蛮人を基に、腕力 +4・器用 +2・耐久 +3 (野蛮人より 1 ずつ高い)、打撃命中 15、ヒットダイス 12、経験値係数 140 (野蛮人は 120) にし、
  耐恐怖に加えて急回復を生まれ持つ。ほかの能力値・技能・体格と、レイシャルパワー (狂戦士化)・徳・生い立ち・死の大鎌の反動倍率・店の価格表は野蛮人と同じ。
  作成時には選べない (`playable: false`)。選べるようにするときは、ヘルプ (`jraceclas.txt`) の追加も要る。
- **人に近い文明を持つ宇宙人は NPC 専用の種族「スターフォーク」(`STARFOLK` = 136)**。死体を食べる「異星人」(`ALIEN` = 100) とは別の種族。
  人間を基に、知能 +2、経験値係数 110 (人間は 100) にした。食性は食料 (`RATION`) で、ほかの能力値・技能・体格・生い立ち・死の大鎌の反動倍率・店の価格表は人間と同じ。
  徳は知識、レイシャルパワーは無い。作成時には選べない (`playable: false`)。
  該当: ジュラル星人 1082 / 『ジュラルの魔王』1089 / 『ゴッドマン』1283 / 下級惑星戦士 1551 / 『星の王子さま』1866 / コーラルリリースの末裔 2029 / ナメック星人の若者 2304。
  獣・異形の宇宙人 (イウォーク・ゾッグ・ミ=ゴウ・古のもの・ペニーワイズ・プチラヴォス等) は異星人のまま。分類フラグ `ALIEN` (思い出の「異星人」) は変えていない。
- **ヴァラールに次ぐ下級の神霊は NPC 専用の種族「マイア」(`MAIAR` = 137)** (#8698)。以前は神の化身「アヴァター」(`AVATAR` = 103) に
  まとめていた指輪物語のマイア (イスタリ・トゥルカスのマイア) を、ヴァラール (真の神々) と区別するために切り出した。
  アヴァターを基にやや控えめにし、能力値は全 +3 (器用のみ +2)、技能・打撃命中はアヴァターよりわずかに低く、ヒットダイス 13・経験値係数 230
  (アヴァターは 15 / 250)、赤外線視 2、古き存在として寿命 200 才〜。食性は魔力 (`MANA`)、生命の形態は非生物 (`NONLIVING`)。透明視認 (`TR_SEE_INVIS`)
  に加えて耐恐怖 (`TR_RES_FEAR`) を生まれ持つ。徳・生い立ち・死の大鎌の反動倍率はアヴァターと同じく各 `switch` の `default:` 扱い (個別 case を足さない)、
  店の価格表 (`rgold_adj`) はアヴァターの行と列を写した。作成時には選べない (`playable: false`)。
  該当 (アヴァターから変更した 4 体): 万色の『サルマン』771 / 灰色の『ガンダルフ』772 / メルドールの神王『アンナタール』858 (サウロン) / トゥルカスのマイア 2180。
  バルログ (マイアだが種族は `BALROG`) と、神々 (冥王メルコール・マンウェ等のヴァラール) はアヴァターのまま。体構造と分類フラグは変えていない。
- **悪魔の血を引く人型の mortal は NPC 専用の種族「ティーフリング」(`TIEFLING` = 138)** (#8699)。悪魔そのもの (インプ・サキュバス等) ではなく、角や尾など仄かに魔性を帯びた人間に近い存在。
  人間を基に、知能 +1・器用 +1・耐久 +1・魅力 +2、賢さ -1 (信心に欠ける)、ヒットダイス 11、経験値係数 120 (人間は 100)、赤外線視 3。悪魔の血ゆえに耐火 (`TR_RES_FIRE`) を生まれ持つ。
  食性は食料 (`RATION`)、**生命の形態は悪魔 (`DEMON`)** なので悪魔スレイが効き、邪神の恐怖に強い (ケイオシアンと同じ扱い)。徳・生い立ち・死の大鎌の反動倍率は各 `switch` の `default:` 扱い (個別 case を足さない)、店の価格表 (`rgold_adj`) は人間の行と列を写した (中立の基準値)。作成時には選べない (`playable: false`)。
  **現在このプレイヤー種族を割り当てたモンスターは無い**。bakaba には「ティーフリング」に当たるモンスター (悪魔の血を引く mortal) が存在しないため、`player_race` の割り当ては行わず、**将来そうしたモンスターを足す/見直すときのための種族枠**として用意した (JSON の `player_race: "TIEFLING"` で指定できる)。半魔のオーク 1122 は `HALF_ORC`、魔人『ウォーケン』1069 は超能力者の人間、ティボルト 1110 は `PLANESWALKER`、サキュバス・インキュバスは悪魔 (インプ) のままで、いずれもティーフリングには該当しない。
- **竜そのものは NPC 専用の種族「ドラゴン」(`DRAGON` = 134) にする**。以前は分類フラグ `DRAGON` からドラコニアン (竜の血を引く人型の
  プレイヤー種族) になっていたが、竜とドラコニアンは別物なので種族を分けた。
  - 分類フラグ `DRAGON` の対応先を、モンスターとして始めたとき (`determine_player_race_from_monrace()`) も
    敵として生成したとき (`initialize_equivalent_player_races()`) もドラゴンに変えた。それまでドラコニアンになっていた竜 107 体がドラゴンになる (分類フラグ `HUMAN` を併せ持つ 929・1700 は `HUMAN` が先に当たるので人間のまま)。
    `player_race: "DRACONIAN"` だったジャバーウォック 778 もドラゴンにした。ほかに `player_race` を持つ竜 (骸骨ドラゴン・ドラコリッチ・
    ネッシー・ニコル・ボーラス等) は従来どおり。
  - 能力: 能力値 腕力 +4 / 知能 +2 / 賢さ +2 / 耐久 +4、ヒットダイス 14、経験値係数 250、寿命 200 才〜、身長・体重はタイタン並み。
    火・冷・酸・電の耐性を生まれ持ち、Lv20 で耐毒、Lv30 で耐恐怖を得る。浮遊。食性は死体を食べる (`CORPSE`) なので初期所持は動物の死体。
    作成時には選べない (`playable: false`)。
  - ドラコニアンと同じ扱いを共有する: ブレスのレイシャルパワー・竜スレイ (`MonsterKindType::DRAGON`)・死の大鎌の反動倍率・徳 (魔力)・生い立ち。
    店の価格表はドラコニアンの行と列を写した。店主の種族 (ドラコニアンの店主 4 人) は変えていない。
  - **意図的な仕様変更**。モンスタープレイの竜は種族由来の能力値・技能・HP ダイス・経験値係数・耐性がドラコニアンからドラゴンのものに変わる。
    敵の竜は `c` の画面の種族・年齢・身長・体重が変わる (能力には影響しない)。

指定可能なトークンは `monrace_player_race` / `monrace_player_class`
(`src/definitions-reader/monrace-tokens-table.cpp`) を参照（`PlayerRaceType` /
`PlayerClassType` の enum 名がそのままトークン。例: 種族 `HUMAN` / `HIGH_ELF` /
`DRACONIAN`…、職業 `WARRIOR` / `MAGE` / `PRIEST`…）。

- 未指定 (キー省略 = `NONE`) の場合は従来通り `prace`/`pclass` は NONE のまま。
- 指定時はモンスター生成 (`place_monster_one`) 内で
  `CreatureEntity::assign_fixed_player_race_and_class()` が `prace`/`pclass` に付与する
  (chameleon 判定後の実効 monrace を参照)。
- **モンスターとしてのゲーム開始 (`player_birth_as_monster`) でもこの指定を優先する**
  (`determine_player_race_from_monrace()` / `determine_player_class_from_monrace()`、#9735)。
  指定が無ければ従来どおり kind_flags から決める。以前は開始時に指定を見ず、ダークエルフ等は
  ハーフエルフ、バルログはインプ (`DEMON`)、クターは人間 (分類フラグ無し) で始まっていた。
- **第1弾は効果未反映**（フィールド付与のみ。種族耐性・職業特典等の戦闘効果は
  反映しない）。効果反映は C トラックのバランス判断のもと段階導入する方針。
- スキーマ `schema/MonraceDefinitions.schema.json` に `player_race`/`player_class`
  を登録済（CI の JSON 検証を通す）。

- **「混沌の王族」(`CHOASIAN` = 106、綴りは既存のまま) は、作成時に選べる種族「ケイオシアン」にした** (Issue #3676)。アンバライトと対をなす。
  - 能力値 +2/+3/+1/+1/+3/+2、ヒットダイス 11、経験値係数 230。知能維持と耐カオスを生まれ持つ。食性は食料 (`RATION`)、生命の形態は悪魔 (`DEMON`) のまま
    (悪魔スレイが効き、邪神の恐怖に強い)。
  - レイシャルパワーは Lv30 のシャドウ・シフト (アンバライトと同じく時空崩壊が進まない) と Lv40 の純ログルス (レベル × 6 のカオスのボール)。
  - 生い立ちは専用のチャート 176 → 177 から、アンバライトと同じ 50 以降へ続く。
  - 店の価格表 (`rgold_adj`) の買い手側はアンバライトの値 + 5 (アンバライトの店主は 120)。
  - 種族の選択に使う文字は `RACE_SYMBOLS` (`birth-select-race.cpp`) で、`Q` (終了) と `S` (やり直す) を飛ばす。選べる種族は 50 個まで。

#### 職業なし (`CLASSLESS`)

**社会性を持たないモンスターは、モンスターとして始めると「職業なし」になる**
(`PlayerClassType::CLASSLESS` = 41、`determine_player_class_from_monrace()`)。

- 対象は、`player_class` の指定も職業の kind_flags も無く、**体構造が人型系
  (`HUMANOID` / `WINGED_HUMANOID` / `WING_ARMED_HUMANOID`) でない**か、**分類フラグ
  `ANIMAL` を持つ**個体。獣・鳥・蟲・蛇・竜・不定形・精霊等と、人型の猿・イエティの類が該当する
  (実データで 1,060 体: 人型でない体 1,031 + 人型の動物 29)。
  以前はいずれも既定の戦士で始まっていた。
- 職業の手掛かりが無い**人型の個体は従来どおり既定の戦士**。人型のゴーレム・ゾンビ・
  スケルトン等も戦士のまま (人格を残す者が混ざるため、個別に `player_class: "CLASSLESS"` で直す)。
- 職業「なし」は NPC 専用 (`playable: false`) で、キャラクター作成では選べない。
  能力値の補正は 0、技能は市民 (`CITIZEN`) 程度、魔法・職業固有の技能は無い。
  **職業由来の初期装備も無い** (`player_init` の `ItemKindType::NONE` を飛ばす。
  セクシーギャルのムチ・マーフォークの三叉槍の差し替えもしない)。
- トークン `CLASSLESS` は `player_class` に書ける。人型でも職業を持たせたくない個体や、
  逆に獣でも職業を持たせたい個体は `player_class` で個別に指定する。
- **敵として生成した個体には影響しない** (敵の `pclass` は従来どおり職業の kind_flags か
  `player_class` から決まり、無ければ従来どおり `WARRIOR`。`initialize_equivalent_player_classes()`)。
- **職業の手掛かりが無く戦士で始まっていた人型のゴーレム・機械・ゾンビ等のうち 11 体は `player_class` で個別に決めた**:
  - 狂戦士 (`BERSERKER`、暴走・凶暴化したもの): サイバー『レムス』937 (精神のバランスを崩したサイバー) /
    『破壊スル者』855 (凶暴化した究極の武器) / <コーン>のジャガーノート 672 /
    『柊さん家のお父さん』2161 (殺しを求めて彷徨うゾンビ)。
  - 修行僧 (`MONK`): 御出居様の権化『隠呼大仏』1669。第1領域は暗黒 (`player_realm1: "DEATH"`、憎悪で全てを壊そうとする魔神のため)。
  - 兵士 (`SOLDIER`): イレギュラー『VAVA』1631・行方不明になっていた『マック』2303 (戦闘用レプリロイド)。
  - 職業なし (`CLASSLESS`): 古代兵器『ユラウクス』2006 / ドローレム 691 / コルブラン 435 (知性を持たない兵器・人工物・電気)。
  - 仮面巨人 2301 は既定どおり戦士 (指定なし)。
  ほかの人型のゴーレム・ゾンビ・スケルトンも戦士のまま。**バランスへの影響は後で見直す前提**で入れている。
- **ダークエルフとオークの職業・領域も `player_class` / `player_realm1` / `player_realm2` で見直した** (35 体)。
  邪悪な種族なので、領域は暗黒を基本にした:
  - 兵士 (`SOLDIER`、軍の一員でほかの職業の手掛かりが無いもの) 18 体: ダークエルフ 122 / スノットリング 87 / スナガ 118 /
    『ムズガッシュ』1095 / 『ゴルフィンブール』215 / 『ウフサク』260 / オーク・キャプテン 285 / ウルク 313 /
    『シャグラト』314 / 『ゴルバグ』315 / 『マウフル』1072 / 『ウグルク』350 / 『ルグドゥシュ』356 / 『ズルゴ』1890 /
    ハーフオーク 264 / オグリロン 1057 / 半魔のオーク 1122 / 古ウルクの士官 1439。
  - 職業の変更: 『マイグリン』977 → 鍛冶師 / 闇のエルフの影 886 → メイジ (暗黒) / 『グリシュナッハ』186 → 盗賊 (暗黒) /
    西オークの土侯 2049 → 貴族 / 赤帽子 1932 → 狂戦士 / 古ウルクの暗殺者 2052・スナガの暗殺者 2224 → 忍者。
  - 領域だけの指定: ダークエルフ・メイジ 178 / プリースト 226 / ロード 348 / オーク・シャーマン 162 / 古ウルクの太守 1766 /
    古ウルクの修羅 1478 = 暗黒、ワーロック 375 = カオス、ドルイド僧 400 = 暗黒 + 自然 (プリーストは第1領域に自然を選べない)、
    ソーサラー 657 = 仙術 + 暗黒、古ウルクの賢者 1457 = 暗黒 + 仙術。
  - 爆裂スナガ 251 (賤民)、ボルグ 330 (戦士)、アゾグ 373 (貴族)、不死のオーク 3 体 (戦士) は据え置き。
  - **設定: ハーフオークは「オークと異種族の混血」全般を指す**。原作のようにサルマンが作った人間とオークの混血に限らず、
    片親の種族は問わない。ハーフオーク 264 の解説文もこの設定に改めた。
    **サルマンのオークは二次創作上「アンガルタ (アイゼンガルド) のオーク」とし、アンガルタ装甲歩兵 1582
    (アライアンス `ANGARTHA`、`player_race: "HALF_ORC"`) がそれにあたる**。サルマンに由来するオークを足すときは
    ハーフオーク一般ではなくアンガルタ側に置くこと。
- **小人・亜人 (`h`)・コボルド (`k`)・オーガ・鬼 (`O`)・トロル (`T`)・巨人 (`P`)・イーク (`y`) の職業も見直した** (38 体)。
  職業の手掛かりが無く既定の戦士になっていた 175 体のうち、同族の既存の職業に揃えるものと解説文から職業が決まるものだけを指定した:
  - 同族に揃えたもの: グレーター・ファルメル・シャドウマスター 1231 → 魔法戦士 (秘術 + 暗黒、1226 と同じ) /
    グレーター・ファルメル・ウォーモンガー 1232 → 兵士 (1227 と同じ) / ファルメル 1222・グルームルーカー 1224・グレーター 1229 → 兵士 /
    スクルカー 1223・グレーター 1228 → 盗賊 (暗黒、ナイトプロウラー 1230 と同じ) / 牙一族の巨漢 2239 → 修行僧 (暗黒、小男 1440 と同じ)。
  - 兵士 (軍勢・獄卒・番兵): ニクシー 248 / 闘トロル 631 / オログ 538 / 地獄の鬼 1125〜1133 / カサンドラの獄長『ウイグル』1438 /
    トゥメルの守り人の長 1673・残酷な守り人 1674。
  - 解説文から: シルバー・イーク 2061・ゴールド・イーク 2218 → 超能力者 / イークの大統領 1059・『クロノス』1051 → 貴族 /
    『閻魔大王』1134 → プリースト (破邪) / 『ミーメ』382 → 鍛冶師 / バズーカ 896 → 銃士 / 『ハート様』1632 → 狂戦士 /
    『ケレゴルム』1996・ラノワールのエルフ 1523・『ロフェロス』1536 → レンジャー (自然) / 『タミヨウ』2275 → メイジ (仙術 + トランプ) /
    『アイリ』1658 → プリースト (暗黒) / 『ウートガルザ・ロキ』683 → メイジ (仙術 + 自然) / 『ロキ』835 → メイジ (カオス + 仙術)。
  - トロル・オーガ・巨人・コボルドの一般兵の大半とラージ・コボルド 102 (同族と同じ戦士) は戦士のまま。
- **人間 (`p`) の職業も見直した** (43 体)。職業の手掛かりが無く既定の戦士になっていた 155 体のうち、解説文か呪文から職業が決まるものだけを指定した:
  - 超能力者: 透視術者 445 / 『リチャード・ウォン』880 / 超人『ロック』881 / 『レイザーク』882 / ロックのクローン 930 / 『バーノール=ルパート』932 /
    魔人『ウォーケン』1069 / 『岩倉玲音』1139。
  - 貴族: 『カル・ダームIII世』931 / ザムハン王『ヤール』1920。
  - メイジ: 『アブドゥル・アルハザード』1135 (暗黒 + 悪魔) / 『グレンデルの母』1698 (暗黒 + 自然) / 黄の王『ジェレマイア』1761 (カオス + 暗黒) /
    グール呼びの『ギサ』2214 (暗黒) / TCGデュエリスト 1594 (トランプ + 仙術) / 龍魂『サルカン・ヴォル』1651 (カオス + 自然)。
  - 魔法戦士: オーラントの公使 1092 (秘術 + カオス)。
  - 盗賊: トラップマスター 1036・海の『リハク』1779 (匠) / ブラックマーケットの中級・上級エージェント 2335・2336 (秘術)。
  - 兵士: GOLAN将校 1692 / GOLANのレッドベレー 1828 / バル・ベルデ将校 1730 / 世紀末の悪党 1392 / 世紀末の消毒者 1394。
  - 修行僧: 『カーネル』1607 (南斗無音拳、暗黒) / 雲の『ジュウザ』1780 (自然、ほかの五車星と同じ) / 『オディ・オブライト』1670・『オディワン・リー』1679 (暗黒) / 『格さん』1002 (生命)。
  - プリースト: 『ビッグ・アイ』2028 (暗黒) / 聖なる殺人者『九条シオン』1330・神の召使『カルノフ』1748 (破邪)。
  - 侍: 『助さん』1001 / 鬼殺隊の『先輩』1164 / 鬼殺隊の隊士 1165。狂戦士: 解体屋『ジョネス』1629 / 『柊遼』1591 (父の 2161 と同じ)。
    射手: ＫＩＮＧの四重臣『スペード』1762。銃士: 『Ｏ・ディオ』1983。魔獣使い: 『ガラク』2163。鍛冶師: トップハム・ハット一族の技師 2254。
  - 戦う王・騎士 (ベルド / セオデン / スレン王 / ダイヤ / クラブ 等)、神格 (ヘラ / メル子くん)、解説文から職業が決まらないネタの人物の大半は戦士のまま。
- **街の人間 (`t`) の職業も見直した** (20 体)。職業の手掛かりが無く既定の戦士になっていた 71 体のうち、解説文から職業が決まるものだけを指定した:
  - 賤民: レッサー不潔で醜い…キチガイ人間 1286 (同じ一群の 9〜13 と同じ) / 薬中 1738 / アンパンマン（アレの方）2044 / コーラル中毒者 2007。
  - 農民: 老人『ミスミ』1393 (村へ種もみを運ぶ)。
  - 市民: マケグミ・サラリマン 1645 / カチグミ・サラリマン 1646 / 『一般通過爺』1790 / 連ちゃんパパ 1449・ママ 1450 / 陰謀論者 1930 / 環境活動家 1951。
  - 貴族: 食通『我修院』2117・『TKGW様』2118 / 『星の王子さま』1866。
  - 観光客: ヘルジャパンからの亡命者 2068 (実態は勘違いで迷い込んだ観光客)。射手: ボウガンのガキ 1318。銃士: 殺人犯ホモコップ『NITU』1839。
    メイジ: ポリコレカードバトラー 2089 (トランプ + 仙術、TCGデュエリスト 1594 と同じ)。超能力者: 過去改変能力者『木場活一郎』2251。
  - 淫夢・ネットミームの人物や職業の書かれていない一般人の大半 (51 体) は戦士のまま。ほぼ全員 Lv0 なので敵としての強さはほとんど変わらない。
- **混成獣 (`H`)・ゴーレム (`g`)・大悪魔 (`U`)・小悪魔 (`u`) の職業も見直した** (91 体)。職業の手掛かりが無く既定の戦士になっていた人型の体の 220 体のうち:
  - 職業なし (`CLASSLESS`、知性を持たない獣・ゴーレム・兵器) 70 体: H の獣 17 体 (ハーピー 51・157 / ヒッポカンポス 207 / ヒポグリフ 209 / グリフォン 279 /
    混沌の獣人 318 / キメラ 341 / ゴーゴンキメラ 433 / ゴーゴン 475 / 『ノーサ』796 / 鵺 984 / 『リュキアのキマイラ』1249 / たこぶえ 1363 /
    巨獣 1452 / 聖職者の獣 1429 / 罹患者の獣 1771 / ズルティ 2045)、エルドラージ 3 体 (1395 / 1424 / 2138)、量産モビルスーツ 3 体 (サク 1740 / サム 1741 / シャア専用サク 2085)、
    g のゴーレム 33 体 (肉・土・石・鉄・ミスリル・エオグ・雲・溶岩・水棲・紙・ウッド・銅・銀・金・アダマンタイト等と青銅の爆弾人形 1944)、
    g の機械・兵器 12 体 (カバード・コア 1149 / トダー 1377 / メムナイト 1433 / マイア 1647 / ダークスティールのマイア 2129 / 『ジュラルモンス』1583 /
    ファイレクシアのドラゴン・エンジン 1859 / 火星大王 1933 / メタルギアRAY 1956 / 邪神兵 2031 / 闘神兵 2032 / R-66Y 2174)、
    マザーCOM『コギトエルゴスム』1981 / 凍結燃焼の奇魔 2121。
  - 貴族: ロードデアボリカ 5 体 (1861 / 1975 / 1993 / 1994 / 1995、「五大貴族」) / デーモンの女王『テラリン』1749 / 『核姫』2274 / 大名『尾手院王』1672。
  - メイジ: 『ロボ・ガンダルフ』1258 (仙術) / 軽蔑する利己主義者 1799 (カオス) / 『ジン＝ギタクシアス』2309 (秘術 + 暗黒)。
  - 鍛冶師: 『ウラブラスク』2307 / 『ミシュラ』1834。魔獣使い: 『ヴォリンクレックス』2308。超能力者: 『サイコジェニー』2106。射手: セントール 2212。銃士: マンキュバス 1655。
    兵士: 栽培マン 1650 / クロベエ 2147。市民: サラリマン・デーモン 2091。プリースト: 教区長『エミーリア』1665 (生命)。
  - 武器を振るう悪魔、称号・王位だけの悪魔 (地獄の男爵・公爵 / メフィストフェレス / アスモデウス / ダゴン等)、人格を持つ機械・ゴーレム
    (ワッハマン / ボッシュ / クリスタル・ボーイ等)、プレインズウォーカー (アジャニ / アングラス / ティボルト) は戦士のまま。
- **天使 (`A`)・吸血鬼 (`V`)・リッチ (`L`)・ゾンビ (`z`) の職業も見直した** (56 体)。職業の手掛かりが無く既定の戦士になっていた人型の体の 86 体のうち:
  - パラディン: 智天使 511・『ウリエル』764・セラの天使 1108・『アヴァシン』1960・『オレリア』2112 (破邪) / 堕天使 652 (暗黒、神に反抗して武器を取った)。
  - プリースト: 『アズリエル』765 (暗黒) / 『ラファエル』769 (破邪) / 『カリタス』1600 (暗黒、エルドラージの崇拝者)。超能力者: 『エミリオ・ミハイロフ』1106。
  - 市民: 自称天使『まひろ』1455 / 課長天使 1844。貴族: 『アトラクサ』1894 (新ファイレクシアを統治) / 『ハルコン』1213 / 『エドガー』2220 / 王のミイラ 522。
  - メイジ (暗黒): マスター・バンパイア 520 / エルダー・バンパイア 1058 / リッチ 518 / マスターリッチ 658 / ストーン・リッチ 666 / デミリッチ 742 /
    アーチリッチ 776 / ブロンズ・リッチ 1180 / アイアン・リッチ 1181 / 『カシェイ』844。『ベクナ』804 は暗黒 + 秘術。
  - 職業なし (知性の無い死体・現象・獣) 29 体: 「敵」の赤子 1596 / 『ピュアオディオ』1613 / 新宿の『母』1699 / 金・銀のエンゼル 1010・1011 /
    星の精 536 / 炎の精 613 / 東洋の吸血鬼 521 / センギアの吸血鬼 1109 / 灰色・黒き掠奪者 694・798 / 窖の怪物 577 /
    手 3 体 (112 / 1942 / 2108) / ゾンビ・ミイラの類 (123 / 125 / 181 / 208 / 229 / 268 / 362 / 390 / 575 / 2103 / 2115 / 2116) / ガースト 327 / 『ゴルリム』891 (ほとんど意思を持たない)。
  - 名前の無い天使、食屍鬼、『黄衣の王』、『バルマー卿』、デスレス、仮面巨人等は戦士のまま。
- **ほかの表示シンボル (`n` `s` `Y` `r` `N` `R` `B` `f` `q`) の職業も見直した** (13 体)。職業の手掛かりが無く既定の戦士になっていた人型の体の 35 体のうち:
  - 職業なし (意思を持たない骸骨・獣・現象): スケルトン 6 体 (コボルド 91 / オーク 136 / 人間 228 / トロル 465 / ジャイアント・トロル 500 / ホビット 2232) /
    閾に棲む者 263 / ウェンディゴ 1140 / あやしい影 964 / ひでのオリキャラ 1603 / くねくね 2082 / バグピエロ『カフモ』2150。
  - メイジ (暗黒): ダーク・ナーガ 265 (「魔法に秀でている」)。
  - ほかのナーガ、ケット・シー (剣士)、トンベリ、称号だけの悪魔 (パズズ / カイム)、神格・マスコット (イタカ / エキドナ / リッキー / パクマン) は戦士のまま。
    『ジャスラ』642 は原作では魔術師だが、解説文に職業の記述が無いので指定していない。
- **竜 (`D` `d`) の職業も見直した** (9 体、#9863)。竜体 (`DRACONIC`) と四足型は人型系でないため、116 体とも既定で職業なしになっていた。解説文が竜であること以上の立場を述べるものだけを指定した:
  - メイジ: 龍神『ニコル・ボーラス』2361 (暗黒 + 仙術) / 氷竜『ブラムド』968 (自然、「最も年輪と叡智を重ねた」)。修行僧: 『パーサーナックス』1207 (自然、声の道を導く)。
  - 貴族: 金鱗の竜王『マイセン』971 (モス王国を支配) / 巨龍『ベルフレイム』1417 (ドラゴン族の女王) / 『クッパ大王』928。兵士: アルドゥインの尖兵『ミルムルニル』1203。
  - 超能力者: ブレインスティーラー・ドラゴン 1990 / ワイアーム 1998 (マインド・フレイヤーとの掛け合わせ)。
  - 色竜・ワイアーム・ドレイク等の一般の竜、賢いと書かれているだけの竜 (スカサ / スマウグ / グラウルング等)、神格・番人 (ティアマット / バハムート / アルドゥイン等)、
    飼育された竜 (炎の使者 / ドゥーム・ドレイク)、機械・骸骨の竜は職業なしのまま。
- **幽霊 (`G`)・ワイト / レイス (`W`) の職業も見直した** (7 体 + 領域 1 体、#9863)。非実体なので既定で職業なしになっていた 60 体のうち、解説文が職業を述べるものだけを指定した:
  - メイジ (暗黒): ドリードロード『ツエラクス』792 (「強力な魔法の熟練者」) / ディアの『ホアルムラス』939 (堕落した魔法使い)。『アングマールの魔王』825 は職業フラグで元からメイジなので、第1領域に暗黒だけを指定した。
  - 戦士: 東夷『カムル』738 (東方の戦士の王) / ナズグル 696 (鋼の剣) / レヴナント 555 (壊れたプレートメイル)。
  - 魔獣使い: ウォウズの犬王『ドワール』1009。吟遊詩人: 『水生のお凛』1746 (刃を仕込んだ三味線)。
  - 名前の称号だけのワイト (ノーブル / エンペラー)、ゼファーロード、ドラウナー、闇の審判、一般の幽霊・レイス・幻影のゴーストは職業なしのまま。

- **ほかの未着手のシンボル (`E` `e` `,` `l` `Q` `M` `C` `I` `#` 等) の職業も見直した** (3 体 + 領域 2 体、#9863)。解説文が職業を述べるものだけを指定した:
  - メイジ: 風の女王『アリエル』687 (自然、「風の精霊である魔法使い」) / 原罪の探究者『アン・ディール』1657 (暗黒、呪いを克服するおぞましい研究)。
  - 貴族: レブマの女王『モイア』615。
  - 領域だけの指定 (職業フラグで元から職業がある): ソロのネクロマンサー『イワナの怪僧』1345 (メイジ) / イクシツザチトル・プリースト 328 (プリースト) = 暗黒。
  - クトゥルフ・MTG の神格、呪文を使うとしか書かれていない者 (オマラックス等)、生物兵器・機械、獣・蟲・不定形・アイテム姿のものは職業なしのまま。ただし職業フラグを持つ者は職業フラグが優先する (TANK を持つ殴打頭蓋 1728・トイボックス 2022 はタンク)。

#### モンスターとして始めたときの魔法領域 (`player_realm1` / `player_realm2`)

モンスターとしてゲームを始めたときの魔法領域も種族定義で指定できる
(`assign_auto_realm()`、`src/birth/monster-birth.cpp`)。

```jsonc
"player_class": "MAGE",
"player_realm1": "SORCERY",
"player_realm2": "TRUMP",
```

- `player_realm1` が職業の第1領域の選択肢 (`PlayerRealm::get_realm1_choices()`) にあればそれ。
  無ければ従来どおり選択肢から無作為に決める。
- `player_realm2` は職業の第2領域の選択肢にあり、第1領域と異なるときだけ付ける。
  指定が無ければ従来どおり第2領域なし。
  プリーストは通常のキャラ作成 (`impose_first_realm()`) と同じく、第1領域が生命・破邪なら
  暗黒・悪魔を、それ以外なら生命・破邪を第2領域にできない。
- **職業の選択肢に無い指定は無視する** (通常のキャラ作成で選べない組み合わせは作らない)。
  例えばレンジャーの第1領域は自然だけなので、トランプを持たせたいなら `player_realm2` に書く。
- トークンは `monrace_realm` (`realm_abilities` と同じ)。**敵として生成したときの詠唱能力
  (`realm_abilities` / `realm_abilities2`、C6) とは独立**で、こちらは開始時の領域にしか効かない。
- **適用済み: アンバーの血族 12 体**。アンバーの一族はトランプで連絡・移動するため、魔法を使う
  10 体はトランプを領域に持つ。ジェラードとベネディクトは戦士で、魔法領域を持たない。

  | id | 種族 | 職業 | 第1領域 | 第2領域 |
  |---|---|---|---|---|
  | 660 | ブランドの息子『リナルド』 | 魔法戦士 | 秘術 | トランプ |
  | 763 | 線の巨匠『ドワーキン』 | ハイ=メイジ | トランプ | — |
  | 773 | アンバーの狂気の夢想家『ブランド』 | メイジ | トランプ | カオス |
  | 789 | ごまかしの名手『ブレイズ』 | 盗賊 | トランプ | — |
  | 791 | 女魔術師『フィオナ』 | メイジ | 仙術 | トランプ |
  | 794 | アーデンの森の主『ジュリアン』 | レンジャー | 自然 | トランプ |
  | 799 | 陰謀家『ケイン』 | 盗賊 | トランプ | — |
  | 807 | アンバーの強者『ジェラード』 | 戦士 | — | — |
  | 813 | 王位簒奪者『エリック』 | 魔法戦士 | 秘術 | トランプ |
  | 820 | アヴァロンの主『コーウィン』 | 盗賊 | トランプ | — |
  | 824 | 理想の戦士『ベネディクト』 | 戦士 | — | — |
  | 860 | アンバーの王『オベロン』 | プリースト | 生命 | トランプ |

  - `player_class` は敵としての生成でも `pclass` に付くが、効果は未反映 (上記) なので
    **敵の挙動は変わらない**。分類フラグ (`ROGUE` / `WARRIOR` 等) も変えていない。
  - 実測: 12 体とも開始時に上表の職業・領域になる。第2領域を持つ 6 体は両領域の魔法書を、
    持たない 4 体 (ドワーキン・ブレイズ・ケイン・コーウィン) は第1領域の魔法書を持って始まる。
    戦士の 2 体 (ジェラード・ベネディクト) は魔法書を持たない。

#### 種族・職業の抜けの補完

名前や解説文から種族・職業が明らかなのに、対応する kind_flags も `player_race` も
持たない個体を補完した (例: ダークエルフ・ドルイド僧が種族なし・職業なしだった)。

- **種族は kind_flags で付ける** (`ELF` / `HUMAN` / `ROBOT` / `VORTEX` / `BIRD` 等)。
  `initialize_equivalent_player_races()` が kind_flags から `race` / `prace` を決めるので、
  `c` の画面の種族・年齢・身長・体重もこれで決まる。付与 265 体。
- **同じ kind_flags に複数の種族が対応する場合は `player_race` で細分する**。`ELF` は
  エルフ・ハーフエルフ・ハイエルフ・ダークエルフのうち先頭のエルフになるため、
  ダークエルフ 11 体に `DARK_ELF` を指定した。ほかにハーフオーク・ハーフトロル・
  ハーフオーガ・ハーフジャイアント・ハーフタイタン・サイクロプス・ドゥネダイン
  (ヌメノール装甲歩兵)・クター・ニーベルング (4 体)・バルログ (4 体)。計 27 体。
- **職業は kind_flags で付ける** (`PRIEST` / `MAGE` / `KARATEKA` / `WARRIOR` 等)。
  名前が職業を名指ししている個体だけを対象にした (シャーマン・司祭・修行僧・
  戦士・騎士・魔法使い・盗賊・貴族の称号等)。付与 66 体。
  **職業 kind_flags は武装度充填と役割装備の条件でもある**ため、人型系・竜体の
  これらの個体は装備を持つようになる (意図した変更。「武装度による装備枠の充填」参照)。
- **職業の食い違いは `player_class` で直した** (49 体)。モンスターとして始めたときの職業は
  `determine_player_class_from_monrace()` が職業フラグを WARRIOR → MAGE → PRIEST → … の順に見るため、
  先に当たったフラグが解説文と合わない個体や、職業フラグが無く既定の戦士になる個体があった:
  無法者『ロビン・フッド』138 → `RANGER` / 魔術師・妖術師の類 9 体 (498 / 571 / 598 / 628 / 818 / 1362 / 1423 / 1991 / 2187) → `MAGE` /
  魔法戦士 3 体 (900 / 1004 / 1226) → `WARRIOR_MAGE` / 混沌の覇者『はぶ』770 → `CHAOS_WARRIOR` /
  素手の格闘家 17 体 (北斗・南斗の拳士等。915〜917 / 936 / 1177 / 1178 / 1437 / 1440 / 1441 / 1569 / 1639 / 1644 / 1664 / 1715 / 1716 / 1781 / 2281) → `MONK` /
  忍者 3 体 (1291〜1293) → `NINJA` / 盗賊 3 体 (1230 / 1684 / 2054) → `ROGUE` / 銃を使う 3 体 (1627 / 1680 / 1681) → `GUNNER` /
  僧侶 2 体 (762 / 1768) → `PRIEST` / 兵士 2 体 (2124 / 2258) → `SOLDIER` / 2176 → `SAMURAI` / 2162 → `MAGICAL_GIRL` /
  1447 → `GRANDMA` / イークの観光客 2349 → `TOURIST` / 超能力蛙 2292 → `MINDCRAFTER`。
  **職業フラグ (kind_flags) は変えていない**ので、武装度充填・役割装備・思い出の表示は従来どおり。
  敵として生成した個体は `pclass` が付くだけで挙動は変わらない (効果未反映)。
  あわせて `player_birth_as_monster()` が職業固有のデータ (`CreatureClass::init_specific_data()`) を作るようにした。
  以前は作っておらず、修行僧で始めると構えを選んでも反映されなかった (忍者・侍等も同様)。
  **領域魔法を選べる職業の 36 体には `player_realm1` / `player_realm2` も指定した** (イメージで選んだ):
  ログルス使い 498 = カオス + 悪魔 / 『マンドール』598 = カオス + トランプ / イプシシマス 571・『マレキス』628 = 暗黒 + 悪魔 /
  『アンナタールの口』818・『サウロンのロ』1362 = 暗黒 + 仙術 / 『ヴォルデモート』1423 = 暗黒 + 秘術 / 『アビゲイル』1991 = 暗黒 /
  『ダブリエル』2187 = 悪魔 + 暗黒 / 『フンディン』762 = 生命 + 匠 / 『ラビアン』1768 = 破邪 + 生命 /
  魔法戦士 (第1領域は秘術のみ) 900 = + 自然 / 1004 = + カオス / 1226 = + 暗黒 / 『はぶ』770 = カオス / ロビン・フッド 138 = 自然 /
  盗賊 1230 = 暗黒 / 1684 = 秘術 / 2054 = 仙術 /
  修行僧は修験者 5 体と南斗五車星 3 体 (1715 / 1716 / 1781) = 自然、ケンシロウ 936 = 生命、
  1639 / 1644 / 1664 = 匠、悪役の拳士 (1437 / 1440 / 1441 / 1569 / 2281) = 暗黒。
- **不定形の種族には `OOZE` を付ける**。分類フラグが 1 つも無い種族は、モンスターとして始めると
  `determine_player_race_from_monrace()` が何も返さず既定の「人間」になるため。
  付与済み: はぐれメタル 871 (「金属に包まれたスライム」) / 酸性細胞 541 / ウボ=サスラの落とし子 626 /
  黒 402 / 人道に対する膿 2113 / 太歳 2173。モンスターとして始めるとプレイヤー種族「ウーズ」になる。
  種族の割り当てを明示するため `player_race: "OOZE"` も併記している (思い出の「ウーズ」表記と
  敵の体格は分類フラグ `OOZE` 側の効果)。
  敵として出る個体は `OOZE` で体格 (巨大・大型・小型) の付く確率が上がる (`is_actively_resizable()`)。
  クリスタル・キューブ 1163 は未定 (泡 1151〜1158 は下記の地形・現象の項でエレメンタルにした)。
- **混成獣 (`H`) は `player_race` で種族を付けた** (#9742)。分類フラグを持たず人間で始まっていた 57 体のうち
  56 体: ミノタウロス系 6 → `MINOTAUR` / キマイラ・マンティコア・鵺・ライネル・しまっちゃうおじさん・メガデス怪人・ケツ妹子等 12 → `BEASTMAN` /
  首なし・ウンパス等 6 → `HORROR` / MUR肉 5 → `FLESH` / エルドラージ 4 → `ELDRAZI` /
  ファイレクシア 4 → `PHYREXIAN` / ガタノソア・ヰ=ゴロゥナク → `GREAT_OLD_ONE` / ベヒーモス類 3 → `HIPPO` 等。
  バイオスモトリ 3 体はクローン人間なので `HUMAN` を明示した。ビーブル 1901 は未定。
  **分類フラグ (kind_flags) は変えていない**のでスレイ・思い出は従来どおり。敵として生成した個体も
  `prace` / `race` がこの種族になるため、`c` の画面に年齢・身長・体重が出るようになる (能力には影響しない)。
- **ゴーレム・構造体 (`g`) も `player_race` で種族を付けた**。種族の決まる分類フラグを持たず人間で始まっていた 27 体すべて:
  石像・モアイ・水晶 (キリス・ウンゴルの番人 / モアイ 4 体 / クリスタル・キューブ / オレンジ色の水晶像) 7 → `STONE` /
  改造人間・機械生命体 (サイバー『レムス』/『ワッハマン』/『サイクロップス先輩』/ メムナイト / マイア / 『ユラウクス』) 6 → `ANDROID` /
  乗り物・転がるもの・レール上の砲台 (オート・ローラー / 黒塗りの高級車 / 人面機関車 / 軌道砲塔「ラハブ」) 4 → `WHEEL` /
  飛行機械 (惑星封鎖機構大型武装ヘリ / 羽ばたき飛行機械) 2 → `AIRCRAFT` / 歩行バリスタ → `IRON` /
  ファイレクシア (ドレッドノート / カルドラの完成体) 2 → `PHYREXIAN` /
  コルブラン → `ELEMENTAL` / ボトルのノーム → `GOLEM` / 青銅の爆弾人形 (打撃が自爆) → `EXPLOSIVE` /
  ダークスティールのマイア → `DARKSTEEL` / まわるポリゴン → `ALIEN`。
  分類フラグは変えていない。
- **球体 (`SPHERE`) も `player_race` で種族を付けた**。人間で始まっていた 13 体すべて:
  属性そのものが固まった球 (ボール・ライトニング 1953 / 暗黒の球体 2109 / 閃光の球体 2110 / 重力の球体 2040 /
  深淵の球体 2067 / 地獄の球体 2083 / 糞の球体 2096) 7 → `ELEMENTAL` /
  ウィル・オー・ウィスプ 582 → `GHOST` (幽霊) /
  作り物の球 (宙に浮かぶ宝珠 912 / 美大ボール 1336 / 『金のスニッチ』1422 / ブラッジャー 1454 / マイアの戦闘球 1906) 5 → `GOLEM`。
  凍った球体 298・跳ねる火の玉 299・電気の球体 300 は元から分類フラグ `ELEMENTAL` でエレメンタル。
  体構造は 13 体とも元から `SPHERE`。
- **粘体・蟲の群れ (`i` `I`) も `player_race` で種族を付けた**。人間で始まっていた 7 体すべて:
  『女王ベトベト』909 → `OOZE` / 昆虫 (虹色の蝶人 578 / シャン 583 / AMIDA 1720) 3 → `INSECT` /
  灰色の王子『強靭なるゾート』1259 (原典の虫の騎士) → `INSECT` / B7723c 1732 (ダニのような生物兵器) → `SPIDER` /
  猥褻男子寮の『妖精さん』1570 → `SPRITE` (妖精)。
  体構造は 578 / 583 / 1720 / 1732 の 4 体を `AMORPHOUS` → `INSECTOID` に改めた (どちらも光源しか装備できないので挙動は変わらない)。
  残る 3 体は `AMORPHOUS` のまま。分類フラグは変えていない。
- **物体・道具・兵器の姿のモンスターも `player_race` で種族を付けた**。人間で始まっていた 29 体すべて。素材で決めた:
  金属の武器・鎧 (ヘルブレード 420 / 地獄の鉄槌 627 / 『ストームブリンガー』698 / 生きたポール・アックス 908 /
  折れたデスソード 953 / リビングアーマー 1035) 6 → `IRON` /
  革・布の品 (★シヴァの化身の軟革ブーツ 1264 / 空飛ぶフンドシ 2133 / 空飛ぶブリーフ 2134) 3 → `MIMIC` (布の種族が無いため) /
  ラアルの破壊集大成 557 → `PAPER` / ひょうたん 2183・独楽 2184 → `WOODEN` / 蠢くりんご 1476 → `PLANT` /
  爆弾・ミサイル・砲 (テポドン 1015 / 手榴弾 1023 / 地球はかいばくだん 1445 / 生ける小型ロケット砲 1854 /
  SS-80 モノケロス 1971・2270 / 爆弾男の爆弾 2057) 7 → `EXPLOSIVE` /
  機械・金属の品 (機動兵器ダインスレイヴ 1584 / 各種発生装置 2097〜2099 / スタビライザー 1982 / 債務者の弔鐘 2119) 6 → `IRON` /
  ラザロ 1776 → `FACE` / 死兆星 1959 → `ELEMENTAL` / 壺人 1783 (中に血肉を仕込んだ壺) → `FLESH`。
  体構造は 29 体とも `INCORPOREAL` のまま (光源以外の装備枠なし)。分類フラグも変えていない。
- **地形・現象の姿のモンスターも `player_race` で種族を付けた**。人間で始まっていた 31 体 (表示シンボル `#` `.` `~` `v` `%` `>` と現象寄りの `E`):
  ガス・煙・水たまり・炎・溶岩・嵐・閃光・混沌の塊 11 → `ELEMENTAL` / 吸血霧 365 → `VAMPIRE` /
  岩・鉱脈 (長老岩 718 / 石英の鉱脈 911 / ローパー 426) → `STONE` / 『ニコニコ本社』1496 → `WALL` /
  床・階段に化けるもの (カオス・タイル 458 / トラッパー 565 / 巨大縦割れアナル 1470) → `MIMIC` /
  地雷 (M-77 ヤマアラシ 1952 / 2273) → `EXPLOSIVE` / それ 393・ビハインダー 868 → `HORROR` /
  "カンノミホ"の声 1850・麦畑の魔物 1403・無限力『イデ』2277 → `GHOST` / AI拓也 1773・クイックス 2100 → `VIRUS` /
  ザイクロトル族 396 → `ALIEN` / 『アン・ディール』1657 → `PLANT` / ロイガー 682 → `GREAT_OLD_ONE`。分類フラグは変えていない。
- **目玉 (`e`) も `player_race` で種族を付けた**。分類フラグ `EYE` / `BEHOLDER` / `ELDRAZI` を持たず人間 (`DEMON` 持ちはインプ) で始まっていた 12 体:
  ビホルダーの類 (スペクテイター 488 / 混沌の落とし子 574 / アイの暴君『オマラックス』805 / 『鈴木土下座ェ門』1553) 4 → `BEHOLDER` /
  目玉そのもの (『バックベアード』1635 / オディオアイ 1693) 2 → `EYE` / 『シアエガ』826・『シュマ=ゴラス』841 → `GREAT_OLD_ONE` /
  ガス・スポア 519 (ビホルダーに似た茸) → `FUNGUS` /
  電脳兵器 (インターネット・エクスプローダー 921 / エッヂ 1245 / アイ・ホーン 1246) 3 → `VIRUS`。アンドロイドは装備品からしか経験値を得ず、光源しか装備できない体だとレベル 1 から上がらないため避けた。分類フラグは変えていない。
- **ザレン型・`X` の残りも `player_race` で種族を付けた**。人間で始まっていた 5 体:
  ゾーン 550・ザレン 639 (地の元素でできた体) → `ELEMENTAL` / トイボックス 2022 (RaD の可変 MT) → `IRON` /
  『バイオ兵器コア』2269 (ガイチ軍のバイオ兵器の源) → `FLESH` / 多脚ひで 1691 → `HORROR`
  (多脚の異形なのでホラーにした)。
  ボルテックス (`v`) の残り 4 体 (ロイガー / 『いなずま・あらし』/ AI拓也 / クイックス) は地形・現象の項で付与済み。
- **精霊・ジンも `player_race` で種族を付けた**。人間で始まっていた 9 体:
  炎の精 613 (知性を持つプラズマの集合体) と元素界のジン 4 体 (ディジニ 892 / イフリート 893 / ダオ 993 / マリード 994) → `ELEMENTAL` /
  星の精 536 (頭も顔も無い触手の生えた赤いゼリー) → `HORROR` / 幽体獣 385・さまようもの 1107 → `GHOST` /
  カプコン製ヘリコプター 2084 → `AIRCRAFT` (他のヘリ 2 体と同じ)。
  体構造と分類フラグは変えていない (ジンは人型の巨人なので人型のまま)。
  混沌 815 / 麦畑の魔物 1403 / 無限力『イデ』2277 は地形・現象の項で付与済み。
- **妖精・妖怪・亜人も `player_race` で種族を付けた**。人間で始まっていた 19 体:
  レプラコーン 3 体 (258 / 529 / 700) → `SPRITE` (妖精) / ノーム・メイジ 281 → `GNOME` /
  キスキン 1806・『ガドック・ティーグ』1807 → `HOBBIT` / 『ジャスラ』642・怪物の太母『エキドナ』1169 → `NAGA` /
  河童 2242・浣腸河童 1897 → `TURTLE` (河童の種族が無いため甲羅と嘴から) / 雪女 923・おゆき 2146 → `GHOST` /
  『ドルアーガ』935 → `AVATAR` (女神イシターを封印した魔神) / ノー・ヘア・モンキー 1800 → `APE` /
  トゲゾー 2050 → `TURTLE` / トンベリ 1754 → `LIZARD` / ひでのオリキャラ 1603 (動く落書き) → `PAPER` /
  あやしい影 964・『ヘッドプラッカー』1955 (脚のない騎士の傀儡) → `GHOST`。体構造と分類フラグは変えていない。
  ヤーナムの影 1666 (古代トゥメル人)・サボロー 2192・『パクマン』1528・バズーカ 896 は解説文から種族が決まらないので人間のまま。
- **`p` `t` 以外の表示シンボルで人間になっていた 33 体も解説文と照らし合わせた** (#9935)。合わなかったのは
  ヤーナムの自警団員 1428 (獣を狩るうちに自らも半ば獣と化した市民) だけで、`BEASTMAN` にした。
  『サンタクロース』・『ボ帝ビル』・『マダム・デビ』・気狂いピエロ『ドネルド』・『アイリ』・山の『フドウ』・トゥメルの末裔と守り人・牙一族の巨漢は人間のまま。分類フラグと体構造は変えていない。
- **分類フラグ `HUMAN` が他の種族フラグより先に効いて人間になっていた 32 体にも `player_race` を付けた**。
  `determine_player_race_from_monrace()` は `HUMAN` を最初に見るため、猫・犬・巨人などのフラグを併せ持っていても人間になっていた:
  『らいおんはーと』19 → `CAT` / ネズミ怪物 115 → `RAT` / スケルトン 228 → `SKELETON` /
  鳩『ポッポ』1083・ベルカの鴉人 2014 → `BIRD` / 人面犬 2140 → `DOG` / ミミガー 1314 → `RABBIT` /
  河馬人間 1667 → `HIPPO` / 女郎蜘蛛『比良坂初音』2170 → `SPIDER` /
  『アジャニ』2186・『ティボルト』1110 → `PLANESWALKER` / 『lousy』1063・昆虫の逸脱者 1486 → `INSECT` /
  現場ウロス 1649・セントール 2212 → `HORSE` / 『淫乱テディベア』1793 → `BEAR` / 『ジェノサイバー』1171 → `HORROR` /
  『森トロル』1060 → `TROLL` / 『デビルリバース』1437 → `GIANT` / 葦名の赤鬼 1490 → `OGRE` /
  『ハーゲン』383 → `NIBELUNG` / 下級惑星戦士 1551 → `ALIEN` / アンガルタ装甲歩兵 1582 → `HALF_ORC` /
  ガーゴイルKMR 1506・モノ・デアボリカ 2209 → `IMP` / デミ・デアボリカ 2227 → `VAMPIRE` / 『ジアーダ』1921 → `ARCHON` /
  同体騎手 2194・エルドラージへの変容者 1515 → `ELDRAZI` / 『ミシュラ』1834 → `PHYREXIAN` /
  液体人間 1671 → `OOZE` / 『モイア』615 → `MERFOLK`。
  解説文が人間そのものとしている 10 体 (課長猫 1688 / 『三浦』1837 / 『ウイグル』1438 / 太郎兵 1489 /
  『エミリオ』1106 / 『チョコラータ』1368 / 『フォックス』1569 / 『提督』1753 / 『アーロン・ムスク』1924 /
  巨大サイバーワイアーム天使悪魔リッチ 929) は人間のまま。分類フラグと体構造は変えていない。
- **獣・魚・爬虫類・節足動物も `player_race` で種族を付けた**。種族の決まる分類フラグを持たず人間で始まっていた 29 体:
  小型の獣 (岩もぐら 161 / 殺人イタチ 1137 / 白き悪魔『ノロイ』1138 / ハリモグラ 1170) 4 → `RAT` /
  恐竜・大怪獣 (『ゴヂラ』832 / 『タラスク』838 / フェラチオザウルス 1575 / 『オディオザウルス』1668) 4 → `DINOSAUR` /
  トカゲ・ワニ (発光カヴー 1071 / ボーダイル 869) → `LIZARD` / 怪魚 (『アムルクレチア』1514 / 『岩間さま』1957) → `FISH` /
  クトゥルフ神話の異形 (グノフ＝ケー 407 / 盲目のもの 580 / ティンダロスの猟犬 739) 3 → `HORROR` /
  グヌグ・ハード 1289・アルパカ 2280 → `BOVINE` / 龍虫 1255・1256 → `INSECT` /
  超大なる『ギガント』650 (鯨) → `AQUATIC_MAMMAL` / 『カリブディス』669 → `KRAKEN` / 九尾の狐 987 → `DOG` /
  『見えざるピンクのユニコーン』1079 → `HORSE` / 『コカトリス』1084 → `BIRD` / アイル・オブ・ディープ 1086 (管状の水棲生物の群体) → `JELLYFISH` /
  訓練されたアーモドン 1804 → `ELEPHANT` / 怒り狂う島嶼『キャリクス』1493 (巨大な蟹) → `CANCER` /
  メット 951 → `IRON` / ガイチ軍最終兵器『ＭＯＡ』2267 (宇宙戦艦) → `SHIP`。
  体構造と分類フラグは変えていない。
- **ヒドラの類は `player_race: "HYDRA"` にし、体構造も人型から改めた**。
  ヒドラ 9 体 (双頭 301 / 四首 387 / 五首 440 / 七首 614 / 九首 635 / 十一首 688 / 『レルニアン・ヒドラ』754 /
  匕首 1708 / 『ポルクラノス』1895) と『スキュラ』610 (6 つの頭と 12 本の脚) → 体構造 `QUADRUPED`、
  『八岐大蛇』872 (8 つの首と 8 つの尾を持つ蛇) → 体構造 `WORM`。
  同じ表示シンボル `M` の『探索する獣』1926 → `BEASTMAN` + `QUADRUPED`、
  `R` の『ガチャピン』441 → `DINOSAUR` (直立して腕を持つので人型のまま)、
  点滅する点Lv99 2358 → `QUANTUM` + `INCORPOREAL`。トンベリ 1754 は人型で包丁を持つので体構造は人型のまま。
  13 体とも職業フラグを持たないので**敵としては元から武装度由来の装備を持たず、挙動はほぼ変わらない**
  (変わるのは `TAKE_ITEM` で拾った品を装備しないことと、モンスタープレイで光源以外を装備できなくなること。
  八岐大蛇は尾の指輪を 1 つ装備できる)。
- **泡 (`j`、アクア・イリュージョン 1151〜1158) 8 体も `player_race: "ELEMENTAL"`**。水が泡になって動き回る現象なので、
  地形・現象の水たまりと同じくエレメンタルにした。体構造は `AMORPHOUS` → `SPHERE` (どちらも光源しか装備できないので挙動は変わらない)。
- **人間以外の種族を付けたのに体構造が人型のままだった 26 体の体構造を改めた**。
  乗り物・機械・石像・モアイ (オート・ローラー 368 / 黒塗りの高級車 1299 / 人面機関車 1544 / 軌道砲塔「ラハブ」1574 /
  惑星封鎖機構大型武装ヘリ 2011 / 羽ばたき飛行機械 2127 / 歩行バリスタ 1344 / まわるポリゴン 2343 /
  キリス・ウンゴルの番人 397 / モアイ 4 体 1159〜1162 / クリスタル・キューブ 1163) 14 → `INCORPOREAL` (物体の姿のモンスターと同じく光源のみ) /
  MUR肉 5 体 (1300 / 1346〜1349、「二足歩行物体」) → `BIPEDAL` /
  ベヒーモス 716・キング・ベヒんモス 1507・フェルダグリフ 1868・のたうつウンパス 2185・プチラヴォス 2169 → `QUADRUPED` /
  『いのちの輝きくん』1710・エルドラージの落し子 1425 → `AMORPHOUS`。
  解説文が人型としている 9 体 (オレンジ色の水晶像 1576 / 首なし 427・653 / 『ヰ=ゴロゥナク』810 / ローランの銀獣 2300 /
  『デスモモイ』2347 / 現実を砕くもの 1395 / 終末を招くもの 1424 / 変位エルドラージ 2138) は人型のまま。
  26 体とも職業フラグを持たないので**敵としては元から武装度由来の装備を持たず、挙動はほぼ変わらない**
  (変わるのは `TAKE_ITEM` で拾った品を装備しないことと、モンスタープレイで光源以外を装備できなくなること)。種族は変えていない。
- **『秩序のユニコーン』859 と『混沌のサーペント』862 は `player_race: "GREAT_OLD_ONE"` (旧支配者)**。
  体構造 (四足型 / 長胴型) と分類フラグはそのままで、モンスターとして始めた時と `c` の画面の種族が変わる。
  開始時は種族由来の能力値補正・技能・HP ダイス・経験値係数も旧支配者のものになる (経験値係数は 255)。
- **人の姿をした神格は `player_race: "AVATAR"` (アヴァター、神の化身)**。人間で始まっていた 17 体:
  眠りの主『ヒュプノス』787 / 大いなる深淵の主『ノーデンス』849 / 冥王『メルコール』861 /
  ヴァラール 4 体 (『トゥルカス』1711 / 『マンウェ』1829 / 『オロメ』2200 / 『ナーモ・マンドス』2302) /
  死の女王『ヘラ』817 / 太陽神『GO』1614 / 創造神『KMR』1633 / 血の神『コーン』2234 /
  破壊と憎悪の化身『サルーイン』2148 / 怪獣の禍『レッドマン』2241 /
  黙示録の乗り手 3 体 (『ペスティレンス』1532 / 『フェミン』1533 / 『デス』1534) / 太陽の光の王『グウィン』2203。
  アヴァターはこれまでどの種族にも使われていなかった NPC 専用種族。
  同じ群の機械・ポストヒューマン 3 体は OD-10 マザーCOM『コギトエルゴスム』1981 → `ANDROID` /
  コーラルリリースの末裔 2029 → `ALIEN` / ゲッター聖ドラゴンの下僕 1636 (機械と融合した人間) → `ANDROID`。
  20 体とも体構造は人型のままなので、アンドロイドも装備品から経験値を得られる。体構造と分類フラグは変えていない。
- **街の人間 (`t`) の種族を解説文と一通り照らし合わせた** (#9935、98 体)。人間と合わなかった 2 体に `player_race` を付けた:
  ターボババア 2035 (高速で走り回る都市伝説の怪異) → `HORROR` / 『星の王子さま』1866 (小惑星から来た王子) → `ALIEN`。
  ターバンのガキ・ボウガンのガキ (聖帝の妄想のネタ)・水生の村民・キャシャリン『磯部強』・『たると』は人間のまま。分類フラグと体構造は変えていない。
- **人間とも取れる 8 体も個別に決めた**。表示シンボルや解説文に沿わせた:
  ジャイアンの腰巾着『スネヲ』1121・『スネヲの母』1717 (表示が `k`) → `KOBOLD` /
  野獣妹『SIK』1430 (鬼の娘、表示が `O`) → `OGRE` /
  スパルタの戦神『クレイトス』1284 (神々を滅ぼしたゼウスの子)・冥王少女『メル子くん』1287 (メルコールの分霊) → `AVATAR` /
  『ひで』1356 (全身がヤメチクリウム合金) → `IRON` / 『ひでむし』1637 → `INSECT`。
  『ホワイトマン』1492 は人間のまま。分類フラグと体構造は変えていない。
- **ガイチ軍のバイオ兵器 5 体は `player_race` でアンドロイドから改めた**。分類フラグ `ROBOT` でアンドロイドになっていたが、
  光源しか装備できない体なので装備から経験値を得られなかった:
  BT-90 ガーディン 3 体 (2156 / 2339 / 2340、四脚の虫のような外骨格) → `INSECT` + 体構造 `INSECTOID` (粘体型から) /
  BT-92 ブレナー 2 体 (2157 / 2341、大型の航空機の形) → `AIRCRAFT` (体構造は鳥型のまま)。
  どちらの体構造も光源のみなので、敵としての挙動は変わらない。
- **不死の竜 4 体も `player_race` で直した**。分類フラグ `DRAGON` が先に当たりドラコニアンになっていた:
  骸骨ドラゴン 941 → `SKELETON` / ドラコリッチ 701・グレート・ドラコリッチ 1241 → `LICH` / 幽体ワイアーム 1200 → `SPECTRE`。
  冥界の支配者『ダーネヴィール』1208 (肉体を保つのが難しくなった竜) は竜として種族ドラゴン (後述) のまま。分類フラグと体構造は変えていない。
- **エントと造られた竜も `player_race` で直した**。分類フラグ `GIANT` / `DRAGON` が先に当たっていた:
  エント 708・木の鬚『ファンゴルン』713 (`TREEFOLK` を持つが `GIANT` が先) と エントの縁戚『森を憎むもの』1497・『木を殺すもの』1498 → `ENT` /
  人工の竜 ドローレム 691 → `GOLEM` / 機械の竜 ファイレクシアのドラゴン・エンジン 1859・ドラゴン・エンジン『レイモス』2202 → `IRON`。
  分類フラグと体構造は変えていない。
- **不死の種族を `player_race` で直した** (38 体)。`determine_player_race_from_monrace()` は分類フラグを
  人間 → オーク等 → 悪魔 → 吸血鬼 → ゾンビ → 骸骨 → 不死 (スペクター) → … → 幽霊 → リッチ の順に見るため、
  `HUMAN` / `ORC` / `DEMON` / `UNDEAD` 等が先に当たって `LICH` / `GHOST` / `VAMPIRE` / `SKELETON` / `ZOMBIE` が
  一度も使われない個体があった:
  リッチ 4 体 (518 / 658 / 742 / 『ベクナ』804) → `LICH` /
  幽霊・レイス・ドリード 10 体 (65 / 100 / 133 / 231 / 416 / 554 / 607 / 667 / 690 / 792) と 亡霊『はらへりじじい』2344 → `GHOST` /
  吸血鬼 9 体 (『ヴラド』780 / 『ディオ』878 / 『カリタス』1600 / 『でりさくら』1604 / 『ソリン』1961 / 傲慢な新生子 2166 /
  『エドガー』2220 / 『ハルコン』1213 / 『オドリック』1805) → `VAMPIRE` /
  スケルトン・コボルド 91・オーク 136・トロル 465・ジャイアント・スケルトン・トロル 500・ホビット 2232 → `SKELETON` /
  ゾンビ・コボルド 123・ゾンビ・オーク 208・ミイラ・オーク 362・ミイラ・トロル 575・<ナーグル>の疫病人間 268 と
  人間の不死者 4 体 (『ゴルリム』891 / 『柊さん家のお父さん』2161 / 結晶亡者 2204 / 仮面巨人 2301) → `ZOMBIE`。
  ダークソウル系の不死人 (『ソラール』1911 等、`HUMAN` + `UNDEAD`) は呪われた人間なので人間のまま。
  分類フラグと体構造は変えていない。
- **分類フラグ `DEMON` でインプになっていたクトゥルフの神格 10 体を `player_race: "GREAT_OLD_ONE"` にした**:
  シュブ=ニグラスの黒い仔山羊 677 / 『アフトゥ』761 / 『グラーキ』788 / 『トゥールスチャ』842 / 『アザトート』852 /
  カァウ 866 / 『アブホース』833 / 『ボクラグ』489 / 『クァチル・ウタウス』684 / 『イタカ』828。
  ウェンディゴ 1140 はインプのまま。分類フラグと体構造は変えていない。
- **分類フラグ `DEMON` でインプになっていた 92 体も解説文と照らし合わせた** (#9935)。合わなかった 2 体に `player_race` を付けた:
  魔王の使い 1364 (大魔王に仕える高位のアンデッド) → `ZOMBIE` / 凍結燃焼の奇魔 2121 (イゼット団の疑似生命体、MTG の奇魔は氷と炎の精霊) → `ELEMENTAL`。
  ケイオス・Doom・デモンズソウル・ダークソウルの悪魔、ロードデアボリカ、ニンジャ・サムライ・カラテカ・ヤクザのデーモン、サキュバス・インキュバス、
  地獄の男爵・公爵・大悪魔、鴉天狗のクロベエ、レギオン、『サイコジェニー』、『クラウス・ローゼンバーグ』、炎のバイケタル・氷のジシスルはインプのまま。分類フラグと体構造は変えていない。
- **不死・異形の種族をさらに `player_race` で直した** (39 体)。前項と同じく先に当たる分類フラグでスペクター・インプ・人間になっていた:
  リッチの類 (リッチの修行僧 611 / 上級修行僧 1176 / 破戒僧 1182 / ストーン・リッチ 666 / ブロンズ・リッチ 1180 / アーチリッチ 776 / アイアン・リッチ 1181) → `LICH` /
  ミイラ・食屍鬼・ドラウグル等 15 体 (ミイラ 390 / 王のミイラ 522 / 『イムホテップ』1221 / 食屍鬼 418 / 食屍鬼の王 483 / ドラウグル 6 種 1214〜1219 /
  『モーティス』656 / 戦慄衆の戦士 1660 / ゲラルフの伝書使 2115 / 『カシェイ』844) → `ZOMBIE` / 『ファイア』654 → `SKELETON` / 死体の塊 202 → `FLESH` /
  手の類 (112 / 1942 / 2108) → `HAND` / 『ハスター』757 → `GREAT_OLD_ONE` / 邪神『モッコス』1474・『空飛ぶスパゲッティ・モンスター』1080 → `AVATAR` /
  記憶苔 486 → `PLANT` / クリボー 924・キノピオ 1540 → `FUNGUS` / ヘリアンサス型 2021 → `WHEEL` / ウサウサストライカー 2152・『マニマニのあくま』1369 → `IRON` /
  聖職者の獣 1429・教区長『エミーリア』1665・ズルティ 2045 → `BEASTMAN`。
- **名前や解説文が幽霊とする 17 体を `player_race: "GHOST"` にした** (スペクターから)。レイス・ドリードの既存の割り当て (416 / 554 / 607 / 667) に揃えた:
  バンシー 394 / ゴースト 477 / 首なし幽霊 533 / ドリード 534 / 冥界レイス 612 / ゴースト『Ｑ』1003 / 自縛霊 1012 / テレサ 1265 / 『キングテレサ』1266 /
  『水生のお凛』1746 / 惑乱の死霊 1891 / イキスギガイスト 1919 / メスイキ・ゴースト 2064 / NTR・ゴースト 2069 / 船幽霊 2243 / 『間宮夫人』2276 / 『マーフィーズゴースト』2315。
  幻影のゴースト (ログルス 507 / パターン 553 / ゲッター 2208 / イデ 2219)、吸魂鬼 1271、死の吹奏楽団 2179、ワイトの類はスペクターのまま。
- **分類フラグで人間・インプ・スペクターになっていた 21 体を `player_race` で直した**。`HUMAN` / `DEMON` / `UNDEAD` が先に当たって解説文と合わない種族になっていた:
  人間から あたいー『CRN』1630 → `SPRITE` (妖精) / ガマヘビ変化『尾手院王』1672 → `HORROR` (自らを怪物へ変えた)。
  インプから 金無垢の指輪 864 → `IRON` / 地獄ピラニア 2293 → `FISH` / 毒チワワ 2320 → `DOG` /
  踊る道化師『ペニーワイズ』1254 → `ALIEN` (未知の生命体) / 『魔神龍之介』1958 → `GHOST` (妖刀に宿った怨念)。
  スペクターから 幽体ティラノサウルス 705 → `SKELETON` / アンデッド・チョウチンアンコウ 913 → `ZOMBIE` /
  亡霊・怨霊 8 体 (ハヤブサ 1146・1147 / 『ニコファーレ』1789 / 亡霊ガレオン船 1860 / 亡霊ドレッドノート級戦艦 2074 /
  幽体グレーター・クラーケン 2245 / バーゲスト 1237 / 『ヘルハウンド』1238) → `GHOST` / 地獄の樹 1876 → `PLANT` /
  『ノルウェイアンブルー・パロット』1581 → `BIRD` / アックスアーマー 1964 → `IRON` (リビングアーマーと同じ) / レギオンの人塊 2062 → `FLESH`。
  ケイオスの悪魔・Doom の悪魔はインプ、デュラハン・死のレプラコーンはスペクターのまま。MUR妹『RMA』/ ヌゥ / 『核姫』/ ぶぶ漬けは
  解説文から種族が決まらないので据え置いた。分類フラグと体構造は変えていない。
- **先に当たる分類フラグに隠れていた種族と、解説文に合わない種族を `player_race` で直した** (49 体)。
  正しい分類フラグを持っていても、`HUMAN` / `DEMON` / `UNDEAD` 等が先に当たって使われていなかったもの:
  深き者 452・父なる『ダゴン』595・母なる『ハイドラ』596・深き者の古老 2037 → `DEEPONE` /
  ナイトストーカー 514・ナイトウィング 722・ナイトクローラー 744・ナイトウォーカー 768 → `NIGHTSHADE` /
  『シュブ=ニグラス』848・『ナイアルラトホテップ』851・『偉大なるクトゥルフ』857 → `GREAT_OLD_ONE` /
  アンデッド・ビホルダー 781・腐敗ビホルダー 1184 → `BEHOLDER` /
  サイヤ人『ナッパ』1022・惑星戦士『ラディッツ』1653・原始サイヤ人 1938 → `ALIEN` (のちに専用の種族 `SAIYAN` に改めた) /
  『ガラク』2163・『ダブリエル』2187 → `PLANESWALKER` / 『アトラクサ』1894 → `PHYREXIAN` /
  クイルスルグ人間 572 → `QUYLTHLUG` / 水棲ナーガ 919 → `NAGA` / シグマウイルス 2316 → `VIRUS` /
  バイアクヘー 659 → `HORROR` / 州民を滅ぼすもの 1485 → `ELDRAZI` / ニセドラゴン 193 → `LIZARD`。
  解説文に合わせたもの: 戦神・智神・殖産のヴァララウコ 1446 / 1663 / 1765 (分類フラグは `DEMON` / `ANGEL` のみ。解説文がバルログの古名としている) → `BALROG` /
  夜鬼 608・忌まわしき狩人 663・ヨグ=ソトートの落とし子 1387・月の怪物 223・砂に棲むもの 183・
  ガースト 327・『ボーシン』177 → `HORROR` / クトゥルフの落とし子 836・アメンドーズ 1769 (上位者) → `GREAT_OLD_ONE` /
  古のもの 569 → `ALIEN` / ツァトゥグァの落とし子 662 → `OOZE` / 閾に棲む者 263 (ゴリラ形)・『テングザル兄貴』2290 → `APE` /
  『イワナの怪僧』1345 (不死の魚)・『ホガーク』1865 (不死と化した都市) → `ZOMBIE` / チョンチョン 2065 (飛ぶ人の頭) → `FACE` /
  『あずま寿司』1643 → `GHOST` / 地獄への階段 439 → `MIMIC` / 首なし鬼 1128 → `OGRE` (ほかの鬼と同じ) /
  蛇人間 364 → `NAGA` / 『兀突骨』1078 (身の丈 12 尺) → `GIANT`。
  ケイオス・Doom・デモンズソウルの悪魔、牛頭のデーモン、『リッキー』(もうカエルではない)、
  ファスティトカロン (ドラゴン亀)、『ニコル・ボーラス』は据え置いた。分類フラグと体構造は変えていない。
- **エルフ 36 体にも `player_race` を付けた**。分類フラグ `ELF` からは、モンスターとして始めると
  ハーフエルフ (`determine_player_race_from_monrace()`)、敵として生成すると先頭のエルフ (`initialize_equivalent_player_races()`) になり、
  両者が食い違っていた:
  ノルドール (憤怒の上級王『フェアノール』1811 / 聡明の上級王『フィンゴルフィン』1825 / 泉の『エクセリオン』1833 / 金髪の『ケレゴルム』1996 /
  巧みの『クルフィン』1997 / フェアノール統の戦士 1936 / フィンゴルフィン統の戦士 2345) → `HIGH_ELF` /
  ナイトブレード 564 (ダークエルフの暗殺者) → `DARK_ELF` / アヴァリ族のレンジャー 1566 (様々な種族と混血) → `HALF_ELF` /
  ほかの 27 体 (ファルメル 11 体 1222〜1232 / テレリ・シルヴァン・森エルフ・ラノワールのエルフ / エルフ・ロード 900 / エルフ戦士 1923 /
  エルフ・メイジ 1931 / 貧弱エルフ 1285 / エルフの賎民 1499 / 『DIYUSI』1662 / 『ブロントさん』1705 / 『ホークウィンド卿』1918 /
  『アリオーシュ』1970) → `ELF`。ファルメルはスノーエルフの末裔なのでダークエルフにはしていない。
  分類フラグ `ELF` を持ち `player_race` の無い個体は、巨大サイバーワイアーム天使悪魔リッチ 929 (人間のまま) だけになった。分類フラグと体構造は変えていない。
- **分類フラグ `UNDEAD` でスペクター、`ROBOT` でアンドロイドになっていた 8 体を `player_race` で直した**:
  コウコ 381 (人間のような姿の幽霊) → `GHOST` / 力の亡者『カリス』409・邪淫の亡者 1733 (表示が `z`) → `ZOMBIE` /
  豪雨の死神『ドラウナー』2153 (青いローブの骸骨) → `SKELETON` / 『黄衣の王』735 (ハスター 757 の化身) → `GREAT_OLD_ONE` /
  巨大なローラーの『究極ダンジョン=クリーナー』451・地ならし屋 1885 → `WHEEL` (オート・ローラー 368 と同じ) /
  BT-92 ブレナー最終形態 2342 → `AIRCRAFT` (ほかの形態 2157 / 2341 と同じ)。
  種族を指定していないワイト・レイス・ナズグル・幻影のゴースト・吸魂鬼・デュラハン・デスレスはスペクター、
  人型のロボット・モビルスーツ・戦闘兵器はアンドロイドのまま (ホワイト・レイス 416 は `GHOST`、ドラウグル・ワイト 1216 は `ZOMBIE` を指定済み)。
  死のレプラコーン 680 は分類フラグ `UNDEAD` と `GNOME` を併せ持ち、モンスターとして始めるとスペクター、敵として生成するとノームになっていたので、
  `player_race: "SPECTRE"` で揃えた。分類フラグと体構造は変えていない。
- **種族の分類フラグを持ちながら、先に当たる分類フラグ (`BIRD` / `FISH` / `DOG`) で鳥・魚・犬になっていた 5 体を `player_race` で直した**。
  同族の既存の割り当てに揃えた: ホワイト・ハーピー 51 → `HARPY` (ブラック・ハーピー 157 と同じ) /
  イクシツザチトル 220・吸血イクシツザチトル 406 → `IXITXACHITL` (イクシツザチトル・プリースト 328 と同じ) /
  白鮫 317 → `SHARK` (大白鮫 386 等と同じ) / 狼<ウィア>人 344 → `WEREWOLF` (ワーウルフ 347 と同じ)。
  悪魔の犬・蠍・蜘蛛 (<コーン>の腐肉犬 374 / <スラーネッシュ>の蠍悪魔 438 / 『タカアシ鎧蜘蛛』1978) は解説文が悪魔としているのでインプのまま。分類フラグと体構造は変えていない。
- **解説文に合わない種族になっていた 5 体を `player_race` で直した**:
  テング 194 (モンスターとして始めると分類フラグ `FAIRY` が `DEMON` より先に当たり妖精になっていた。敵として生成した個体は元からインプ。解説文はデーモン) → `IMP` /
  『一般通過爺』1790 (自転車の通行客。分類フラグ `QUANTUM` は神出鬼没のネタ) → `HUMAN` /
  ツリーガード 1782 (エルデンリングの金色の騎兵。巨人ではない) → `HUMAN` /
  錆の怪物 284 (触角の生えた小動物。獣人ではない) → `INSECT` / 空鬼 1052 (クトゥルフ神話の次元をさまようもの) → `HORROR`。
  材質の分類フラグ (`COPPER` / `SILVER` / `GOLD` / `MITHRIL` / `ADAMANTITE` / `FECES` / `WARPSTONE` 等) を持つゴーレム・クリーピングコインは、
  材質を別の仕組み (`materials`) で既に持つので、材質の種族 (`COPPER` 等) にはせずゴーレム・ミミックのままにした。分類フラグと体構造は変えていない。
- **分類フラグ `HUMAN` が先に当たって人間になっていた 7 体を `player_race` で直した**:
  プレインズウォーカー 4 体 (盾魔道士『テヨ』1312 / イゼット副長『ラル・ザレック』2122 / 幽霊暗殺者『ケイヤ』2123 / 龍魂『サルカン・ヴォル』1651) → `PLANESWALKER` (ガラク・アジャニ・ダブリエル・ティボルトと同じ) /
  鬼殺隊の隊士 1165 (亡霊) → `GHOST` / 『つらぬきの騎士』2193 (ボーレタリアのデーモン) → `IMP` / 極道兵器『岩鬼将造』1974 (肉体を全て機械に変えた) → `ANDROID`。
  名前や解説文に「神」「鬼」「犬」等の語があるだけの人間と、改造された人間 (ボルガ博士 1090 / 生き甲冑の力士 1934) は人間のまま。
  沈黙の長『ユルト』1871 (「ウサギさん」はジョーク)・森の『安藤』1556・聖女の守り手『ガル・ヴィンランド』1777 も人間のまま。分類フラグと体構造は変えていない。
- **分類フラグから自動で決まる種族が解説文と合わなかった 7 体を `player_race` で直した**:
  『ネッシー』1904 (首長竜)・『ラムフォリンクス』1365 (翼竜) → `DINOSAUR` (分類フラグ `DRAGON` でドラコニアンになっていた) /
  『ゲッターエンペラー』2236・家康所用巨具足『金陀美』2289 → `IRON` (ドラゴン・エンジンと同じく機械。分類フラグ `GOLEM` でゴーレムになっていた) /
  超電磁空手の達人『刀耳』2284 (サイボーグ体) → `ANDROID` / トゥルカスのマイア 2180 (下級の神霊) → `AVATAR` (ヴァラールと同じ。2 体とも分類フラグ `GIANT` で巨人になっていた) /
  ソフトウェア・バグ 246 → `VIRUS` (分類フラグ `INSECT` で昆虫になっていた)。
  ストームファングの『竜の神』1980 (デーモンと化した竜神) は竜として種族ドラゴンのまま。グリッドバグ 34・BT-91 マジュー 3 形態・デギン・ザ・グレート・スモウ・リヴァイアサンも据え置いた。
  分類フラグと体構造は変えていない。
- **分類フラグから自動で決まる種族が解説文と合わなかった 7 体をさらに `player_race` で直した**:
  蜘蛛の神『アトラク・ナクア』809 (分類フラグ `SPIDER` で蜘蛛)・丘からの恐怖『チャウグナール・ファウグン』681 (`HORROR` でホラー) → `GREAT_OLD_ONE` (ほかのクトゥルフの神格と同じ) /
  プーケル人 398 (人型の石像) → `STONE` / 惑星シャンカラの遺物『邪神兵』2031・『闘神兵』2032 (古代兵器) → `IRON` (3 体とも分類フラグ `GOLEM` でゴーレムになっていた) /
  スパイダー・ボム 1016 (蜘蛛の形の爆弾) → `EXPLOSIVE` / 惑星生命体『ソラリス』1239 (`QUANTUM` で量子) → `ALIEN`。
  金属製の十二足獣 1869 (材質のゴーレムと同じくゴーレム)・バキュラ 1774 (壁)・グレムリン 153 (獣)・『岩倉玲音』1139 (量子) は据え置いた。分類フラグと体構造は変えていない。
- **分類フラグ `CAT` で猫になっていた 3 体を `player_race` で直した**:
  招き猫 1263 (陶器の置物) → `STONE` (石像・モアイと同じ) / 猫の女神『バスト』777 → `AVATAR` (人の姿をした神格と同じ) /
  屏風の虎 1372 (屏風の絵から抜け出す虎) → `PAPER` (動く落書きの『ひでのオリキャラ』と同じ)。
  人型のロボット兵器 (スコープドッグ 2247 / ニオーム 2087 / スマートクリーナー 2016 等) はアンドロイド、解説文から種族が決まらない
  カロン 1025 (渡し守)・バルマー卿 1418 (アンデッドとしか述べない)・闇のエルフの影 886 (暗いエルフの影) はスペクター、子泣きじじい 2359・『鬼怒沼の機織姫』1521・のみ男 2223 も据え置いた。分類フラグと体構造は変えていない。
- **分類フラグから自動で決まる種族が解説文と合わなかった 8 体を `player_race` で直した**:
  抜け雀 1373 (屏風に描かれた雀) → `PAPER` (屏風の虎と同じ) / 精霊馬 1269 (キュウリに棒を刺した馬) → `PLANT` /
  『This Man』1351 (頭部だけの男) → `FACE` / 動く小便小僧 2036 (命を吹き込まれた像) → `STONE` /
  軍神『ダイナソア』1908 (封印された戦の神) → `AVATAR` / ワームとぐろエンジン 1315〜1317 (ファイレクシアの兵器) → `IRON` (ドラゴン・エンジンと同じ)。
  赤帽子 1932 (ドワーフ)・放浪者『グルー』1062 (トロル)・復讐蔦 1742 (植物に宿ったエレメンタル)・海坊主・『タローマン』・シャンブラー・くねくね・『隠呼大仏』は据え置いた。
  分類フラグと体構造は変えていない。
- **指輪物語の人の姿をした者 5 体を `player_race` で直した** (いずれも分類フラグ `HUMAN` で人間になっていた):
  メルドールの神王『アンナタール』858 (サウロン)・灰色の『ガンダルフ』772・万色の『サルマン』771 (イスタリ) → `AVATAR` (マイアなのでトゥルカスのマイア 2180 と同じ) /
  『サウロンのロ』1362 (黒きヌーメノール人) → `DUNADAN`。職業と領域魔法は変えていない。
  『アンナタールの口』818 は原作から離れて神性を盛った設定なので `AVATAR`。**『サウロンのロ』1362 はカタカナの「ロ」と漢字の「口」を取り違えたネタで、
  『アンナタールの口』とは別人物として扱う** (同一人物として種族を揃えないこと)。
  混沌のサマ師『ディオニソス』1068 (スペクター)・ネプト竜 1397・『ゴムホース』1500・『総理大臣』1830・竜血騎士・『死神ももえ』・『祝融』は据え置いた。
  分類フラグと体構造は変えていない。
- **さらに 7 体の種族と、人間 3 体の体構造を直した**。種族: 蟲の大群 38 → `INSECT` / 巨大白ダニ 176 → `SPIDER` (ダニは蛛形類) /
  ドリダー 234 → `DARK_ELF` (原典のドリダーはドロウ) / オグリロン 1057 → `HALF_ORC` (オーガとオークの混血。ハーフオークはオークと異種族の混血全般) /
  霧の巨人 552・『雛山さん』1999 → `HORROR` / バグピエロ『カフモ』2150 → `VIRUS` (触れた者をバグらせる電脳の存在)。
  体構造: 『チョコラータ』1368 (粘体型から)・課長猫 1688 (四足型から、猫耳を付けた全裸の男)・『アーロン・ムスク』1924 (二足型から) → `HUMANOID`。
  敵としての挙動で変わるのは `equip_*` や拾った品を装備できるようになる点だけにした。チョコラータと課長猫は職業フラグを持たないので
  武装度由来の装備は持たない。アーロン・ムスクは `ROGUE` を持つので人型にすると武装度充填の対象になるため、`armament_level: 0` で従来どおり無装備にした。
  モンスターとして始めたときの職業は、チョコラータと課長猫が職業なし (人型でない体) から既定の戦士 (職業の手掛かりが無い人型) に変わる。
  アーロン・ムスクは `ROGUE` から決まる盗賊のまま。
  追突事件の犬『三浦』1837 は犬の真似を強いられた設定なので四足型のまま。
- **人間 (`p`) の種族を解説文と一通り照らし合わせた** (#9935、442 体)。人間と合わなかった 5 体に `player_race` を付けた:
  『グレンデルの母』1698 → `OGRE` (子の『グレンデル』431 と同じ) / 疫病の沼の赤子 1778 (デーモンの力で沼から生まれる不浄の赤子)・
  オーラントの公使 1092 (醜く太った異形の者)・ガ＝タロウの老婆 1758 (人にして人にならざる何か) → `HORROR` / 『ゴッドマン』1283 (宇宙人) → `ALIEN`。
  クローン・改造人間・パワードスーツの兵士、ダークソウル系の不死人、腐れ谷の腐敗人、グウィンの黒騎士・銀騎士、老王『オーラント』2262 は人間のまま。
  分類フラグと体構造は変えていない。
- **吸血鬼・ゾンビ (分類フラグ `VAMPIRE` / `ZOMBIE`、15 体) とエルドラージ・ファイレクシア (`ELDRAZI` / `PHYREXIAN`、15 体) の種族も解説文と照らし合わせた** (#9935)。合わなかった 2 体に `player_race` を付けた:
  膨らんだ意識曲げ 1819 (エムラクールの影響で変容した昆虫) → `INSECT` (昆虫の逸脱者 1486 と同じ) / 完成化した『ウェザーライト』1892 (新ファイレクシアに堕ちた飛空船) → `SHIP`。
  吸血鬼・ゾンビの 15 体 (バンパイア・バット / キャリオン / サーペント・ゾンビを含む) と、エルドラージ三柱・眷属・繰り返しつくした完成態・ファイレクシアの成体武器・ダニ・法務官は据え置いた。
  分類フラグと体構造は変えていない。
- **妖精・目玉・ビホルダー・マインドフレイヤー (分類フラグ `FAIRY` / `EYE` / `BEHOLDER` / `MINDFLAYER`、20 体) の種族も解説文と照らし合わせた** (#9935)。合わなかった 2 体に `player_race` を付けた:
  ギュネ・フォス 2023 (東洋の天女の姿をした天のネイティアル) → `ARCHON` (『ジアーダ』1921 と同じ) / ケット・シー 1262 (二足で歩き人語を解す妖精猫) → `CAT`。
  ペリット 1928 (小さな妖精の姿の天のネイティアル) と他の妖精はスプライト、目玉・ビホルダー・マインドフレイヤーは据え置いた。分類フラグと体構造は変えていない。
- **植物・樹人 (分類フラグ `PLANT` / `TREEFOLK`、11 体) の種族も解説文と照らし合わせた** (#9935)。合わなかった 1 体に `player_race` を付けた:
  パックンフラワー 1420 (土管に潜む人喰い花。分類フラグ `TREEFOLK` でエントになっていた) → `PLANT`。
  ほかの植物 8 体は植物、『柳じじい』206・フオルン 329 はエントのまま。分類フラグと体構造は変えていない。
- **獣 (分類フラグ `RAT` / `BAT` / `BEAR` / `BOVINE` / `ELEPHANT` / `DEER` / `BOAR` / `HIPPO` / `TANUKI` / `SQUIRREL` / `WEREWOLF` / `MONKEY_SPACE`、#9935 で未確認だった 47 体) の種族も解説文と照らし合わせた** (#9935)。合わなかった 1 体に `player_race` を付けた:
  精霊牛 1270 (巨大なナスに四本の棒を刺して生まれた牛。分類フラグ `BOVINE` で牛になっていた) → `PLANT` (キュウリの精霊馬 1269 と同じ)。
  ピカチャウ (ルルイエのすがた) 1421 はネタとしてネズミのまま。アウルベア 188・麒麟 989・猿空間の 2 体 (1880 / 2251) も据え置いた。分類フラグと体構造は変えていない。
- **水棲・その他の小分類 (分類フラグ `LEECH` / `SLUG` / `GHOST` / `HARPY` / `MERFOLK` / `OCTOPUS` / `SCORPION` / `IXITXACHITL` / `EXPLOSIVE` / `DINOSAUR` / `SQUID` / `HAND` / `KRAKEN` / `TURTLE` / `ALARM` / `SHIP` / `WHEEL` / `FACE` / `PLANESWALKER` / `CANCER`、41 体) の種族も解説文と照らし合わせた** (#9935)。合わなかった 1 体に `player_race` を付けた:
  怒竜級陸軍空中戦艦 1903 (空を飛ぶ戦艦。分類フラグ `SHIP` で船になっていた) → `AIRCRAFT` (ほかのヘリ・羽ばたき飛行機械と同じ)。
  鯨の形の宇宙戦艦『グレート・シング』1554 は船、ニクシー 248・セイレーン 1272 はマーフォークのまま。分類フラグと体構造は変えていない。
- **付けなかったもの**: 抽象的な存在・球体・機械兵器・アイテムの姿の怪物など
  種族を決めにくいもの、`Lord` の称号を持つだけの悪魔・神格 (`NOBLE` を付けない)、
  対応する種族フラグが無いもの。種族を持たない個体は
  残り 257 体で、大半はこの類。

### モンスターの種族属性耐性の反映 (`applies_player_race_resistances`) — 提案 C1第2弾

`MonraceDefinition` に `bool applies_player_race_resistances`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で「付与された `player_race`（C1）の属性耐性を
被ダメージへ反映する」を有効化できる。C1 第1弾（種族付与・効果なし）に対し、
**耐性という最初の戦闘効果**を JSON オプトイン方式（既定 `false`=無効でバランス不変）で
導入したもの。

```jsonc
"player_race": "HIGH_ELF",
"applies_player_race_resistances": true
```

- **反映対象（第2弾: 基本 5 属性）:** 火 `TR_RES_FIRE` / 冷 `TR_RES_COLD` /
  電 `TR_RES_ELEC` / 酸 `TR_RES_ACID` / 毒 `TR_RES_POIS`。付与種族の
  `CreatureRace::tr_flags()` に当該耐性があれば、`effect-monster-resist-hurt.cpp` の
  各属性ハンドラで被ダメージを**約 1/3 に軽減**（プレイヤーの部分耐性と同水準）。
- **反映対象（第3弾: 二次属性 7 種）:** 地獄 `TR_RES_NETHER` / 混沌 `TR_RES_CHAOS` /
  破片 `TR_RES_SHARDS` / 轟音 `TR_RES_SOUND` / 混乱 `TR_RES_CONF` /
  劣化 `TR_RES_DISEN` / 因果 `TR_RES_NEXUS`。各ハンドラの**ネイティブ耐性経路へ
  OR-in** する形で反映（種族耐性でネイティブと同じ軽減・副作用抑止を発火）。
  轟音は `do_stun`、混乱は `do_conf`、混沌は polymorph/混乱の**状態異常も抑止**する。
  種族由来耐性では monrace ネイティブ耐性の思い出フラグ (`r_resistance_flags`) を
  記録しない（`native_resist` ガード）。付随攻撃（rocket/icee/void/abyss 等の
  複合・特殊ロジック）は対象外（将来拡張余地）。
- **反映対象（第4弾: 状態異常耐性・恐怖）:** 恐怖 `TR_RES_FEAR`。全恐怖源が通る
  中央ゲート `effect_damage_piles_fear`（`effect-monster.cpp`）の `do_fear→恐怖` 変換を
  種族恐怖耐性で無効化（`NO_FEAR` と同経路に OR-in）。ダメージ属性でない状態異常
  耐性を反映した最初の例。
- **反映対象（第5弾: 自由行動＝睡眠/拘束耐性）:** 自由行動 `TR_FREE_ACT`（耐麻痺）。
  プレイヤーの麻痺免疫に相当するモンスター状態異常＝魔法睡眠 `effect_monster_old_sleep`
  と拘束 `effect_monster_stasis`（`effect-monster-oldies.cpp`）の `has_resistance` 集約へ
  `NO_SLEEP`・UNIQUE・レベルセーヴと同列に OR-in（抵抗時は「効果がなかった」表示）。
  psi 睡眠・円月の特殊睡眠は据え置き（主要ハンドラのみ方針）。
- **反映対象（第6弾: 光/闇耐性）:** 光 `TR_RES_LITE` / 闇 `TR_RES_DARK`。
  `effect_monster_lite` / `effect_monster_dark`（`effect-monster-lite-dark.cpp`）の
  ネイティブ resist 条件へ OR-in。光耐性は光弱点 `HURT_LITE` より優先（`else if`）。
  種族由来 resist では思い出フラグを記録しない（`native_*_resist` ガード）。
- **反映対象（第7弾: 複合攻撃＝カバレッジ完成）:** rocket は破片 `TR_RES_SHARDS`、
  icee_bolt は付随スタンを `TR_RES_SOUND`・冷気本体を `TR_RES_COLD`（1/3 軽減）で反映。
  第3弾で主要ハンドラのみ対象とした分の残りを埋めてカバレッジを完成。
- **反映対象（第8弾: 反射＝ボルト反射）:** 反射 `TR_REFLECT`。**別フラグ
  `applies_player_race_reflection`（既定 `false`=オプトイン）** で制御する（属性耐性の
  `applies_player_race_resistances` とは別軸のため独立フラグ）。`effect-processor.cpp`
  のボルト反射判定（`monrace.misc_flags.has(REFLECTING)`）へ
  `|| monster.has_race_granted_reflection()` を OR-in。付与種族が `TR_REFLECT` を持てば
  モンスターの `REFLECTING` と同様にボルトを反射する。述語 `has_race_granted_reflection()`
  は `CreatureEntity` のメソッド（`applies_player_race_reflection` ガード＋`prace!=NONE`＋
  `CreatureRace(this).tr_flags().has(TR_REFLECT)`）。ダメージ属性でも状態異常でもない
  防御特典を反映した最初の例。
- **反映対象（第9弾: 水耐性）:** 水 `TR_RES_WATER`。`effect_monster_water`
  （`effect-monster-resist-hurt.cpp`）のネイティブ `RESIST_WATER` 判定へ
  `native_resist` パターンで OR-in（`!native_resist && !target_race_resists_element(...)`
  なら早期 return、成立時は `dam*3/(1d6+6)` の部分軽減）。**14 のプレイヤー種族が
  `TR_RES_WATER` を付与する**（当初 roadmap は「水系は player 種族が該当耐性を持たない
  ため対象外」としていたが誤りで、本弾で訂正・実装）。種族由来 resist では思い出フラグを
  記録しない（`native_resist` ガード）。WATER_ELEM/UNMAKER の完全耐性分岐は monrace 固有
  ID 判定のため race-monster には非該当（部分軽減側になる）。
- **反映対象（第10弾: 再生）:** 再生 `TR_REGEN`。**別フラグ
  `applies_player_race_regeneration`（既定 `false`=オプトイン）**（属性耐性・反射とは別軸の
  常時発動特典のため独立フラグ）。`has_regen_flag()` のモンスター分岐（native REGENERATE
  判定）へ `|| has_race_granted_regeneration()` を OR-in。付与種族が `TR_REGEN` を持てば
  monrace の `REGENERATE` と同様に自然回復量が 2 倍になる（`compute_regen_amount` の
  `has_regen_flag()` 分岐）。**10 のプレイヤー種族が `TR_REGEN` を付与**。反射・再生の
  述語は共通の private ヘルパ `race_grants_tr_flag(tr_type)`（has_monster_profile ＋
  prace!=NONE ＋ `CreatureRace(this).tr_flags().has(flag)`）に集約し、有効化フラグの判定は
  各公開メソッド側で行う。
- **反映対象（第11弾: 加速）:** 加速 `TR_SPEED`。**別フラグ
  `applies_player_race_speed`（既定 `false`=オプトイン）**。`place_monster_one` の生成時
  速度設定（サイズ補正の後段）で `has_race_granted_speed()` が真なら保守的な固定
  ボーナス **+3** を `speed` に加算。**注意:** プレイヤーの種族速度は `CreatureRace::speed()`
  経由で**種族依存（KLACKON/SPRITE のみ level/10）かつ位置/レベル依存で動的**であり、
  TR_SPEED フラグ自体は速度値を持たない（多くの動物種族は表示用）。モンスター速度は
  静的な `speed` フィールドで動くため、動的反映は侵襲的すぎるとして**保守的な固定近似
  (+3)** を採用（`one-monster-placer.cpp` の調整用 constexpr）。
- **反映対象（C3第1弾: テレパシー＝AI 索敵）:** テレパシー `TR_TELEPATHY`。**別フラグ
  `applies_player_race_telepathy`（既定 `false`=オプトイン）**。`process_stealth`
  （`monster-processor.cpp`、モンスターがプレイヤーに気付くか判定）の冒頭で
  テレパシーを持てば `return true`（常に気付く）。効果は**忍者の
  超隠密状態（`ninja_data->s_stealth`）を無視**する点に限定される（通常時はモンスターは
  元々プレイヤー位置を把握しているため、awareness ギャップは超隠密のみ）。**C トラックで
  初めて AI 挙動に触れた反映**。プレイヤー無敵化（透明）は本ゲームで
  モンスター AI 要因でないため see_invis 反映は対象外。述語 `has_race_granted_telepathy()`
  は共通ヘルパ `race_grants_tr_flag(TR_TELEPATHY)` ＋有効化フラグ。
- **反映対象（C3第2弾: テレパシー＝睡眠時の壁越し・長距離覚醒）:** 同じテレパシーを
  **睡眠中モンスターの覚醒判定**にも反映。`process_monsters_timed_effect_aux()`
  （`monster/monster-status.cpp`）の `SLEEP_OR_PARALYSIS` 分岐で、テレパシー持ちは
  **種族の索敵半径 `aaf` や視線の有無によらず `MAX_MONSTER_SENSING`(=100) 内なら
  覚醒判定に入る**（既存 2 条件の手前に条件を 1 つ足す純増分で、既存条件は不変）。
  実データの `aaf` は中央値 20 なので中央的な個体で索敵半径が約 5 倍になり、視線条件
  （20 グリッド）を超えて壁越しに効く。**ゲート通過後の「気付き」判定
  `(notice^3) > csleep_noise` と覚醒量 `d` は一切変更しない**ため、隠密の効果は従来どおり
  残る（覚醒が即時にならない保守的スコープ）。
- **テレパシー述語の集約:** 付与種族由来（C3）と ESP 突然変異（C5）の論理和を
  `CreatureEntity::has_telepathic_awareness()` に集約し、`process_stealth()` と
  睡眠覚醒判定の双方で共用する。monrace ネイティブの ESP 相当フラグは**含めない**
  （含めると既存モンスターの AI 挙動が変わるため）。装備由来のプレイヤーテレパシー
  `has_telepathy()` とも別物。
- **共通述語の配置:** `target_race_resists_element(EffectMonster*, tr_type)` は
  `effect-monster-util.{h,cpp}` に配置（属性ダメージ／状態異常の両 TU から使う共通述語）。
  ダメージ軽減 `apply_monster_race_resistance(em_ptr)`（基本 5 属性用の 1/3 軽減）は
  `effect-monster-resist-hurt.cpp` の匿名 namespace。基本属性は免疫 (`IMMUNE_*`)
  優先・弱点 (`HURT_*`) と排他 (`else if`)。毒は D7 の DoT 蓄積 (`dam/2`) より前に
  軽減を適用するため継続毒も減る。二次属性・恐怖は各ネイティブ耐性条件へ
  `|| target_race_resists_element(...)` を OR-in。
- **安全性:** `prace == NONE` は `false` を返すため、耐性反映は「有効な種族を持つ
  個体」に限定され OOB 等は起きない。既定 `false` のため誰にも反映されず
  **既定バランス完全不変**。
- **未反映:** 職業特典・種族の非耐性特典（ESP・赤外線視等）は対象外（将来段階）。
  軽減率（現状 1/3）はハンドラの `apply_monster_race_resistance` で調整可能。
- スキーマに `applies_player_race_resistances` を登録済。

### モンスターの能力値成長 (`grows_stats`) — 提案 C2

`MonraceDefinition` に `bool grows_stats`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で個別モンスターのレベルアップ時能力値成長を
有効化できる。C トラック第 2 弾で、**JSON オプトイン方式**（既定 `false`=無効で
バランス不変）。

```jsonc
"grows_stats": true
```

- モンスターのレベルアップ（`try_monster_level_up()`、戦闘で経験値蓄積時）に
  `grows_stats` が立つ個体のみ、獲得レベル数に応じて
  `CreatureEntity::grow_stats_by_levels()` が 6 能力値を成長させる。
- 成長量は保守的な既定値 `stat_growth_per_level = 2`（内部 10 単位 = 表示 0.1/レベル、
  `src/system/creature-entity.cpp`）。獲得レベル数は基準レベル上限で有界のため成長も
  有界。バランス調整はこの定数で行う。
- HP 成長（第 4 段）は従来通り全モンスター共通（`grows_stats` 非依存）。本フラグは
  **能力値成長のみ**を制御する。
- **現状の能力値のゲーム効果は限定的**（生成時の CON→最大HP 補正・一部判定）。
  能力値を戦闘へ広く反映する拡張は将来提案で段階導入する。
- スキーマに `grows_stats` を登録済。

### モンスターの戦闘習熟＝近接命中補正 (`grows_melee_proficiency`) — 提案 C2第2弾

`MonraceDefinition` に `bool grows_melee_proficiency`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で「レベル成長で得た戦闘習熟を近接命中へ反映」を
有効化できる。C2第1弾（stat 成長）に続くモンスター成長の拡張で、**JSON オプトイン方式**
（既定 `false`=無効でバランス不変）。

```jsonc
"grows_melee_proficiency": true
```

- **背景（重要）:** プレイヤーの `weapon_exp`（武器熟練度）は**モンスターの innate
  blow には適用されない**（モンスター近接は `power = mbe_info[effect].power`・
  `rlev = monrace.level` 固定で weapon_exp を参照しない）。よってモンスターの「熟練度」は
  **撃破によるレベル成長（第4段）**で表現する。
- **効果:** `CreatureEntity::get_melee_proficiency_bonus()` が、フラグ ON の個体につき
  生成時基準 `monrace.level/2` を超えて成長した分（`get_level() - monrace.level/2`、
  0 下限）を返し、近接命中判定の `rlev` に加算する。両経路（monster-vs-monster =
  `melee-util.cpp`、monster-vs-player = `monster-attack-player.cpp`）に配線。命中式は
  B3 共通化済の `check_hit_from_monster_to_*` をそのまま利用。
- 現状 `rlev` は `monrace.level` 固定で、モンスターがレベルアップしても命中が向上
  しないギャップを埋める。満成長で `rlev` は最大 `1.5×monrace.level`（有界）。
- **安全性:** プレイヤー・未成長・フラグ OFF では 0 を返すため**既定バランス不変**。
- スキーマに `grows_melee_proficiency` を登録済。

### モンスターの能力値の戦闘反映＝STR→近接ダメージ (`applies_stat_combat_bonus`) — 提案 C2第3弾

`MonraceDefinition` に `bool applies_stat_combat_bonus`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で「能力値(STR)を近接ダメージへ反映」を
有効化できる。C2 の「能力値を戦闘へ反映」拡張の第1弾で、**JSON オプトイン方式**
（既定 `false`=無効でバランス不変）。

```jsonc
"applies_stat_combat_bonus": true
```

- **効果:** `CreatureEntity::get_melee_stat_damage_bonus()` が、フラグ ON の個体につき
  プレイヤーと同じ `adj_str_td` テーブル（monster の内部×10 stat を
  `stat_value_to_table_index()` で索引化）で STR 補正 `adj-128` を返し、近接ダメージへ
  加算する。両経路（monster-vs-monster / monster-vs-player）の `damage_dice.roll()`
  直後に加算し、負値は 0 下限クランプ（explode 時は据え置き）。
- **能力値スケールの扱い:** モンスター stat は内部×10（30-400）だが、CON→HP 補正
  （`calc_max_hp_con_bonus`）と同じ `stat_value_to_table_index()` で adj テーブル索引に
  変換するため、プレイヤー用 adj テーブルをそのまま流用できる。
- **安全性:** プレイヤー・フラグ OFF では 0 を返すため**既定バランス不変**。
- **近接命中への拡大（同フラグ）:** `get_melee_stat_hit_bonus()` が同じ
  `applies_stat_combat_bonus` フラグの個体につき `adj_str_th` / `adj_dex_th` で STR/DEX の
  命中補正（各 `adj-128` の和）を返し、両経路の命中判定 `power` へ加算する。ダメージ
  （STR）と命中（STR/DEX）を 1 フラグで一括制御。
- **AC への拡大（同フラグ）:** `CreatureEntity::get_ac()` のモンスター分岐で、同じ
  `applies_stat_combat_bonus` の個体につき `adj_dex_ta` テーブルの DEX 補正（`adj-128`）を
  加算（負値 0 下限）。get_ac() は攻撃側の命中判定で被対象の AC として参照されるため、
  高 DEX 個体は被弾しにくくなる（命中と対の守勢反映）。
- **セーヴィングスローへの拡大（同フラグ）:** `CreatureEntity::get_save_stat_bonus()` が
  同じ `applies_stat_combat_bonus` の個体につき `adj_wis_sav` テーブルの WIS 補正
  （**直接加算値・`-128` オフセット無し**、`stat_value_to_table_index` で索引）を返し、
  状態異常・精神攻撃のセーヴ判定（`monrace.level > randint1(...)` 比較）の実効レベルへ
  加算する。モンスターのセーヴはプレイヤーの `skill_sav` ではなくレベル基準判定で
  行われるため、WIS 補正を実効レベルに上乗せする形で反映する。高 WIS 個体は魔法睡眠・
  混乱・変身・恐怖・精神攻撃・魅了/服従等に抵抗しやすくなる。**注:** `adj_wis_sav` は
  他の adj テーブル（STR/DEX 系は中心 128）と異なり **0-19 の直接加算テーブル**なので
  `-128` しない。**適用先（レベル基準セーヴを一括反映）:**
  - `effect-monster-oldies.cpp`: poly / slow / sleep / conf / stasis / stun
  - `spells-diceroll.cpp` の `common_saving_throw_impl`: 魅了/服従系 6 呼出
    (charm / control undead/demon/animal / charm living / domination) を DRY に一括反映
  - `effect-monster-psi.cpp`: psi 攻撃耐性
  - `effect-monster-spirit.cpp`: mind_blast / brain_smash（精神攻撃）
  - `effect-monster-evil.cpp`: turn undead / turn evil / turn all（恐怖セーヴ）
  - **除外:** teleport 耐性（`effect-monster-evil.cpp` の RESIST_TELEPORT 判定）は
    精神/状態異常セーヴではないため対象外。
- **未反映:** 射撃・魔法命中への能力値反映等は次段（都度 opt-in・段階導入）。
- スキーマに `applies_stat_combat_bonus` を登録済。

### モンスターの MP 消費詠唱 (`consumes_mp`) — 提案 C4

`MonraceDefinition` に `bool consumes_mp`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で個別モンスターの呪文詠唱に MP 消費を
課せる。C トラック第 3 弾で、**JSON オプトイン方式**（既定 `false`=無効で
バランス不変）。

```jsonc
"consumes_mp": true
```

- `make_attack_spell()`（`src/mspell/mspell-attack.cpp`）で、`consumes_mp` が立つ
  個体は詠唱前に **レベル比例の保守的コスト** `max(1, rlev / mp_cost_divisor)`
  （既定 `mp_cost_divisor = 10`）を要求する。
- **MP 不足時はその手番の詠唱をスキップ**して近接等にフォールする（全呪文一律
  コストのため、支払えなければどの呪文も使えない）。
- 詠唱が成立した場合のみ `sub_current_mp()` で消費する。モンスターは生成時に
  満タンの MP（`calc_creature_mana()`）と自然回復を持つため、MP は詠唱を無制限に
  許さない緩やかな制限として働く。
- バランス調整は `mp_cost_divisor` 定数で行う（小さいほど高コスト）。
- 既定 OFF のため実データ・既定バランスは不変。スキーマに `consumes_mp` を登録済。

### モンスターの突然変異 (`mutations`) — 提案 C5

`MonraceDefinition` に `EnumClassFlagGroup<PlayerMutationType> mutations`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で個別モンスターに突然変異を付与できる。
C トラック第 4 弾で、**JSON オプトイン方式**（既定=なし=バランス不変）。

```jsonc
"mutations": [ "BERSERK", "REGEN" ]
```

指定可能なトークンは `monrace_mutation`
(`src/definitions-reader/monrace-tokens-table.cpp`、`PlayerMutationType` の enum 名) を参照。

- 生成時に `CreatureEntity::assign_fixed_mutations()`（`place_monster_one`）が
  `monrace.mutations` を `add_mutation` で付与する。
- per-turn 処理は**プレイヤー用 `process_world_aux_mutation()` とは分離した専用関数
  `process_monster_mutation(player, monster)`**（`src/mutation/mutation-processor.cpp`）
  が担う。巨大なプレイヤー版（UI プロンプト・脱糞・`BadStatusSetter` の徳/構え副作用等
  深いプレイヤー結合）は改造せず、モンスターに意味のある能動変異のみ curated 実装:
  **BERS_RAGE**（激怒→恐怖解除+加速）/ **COWARDICE**（恐怖）/ **RTELEPORT**
  （テレポート）/ **SPEED_FLUX**（速度変動）/ **INVULN**（一時無敵）/
  **SP_TO_HP**（MP を消費して傷を癒す）。効果は `set_monster_monfear/fast/slow` /
  `set_monster_invulner` / `teleport_away` / `heal_hp`+`sub_current_mp` 等モンスター
  安全なプリミティブで適用し、メッセージは視認時のみ（HP 変化は視認対象なら
  `HealthBarTracker` で再描画）。
- 発火は `process_world()`（`TURNS_PER_TICK`=10 ゲームターン周期）のプレイヤー変異処理
  直後に変異持ちモンスターを走査して行うため、発動確率はプレイヤー版と同一周期で整合。
- **受動変異の反映（常時効果、per-turn 処理ではなく既存クエリ仮想へ OR-in）:**
  - **REGEN**（急回復）: `has_regen_flag()` のモンスター分岐へ `has_mutation(REGEN)` を
    OR-in。native `REGENERATE` / 種族由来再生（C1第10弾）と同様に自然回復量を 2 倍化
    （`compute_regen_amount`）。
  - **ESP**（テレパシー）: C3 のテレパシー判定へ OR-in（`has_telepathic_awareness()` に
    集約）。忍者の超隠密を無視して常に気付き（C3第1弾）、睡眠中なら索敵半径・視線に
    よらず覚醒判定に入る（C3第2弾）。
  - **自由行動**（睡眠/拘束耐性）: **MOTION**（正確で力強い動作＝`TR_FREE_ACT`）。
    C1第5弾で `TR_FREE_ACT` を配線済みの `effect_monster_old_sleep` / `effect_monster_stasis`
    （`effect-monster-oldies.cpp`）の `has_resistance` 集約へ `has_mutation(MOTION)` を OR-in。
    魔法睡眠・拘束を無効化する。
  - **FEARLESS**（恐れ知らず）/ **VULN_ELEM**（元素弱点）は特段の配線不要で既に反映済み。
    `has_resist_fear()` / `has_vuln_fire()` 等の仮想が自由関数 `::has_resist_fear(*this)` /
    `::has_vuln_X(*this)` を呼び、これらがクリーチャー共通で `FEARLESS` / `VULN_ELEM` 変異を
    参照するため、変異を持つモンスターは自動的に恐怖耐性 / 元素弱点を得る。
  - **AC 修正**（皮膚系）: `get_ac()` のモンスター分岐へプレイヤー版 `calc_to_ac()` と
    同じ加算値で反映。**WART_SKIN**（イボ肌 +5）/ **SCALES**（鱗肌 +10）/
    **IRON_SKIN**（鉄の肌 +25）。C2第3弾の DEX→AC 反映と同じ get_ac() 分岐。
  - **加速修正**（生成時速度）: `place_monster_one()` の速度設定（C1第11弾の種族加速の
    直後）へプレイヤー版と同じ加減速値で反映。**XTRA_LEGS**（+3）/ **SHORT_LEG**（-3）/
    **XTRA_FAT**（-2）/ **WEAK_LOWER_BODY**（-2）。変異は `assign_fixed_mutations()` で
    付与済みのため生成時に参照可能。静的な `speed` フィールドへ加算する固定反映。
  - **能力値修正**（生成時能力値）: `place_monster_one()` の `assign_fixed_mutations()` 直後で、
    プレイヤー版と同じ表示値を内部 ×10 単位に換算し C1 `stat_modifiers` と同じ機構で
    `stat_max/cur/max_max/use` へ加算。**HYPER_STR**（腕力+4）/ **PUNY**（腕力-4）/
    **WEAK_LOWER_BODY**（腕力+2）/ **HYPER_INT**（知能・賢さ+4）/ **MORONIC**（知能・賢さ-4）/
    **RESILIENT**（耐久+4）/ **XTRA_FAT**（耐久+2）/ **ALBINO**（耐久-4）/
    **FLESH_ROT**（耐久-2・魅力-1）/ **SILLY_VOI**（魅力-4）/ **BLANK_FAC**（魅力-1）/
    **LIMBER**（器用+3）/ **ARTHRITIS**（器用-3）。適用位置が所持金・最大MP・最大HP 算出の
    前段のため、CHR→所持金・INT→最大MP・CON→最大HP に流れ、STR/DEX/WIS は C2 opt-in
    (`applies_stat_combat_bonus`) の戦闘反映で用いられる。
  - **魔法防御**（セーヴ）: **MAGIC_RES**。`CreatureEntity::get_save_mutation_bonus()` が
    プレイヤー版 skill_sav の加算（`15 + level/5`）と同じ補正を返し、レベル基準セーヴ判定の
    実効レベルへ加算。C2第3弾の `get_save_stat_bonus()`（WIS）と同じ 3 サイト
    （`spells-diceroll` の魅了/服従・状態異常、`effect-monster-psi`、`effect-monster-util` の
    `monster_saves_status_by_level`）へ配線。C2 の `applies_stat_combat_bonus` ゲートとは
    独立（MAGIC_RES 保有のみで発火）。
  - **元素オーラ**（被攻撃反撃）: **FIRE_BODY**（火オーラ = `MonsterAuraType::FIRE`）/
    **ELEC_TOUC**（電オーラ = `MonsterAuraType::ELEC`）。native の `aura_flags` を読む 3 経路
    すべてへ「native オーラ ∨ 対応変異」で OR-in: プレイヤー被弾（`player-damage.cpp`
    `process_aura_damage`）・モンスター対モンスター（`monster-attack-monster.cpp` の
    `aura_fire/elec_by_melee`）・騎乗中の騎手被弾（`hp-mp-processor.cpp`）。思い出フラグ
    (`r_aura_flags`) は **native オーラ時のみ記録**（変異由来は monrace 固有でないため非記録、
    C1 の native ガードと同方針）。COLD オーラに対応する突然変異は無いため対象外。
- **上記以外の未対応の能動変異は付与しても per-turn では発火しない**。スキーマに
  `mutations` を登録済。**C5 の主要な変異反映（能動 7 種＋受動 26 種）は概ね完了。**

### モンスターの魔法領域詠唱 (`realm_abilities`) — 提案 C6

`MonraceDefinition` に `RealmType realm_abilities`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で個別モンスターに魔法領域由来の詠唱能力を
付与できる。C トラック第 5 弾で、**JSON オプトイン方式**（既定 `NONE`=無効で
バランス不変）。

```jsonc
"realm_abilities": "CHAOS"
```

指定可能なトークンは `monrace_realm`（`RealmType` の enum 名。LIFE / SORCERY /
NATURE / CHAOS / DEATH / TRUMP / ARCANE / CRAFT / DAEMON / CRUSADE / MUSIC /
HISSATSU / HEX）を参照。

- **橋渡し方式（メンテナ選択: 案A realm→ability マッピング）:** プレイヤーの
  `exe_spell()` は `get_aim_dir` 等の UI プロンプトを直呼びしヘッドレス不可のため、
  realm 呪文を対応する `MonsterAbilityType` に写像し、**既存 mspell 経路**
  （自動ターゲット・MP消費(C4)・耐性・smart AI）で詠唱させる。
- **非破壊・race-level 尊重:** モンスター能力は race 単位 (`monrace.ability_flags`)
  で mspell に読まれるため、恒久的に monrace を書き換えず、詠唱文脈
  (`msa_type` 構築時) の `ability_flags` にのみ realm 由来能力を **OR-in** する
  (`src/mspell/mspell-attack-util.cpp` の `add_realm_granted_abilities()`)。
- 写像表は各 realm の呪文性格に沿って thematic 化済み（10 魔法領域。MUSIC/HISSATSU/HEX は
  技術領域のため未マッピング）。基本/高位のティア規律（ボルト・操作・自己強化＝基本、
  ボール・ブレス・召喚・高位 cause・無敵＝高位）を保ちつつ拡充。バランス調整はこの表で行う。
- **第3弾（レベル段階化）:** 各 realm の能力を「基本能力（常時）」と「高位能力
  （モンスター実効レベル >= `REALM_ADVANCED_ABILITY_MIN_LEVEL`=20）」の 2 段階に分け、
  低レベル個体には過剰な高位能力（ボール/ブレス/召喚/高位 cause 等）を与えない。
  両段の和集合は従来の全集合と一致するため、**閾値以上の個体は従来と完全同一**。
  `add_realm_granted_abilities(flags, realm, level)` に `msa_type` 構築時の
  `m_ptr->get_level()` を渡す（realm_abilities / realm_abilities2 の両者に適用）。
- **第2弾（`realm_abilities2` 併用）:** `MonraceDefinition::realm_abilities2`
  （`RealmType`、既定 `NONE`）を追加。`realm_abilities` と併用でき、両 realm 由来の
  `MonsterAbilityType` 群が `msa_type` 構築時に OR-in される（**二重詠唱者**）。
  プレイヤーの realm1/realm2 に相当する二領域運用を可能にする。reader は共通ヘルパ
  `parse_realm_ability_token()` を両フィールドで共用。

  ```jsonc
  "realm_abilities": "CHAOS",
  "realm_abilities2": "DEATH"
  ```
- 実際に撃たせるには当該 monrace に `freq_spell > 0`（詠唱頻度）が必要。
- 既定 `NONE` のため実データ・既定バランスは不変。スキーマに `realm_abilities` /
  `realm_abilities2` を登録済。

### モンスターの魔導書学習 (`spellbook_realm` / `spellbook_indices`) — 提案 C6-R

提案 C6（realm まるごと付与）に対し、**「NPC がプレイヤー同様、所定の魔導書から
呪文を学習し、学んだ呪文を使う」** 方針でモンスター詠唱を組み直す第 1 段。学習は
プレイヤーと同じ `spell_learned` データ構造を用いる（将来のプレイヤー経路詠唱＝案B
でもそのまま流用できる）。**JSON オプトイン方式**（既定 `NONE`/空でバランス不変）。

```jsonc
"spellbook_realm": "CHAOS",
"spellbook_indices": [0, 1]   // 第1・2の魔導書を学習
```

- **データモデル:** `MonraceDefinition::spellbook_realm`（`RealmType`）＋
  `spellbook_mask`（`uint8_t`、bit b = 第b書 0..3 を学習）。各魔導書は 8 呪文
  （4 書 × 8 = 32 = `SPELLS_IN_REALM`）で、第b書は spell_id `[b*8, b*8+8)` を含む。
- **学習（生成時）:** `place_monster_one()` が `CreatureEntity::learn_realm_spellbooks(realm, mask)`
  を呼び、`realm1` を設定して指定書の呪文を `spell_learned` / `spell_worked` に登録、
  `spell_exp` を習得済み相当（`SPELL_EXP_SKILLED`=1200）にする。**プレイヤーの学習と
  同じフィールドを埋める**。
- **詠唱（学習駆動）:** `msa_type` 構築時に `add_learned_spellbook_abilities()` が、
  学習済みの呪文のティアに応じて `MonsterAbilityType` を OR-in する（第1〜2書 spell_id
  0..15 → 基本能力、第3〜4書 16..31 → 高位能力）。詠唱自体は既存 mspell 経路
  （自動ターゲット・MP消費(C4)・耐性・smart AI）をそのまま利用。realm→ability 写像は
  C6 の `add_realm_base_abilities()` / `add_realm_advanced_abilities()` を共用。
- realm まるごとの `realm_abilities`（C6）とは**独立の経路**で、より忠実な
  「魔導書から学習した分だけ使える」表現。両者は併用可能（OR-in）。
- **現状の橋渡し（第1段の限界）:** 学習した個々の呪文は、忠実な PC 詠唱経路
  （`exe_spell`）ではなく、対応する `MonsterAbilityType` に写像して既存 mspell で
  撃つ。`exe_spell` の CAST 経路は `get_aim_dir` 等 UI プロンプトを直呼びしヘッドレス
  不可のため（realm ファイル全体で約 115 箇所）、完全な PC 経路詠唱（案B）は
  ヘッドレス seam の整備を要する後続段とする。第1段で **学習データ構造は完成** し、
  案B はこの学習済みデータを消費するだけでよい状態にした。
- 既定なしのため実データ・既定バランスは不変。スキーマに `spellbook_realm` /
  `spellbook_indices` を登録済。実際に撃たせるには `freq_spell > 0` が必要。

### モンスターの継続毒 (`suffers_poison_dot`) — 提案 D7

`MonraceDefinition` に `bool suffers_poison_dot`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で個別モンスターが毒攻撃で継続毒 (POISON DoT) を
受けるようにできる。D トラック（処理同化）で判明した「モンスターは POISON を持てても
per-turn で発火しない（切り傷・毒の inflict 経路が無い）」ギャップを、**JSON オプトイン
方式**（既定 `false`=無効でバランス不変）の小機能として埋めたもの。

```jsonc
"suffers_poison_dot": true
```

- **inflict:** `effect_monster_pois`（`src/effect/effect-monster-resist-hurt.cpp`）で、
  毒免疫でなく `suffers_poison_dot` が立つ個体は毒攻撃を受けると `POISON` タイマーを
  `max(1, dam/2)` 蓄積する。
- **tick:** `process_world()`（`TURNS_PER_TICK`=10 ゲームターン周期、プレイヤーの毒 DoT
  と同一）で `POISON>0` のモンスターに 1/ターンの毒ダメージを `MonsterDamageProcessor`
  (`AttributeType::POIS`) で与え、`POISON` を 1 減らす。無敵中はスキップ。死亡時は
  ドロップ・経験値も正規経路で処理。
- 既定 OFF のため誰にも POISON が蓄積せず**既定バランス不変**。蓄積量 (`dam/2`)・
  tick 量 (1) で調整可能。cut DoT は近接由来で inflict 経路が別のため今回は poison のみ。
- スキーマに `suffers_poison_dot` を登録済。

### モンスタープレイのキャラ作成の最後の確認 (`confirm_monster_birth`) — #9788

モンスターとしてゲームを始める場合 (`player_birth_as_monster()`) も、通常のキャラクター作成
(`player_birth_wizard()`) と同じく、最後に `[ 'Q' 中断, 'S' 初めから, Enter ゲーム開始 ]` の確認を出す
(`src/birth/monster-birth.cpp`)。

- 確認の画面にはキャラクター情報 (`display_player()`) を出し、`h` で生い立ちの表示と切り替えられる。
  能力値・HP 等は確定済み (`update_creature()` の後) の値。
- `S` は `false` を返し、呼出側 (`player_birth()`) が `player_wipe_without_name()` してモンスター選択からやり直す。
  所持品と固定アーティファクトの生成済みフラグ (`equip_*` の `fixed_artifact` 等) もここで戻る。
- `Q` は `birth_quit()` で中断する。それ以外のキーはゲーム開始。

### モンスタープレイの固有能力はレイシャルパワーで使う

モンスターとしてゲームを始めた場合 (`player_birth_as_monster`)、その種族の固有能力
(monrace の `ability_flags` のうち青魔法として発動できるもの) は**レイシャルパワーの一覧**
(`U` / `O`、`do_cmd_racial_power()`) に種族・職業・突然変異のパワーと並んで出る。
**`m` キーは職業の呪文 (領域魔法・必殺剣・歌等) のために空けてある**ので、領域魔法を
使える職業のモンスターは `m` で従来どおり呪文を唱えられる。

- 以前は `m` の処理が職業判定より前に固有能力を横取りしており、メイジ等でも
  固有能力しか使えなかった。
- 実装は `src/mind/monster-ability-caster.{h,cpp}`。一覧は `collect_monster_abilities()`、
  1 つの行使は `use_monster_ability()` (MP 判定・失敗判定・MP 消費・MP 不足時の気絶・
  行動エネルギーの設定まで行う)。
- レイシャルパワーの呼び出し番号は `RC_IDX_MONSTER_ABILITY_BASE` (= -1000) から
  能力番号を引いた負数 (`make_monster_ability_racial_number()`)。種族・職業の -1〜-4、
  突然変異の 0 以上とは重ならない。`racial_power_cast_power()` はこの番号を
  `check_racial_level()` より先に振り分けるので、**レイシャルパワーの失敗判定と
  コスト (`racial_cost`) は課さない**。消費 MP・失敗率は青魔法と同じ式
  (`mod_need_mana()` / `calculate_blue_magic_failure_probability()`) で、一覧の
  「MP」「失率」もこの式で出す (`racial_chance()` が同じく振り分ける)。
- 一覧の Lv は 1 固定 (固有能力にレベル制限は無い)。固有能力を使ってもインシデント
  `USE_RACIAL` は記録しない (`racial_cost` が 0 のため)。
- 職業の呪文を持たない職業 (戦士等) で `m` を押すと「呪文を唱えられない！」になる。
  固有能力はレイシャルパワーから使うこと。

### モンスタープレイでの種族本来の耐性・壁抜け (`has_monster_resistance_as_player`)

モンスターとしてゲームを始めた場合 (`player_birth_as_monster`)、**その種族 (monrace) が本来持つ
耐性・免疫・弱点と、壁抜け・壁破壊をプレイヤーにも反映する** (`src/player/player-status-flags.cpp`)。

- 敵モンスターの耐性は `CreatureEntity::has_resist_fire()` 等の virtual が `has_monster_profile()` の
  ときに monrace から集計するが、**プレイヤーは `monster_profile` を持たないのでその経路を通らない**。
  そこで全ての耐性判定が通る `common_cause_flags()` で、`is_player()` かつ `get_r_idx() != PLAYER` の
  ときに monrace の耐性を `FLAG_CAUSE_RACE` として加える。
- 対応は敵モンスターの耐性判定と同じ (`get_monster_resistances_for()`):
  `RESIST_*` / `IMMUNE_*` → 耐性、`IMMUNE_{ACID,ELEC,FIRE,COLD}` → **免疫**、`HURT_*` → 弱点、
  `NO_CONF` / `NO_FEAR` → 耐混乱 / 耐恐怖。毒はプレイヤーに免疫が無いので `IMMUNE_POISON` も耐毒に留まる。
- **全属性に完全な耐性 (`RESIST_ALL`) を持つ種族** (はぐれメタル 871 / クリスタル・キューブ 1163 等) は、
  **敵モンスターと同じく魔法・ブレス・ボルト等の効果を完全に無効化する** (`has_monster_total_immunity_as_player()`、
  無効化は `affect_player()` の `is_nullified_by_total_immunity()`)。「あなたには完全な耐性がある！」を出して
  ダメージ・副作用 (持ち物の破損等) を一切受けない。敵側 (`effect-monster.cpp`) と同じく、回復・加速等の効果
  (`OLD_HEAL` / `STAR_HEAL` / `OLD_SPEED` / `OLD_CLONE` / `CAPTURE` / `PHOTO`) と `DEBUG` /
  `MONSTER_MELEE` / `MONSTER_SHOOT` は素通しする。**近接打撃は `project()` を通らないので従来どおり当たる**。
  耐性フラグとしても弱点 (`HURT_*` / `TR_VUL_*`) 以外の全耐性 (敵側に対応の無い耐盲目・耐呪いを含む) と
  四元素の免疫を持つ扱いにしてあり、
  キャラクター画面にも出る。
- キャラクター画面の `@` 列 (`player_flags()` / `player_immunity()` / `player_vulnerability_flags()`) にも
  `get_monster_resistance_flags_as_player()` で同じ特性を出す。
- 壁抜け・壁破壊は `has_pass_wall()` / `has_kill_wall()` に monrace の `PASS_WALL` / `KILL_WALL` を加える
  (騎乗中は従来どおり乗騎で決まる)。壁抜けは幽霊の種族と同じく、壁の中にいると HP が `level/5` に
  下がるまで「体の分子が分解した気がする！」のダメージを受ける。
- **意図的なバランス変更** (モンスタープレイのみ)。通常のプレイヤーと敵モンスターは変わらない。
- 速度は後述の節「モンスタープレイでの種族本来の速度」で反映する。
- **テレパシーは種族フラグ `TELEPATHY` (`MonsterMiscType`、JSON の `flags` に書く) を持つ種族だけが得る** (#9730)。
  敵モンスターの耐性フラグにはテレパシーに当たるものが無いため専用フラグを新設した。`has_monster_resistance_as_player()` が
  `TR_TELEPATHY` に対してこのフラグを返すので、`has_esp_telepathy()` の種族由来 (`FLAG_CAUSE_RACE`) に入り、キャラクター画面の
  `@` 列にも出る。**モンスタープレイ専用で、敵モンスターの AI には影響しない** (C3 の `has_telepathic_awareness()` には含めない)。
  付与済み 11 体 (解説文・原典でテレパシー能力が明らかなもの): マインド・フレイヤー 450 / クトーニアン 619 /
  『偉大なるクトゥルフ』857 (眠ったまま夢を通じて交信する) /
  ブレインスティーラー・ドラゴン 1990 / ブレインスティーラー・ワイアーム 1998 / マインド・フレイヤーの祭司 2048 /
  シルバー・イーク 2061 / ラトリアのマインド・フレイヤー 2211 / ゴールド・イーク 2218 / 超能力蛙 2292 /
  エルダー・マインドフレイヤー 2356。超能力者 (1053〜1056) は職業 (超能力者) 側でテレパシーを得るので付けていない。

### モンスター種族の暗視 (`has_see_nocto`)

**モンスター種族は原則として暗がりで目が利く** (忍者の職業特性と同じ暗視を持つ)。
`has_see_nocto()` (`src/player/player-status-flags.cpp`) が、忍者の
`FLAG_CAUSE_CLASS` に加えて `creature.get_r_idx() != MonraceId::PLAYER`
(= モンスター種族) のとき `FLAG_CAUSE_RACE` を返す。

- 狙いはモンスターとしてプレイしたときの探索性。モンスターは光源を持たずに
  暗いダンジョンで暮らしているのに、光源が無いと視界内の暗いグリッドが一切
  見えなかった (蛇で開始すると暗い部屋が真っ暗)。
- 暗視は視界 (LOS) 内の暗いグリッドの地形・アイテム・モンスターを見せる
  (`grid.cpp` / `geometry.cpp` / `display-map.cpp` の既存の忍者用経路)。
  **照明そのものではない**ので光源半径は 0 のまま (光源を装備すれば従来どおり照らす)。
  床のメッセージも読める (`can_read_floor_message()`)。
- `DARKNESS` ダンジョンでの視界半径の縮小・モンスターの暗がり判定
  (`monster-update.cpp` の `in_darkness`) も暗視で解除される点は忍者と同じ。
- **敵モンスターへの影響は無い**。`set_see_nocto()` は `update_creature()`
  (プレイヤー経路) からしか呼ばれず、モンスター AI は暗視を参照しない。
- 吸血鬼 (種族・変身) の暗がり適性は `TR_LITE_1` による光源半径 1 で表しており、
  こちらとは別の仕組み (モンスター種族には適用していない)。
- 通常のプレイヤー (`r_idx == PLAYER`) は従来どおり忍者のみ。
- 実測 (同一セーブを新旧バイナリでロード): 大白ヘビ (id 21) で鉄獄 45 階の暗い部屋に
  立つと、変更前は部屋の中が全て未知 (真っ暗) で、変更後は部屋の床・アイテム・
  モンスターと東の通路が見える。

### モンスタープレイでの種族本来の速度 (`PlayerSpeed::race_bonus`)

モンスターとしてゲームを始めた場合 (`player_birth_as_monster`)、**その種族 (monrace) 本来の速度を
種族の加速として使う** (`src/player-status/player-speed.cpp`)。`race_bonus()` が `is_player()` かつ
`get_r_idx() != MonraceId::PLAYER` のとき `monrace.speed - STANDARD_SPEED` を返す。

- 以前も `monster-birth.cpp` が開始時に `set_speed(monrace.speed)` していたが、速度は
  `update_creature()` のたびに `PlayerSpeed` で計算し直されるため、すぐ 110 基準に戻っていた (#9693)。
- **kind_flags 由来のプレイヤー種族の加速 (`CreatureRace::speed()`) とは重ねない**。monrace の速度が
  種族の性質を既に織り込んでいるため、置き換える形にしてある。装備・時限効果・重量等の補正は従来どおり乗る。
- 実測: ポルターガイスト (+20) で開始 → 加速(+20)、ぬりかべ (-15) → 加速(-15)。
- 通常のプレイヤーと敵モンスターは変わらない。テレパシーは前節の `TELEPATHY` フラグで反映する (#9730)。

### モンスタープレイでの種族本来の AC (`calc_base_ac`)

モンスターとしてゲームを始めた場合、**その種族 (monrace) の `armor_class` をプレイヤーの基礎 AC に加える**
(`calc_base_ac()`、`src/player/player-status.cpp`)。敵として生成した個体の AC (`set_ac(monrace.ac)` に
装備の AC を足したもの) と同じ考え方で、装備・盾技能・回避技能の AC はこの上に従来どおり加わる。

- 基礎 AC (`ac` / 表示用の `dis_ac`) に入るので、キャラクター画面の AC 表示にも出る。
  宵闇 (`yoiyami`) の間は従来どおり 0。
- **意図的なバランス変更** (モンスタープレイのみ、強化)。種族の AC は中央値 60・平均 77。
  実測: 洞窟オーク (32) で開始して AC 6 → 38、やせこけた猫 (1) は 2 → 3。
- **AC で軽減されない打撃 (毒・属性・能力低下・吸収等) と矢も、AC 150 を超えた分だけ軽減する** (`reduce_damage_by_high_ac()`、
  残存ダメージ = damage × 150 / AC)。対象の打撃は `is_blow_reduced_only_by_high_ac()`。毒・能力低下・盗み等の追加効果は防がないが、
  ダメージの大きさで決まるもの (切り傷・朦朧・地震・四元素の打撃による持ち物の破損等) は、軽減後のダメージで決まる。
  AC 150 以下は従来どおり。物理的な打撃 (HURT 等) は全 AC で軽減する `reduce_damage_by_ac()` を使う。
- **はぐれメタル (871) / 中性子ゴーレム (1378) は AC 10000** なので近接・射撃がほぼ当たらなくなる。
  これら極端な種族と、種族の AC と装備の AC が二重になる装備の豊富な種族は、データ側で個別に調整する方針。
- 通常のプレイヤー (`r_idx == PLAYER`) と敵モンスターは変わらない。

### モンスタープレイのアンドロイドの開始レベル (`calc_monster_start_exp`)

モンスターとして始めたアンドロイドは、**装備の価値によって開始レベル (種族レベルの半分) より下がらない**
(`calc_android_exp()`、`src/racial/racial-android.cpp`)。

- アンドロイドの経験値は装備の価値から毎回計算し直される (ゲーム開始時と装備を替えるたび)。以前は
  モンスターとして始めた分の経験値が上書きされ、装備の少ない種族 (光源しか装備できない体構造等) は
  レベル 1 に戻っていた。
- 下限は `calc_monster_start_exp()` (`src/birth/monster-birth.h`)。開始時の設定 (`apply_initial_level()`) と
  同じ値で、**アンドロイドの経験値表で数える** (以前は開始時に通常の表で設定していたため、アンドロイドの表で
  レベルを数え直すと下がっていた)。装備の価値がこれを上回れば従来どおり装備で育つ。
- 通常のプレイヤー (`r_idx == PLAYER`) は 0 を返すので従来どおり。
- 実測: BT-90 ガーディン第一形態 (2156, Lv38, 分類フラグ `ROBOT` → アンドロイド) で開始してレベル 19。

### モンスタープレイで素手のときの種族の打撃 (`exe_monster_blows_as_player`) — #9728

モンスターとしてゲームを始めた場合 (`player_birth_as_monster`)、**両手とも近接武器を持たないときは
プレイヤーの素手打撃の代わりに、その種族 (monrace) の打撃 (最大 `MAX_NUM_BLOWS` = 4 回) で攻撃する**
(`src/player-attack/monster-blow-attack.{h,cpp}`、発火点は `do_cmd_attack()`)。

- 判定は `can_use_monster_blows_as_player()`: モンスタープレイ (`get_r_idx() != PLAYER`) かつ
  利き手・逆手とも `has_melee_weapon()` が偽、かつ使える打撃が 1 つ以上ある。
  **使えない打撃は爆発 (`EXPLODE`、自爆なので) と効果の無い打撃 (`NONE` / `DR_MANA`)**。
  使える打撃が無ければ従来の素手打撃になる。武器を持てば従来どおり武器で攻撃する。
- 命中は敵の打撃と同じ `check_hit_from_monster_to_monster(power, rlev, ac, 朦朧)`。
  `power` = `mbe_info[effect].power` + 打撃命中修正 `get_to_h(0)`、`rlev` = 種族レベル +
  (プレイヤーレベル - 種族レベル/2、0 下限) (敵の `get_melee_proficiency_bonus()` と同じ考え方)。
- ダメージは打撃ダイス + 打撃ダメージ修正 `get_to_d(0)` (0 下限)。効果は敵の打撃
  (`decide_monster_attack_effect()`) と同じ対応で `project()` する (HURT / SUPERHURT / SHATTER は
  AC で軽減、毒・元素・混乱・地獄・時間・劣化・轟音等は属性、TERRIFY は恐怖、PARALYZE は眠り、
  DR_LIFE は生命力吸収でプレイヤーが回復)。CHAOS は生命力吸収か混乱で、**対象の変身は行わない**。
  打撃が触れる種類 (噛む・殴る等) ならオーラの反撃 (`touch_zap_player()`) を受ける。
- 打撃のメッセージは日本語が「あなたは〈対象〉を噛んだ。」(`describe_melee_method()` の文)、
  英語が「You bite 〈対象〉.」(思い出の打撃名)。外れれば「ミス！ 〈対象〉にかわされた。」。
- **キャラクター画面 (とダンプ) では、打撃修正 (右手/左手)・打撃回数・平均ダメージの 4 行の代わりに
  種族の打撃 (「打撃1 噛む 5d4+54」等) を最大 4 行並べる** (`ENTRY_MONSTER_BLOW1` 〜 +3、
  `display_player_middle()`。`display_first_page()` は打撃回数・平均ダメージを出さない)。
- **意図的な仕様変更** (モンスタープレイのみ)。通常のプレイヤーと敵モンスターは変わらない。
- 実測: 大白ヘビ (Lv1) で開始すると画面は「打撃1 噛む 1d3+3 / 打撃2 押し潰す 1d3+3」で、
  きこりを噛み殺せる。量子ザメで開始すると 1 手番に 4 回噛み、混乱・恐怖の効果も出る。

### モンスターの体構造 (`body_structure`) と装備枠

`MonraceDefinition::body_structure` (`BodyStructureType`) が、その種族が
**どの装備スロットを使えるか**を決める。JSON の `body_structure` キーで指定し、
未指定なら `HUMANOID` (全スロット可)。トークンは `monrace_body_structure`
(`src/definitions-reader/monrace-tokens-table.cpp`)、スロット可否は
`get_body_slot_policy()` (`src/system/monrace/body-structure-policy.cpp`) が返す。

**通常装備スロットを持つのは人型系 3 種と竜体だけで、それ以外の体構造は
光源スロットしか持たない。** 人間用の装具は人型の体に合わせた形をしているため、獣・鳥・
蟲・蠕虫に「首と胴と頭だけ」のような部分的な人型スロットを与えるのは不整合
であり、**倒して身ぐるみを剥げるのは人型が主**という方針に合わせて閉じてある。
獣側の装飾は身体に合った**拡張スロット** (尾の指輪・両翼の装飾) で表現する。

**光源スロット (`INVEN_LITE`) だけは全体構造に一律で許可する** (`BodySlotPolicy`
のコンストラクタが体構造ごとのマスクに必ず OR する)。モンスターとしてプレイすると
光源が無ければ暗がりを進めないため (蛇で開始すると暗い階を探索できなかった)、
手足の無い体でも「光を灯して纏う」扱いで最低限光源だけは身に着けられるようにしてある。
敵モンスター側への影響はほぼ無い: 実データで非人型に光源を `equip_*` で与えている
種族は 0 体で、武装度充填と役割装備は光源を扱わない。変わるのは `TAKE_ITEM` を持つ
非人型が床の光源を拾ったときに所持品ではなく光源枠へ装備する点だけで、どちらでも
死亡時は死体に残る。モンスターの照明は種族フラグで決まり、装備した光源は効かない。

| トークン | 表示名 | 装備できるスロット |
|---|---|---|
| `HUMANOID` | 人型 | 全 13 スロット (既定) |
| `WINGED_HUMANOID` | 有翼人 | 全 13 スロットから**体の上 (クローク) を除く** (+ 拡張: 両翼の装飾) |
| `WING_ARMED_HUMANOID` | 翼腕人 | 全 13 スロットから**利き手・逆手を除く** (+ 拡張: 両翼の装飾) |
| `DRACONIC` | 竜体 | 全 13 スロット (+ 拡張: 尾の指輪・両翼) |
| `BIPEDAL` | 二足型 | **光源のみ** |
| `AVIAN` | 鳥型 | **光源のみ** (拡張: 両翼の装飾のみ) |
| `QUADRUPED` | 四足型 | **光源のみ** |
| `INSECTOID` | 節足型 | **光源のみ** |
| `WORM` | 長胴型 | **光源のみ** (拡張: 尾の指輪のみ) |
| `SERPENTINE` | 蛇型 | **光源のみ** (拡張: 尾の指輪のみ) ※現在はコカトリスのみ |
| `AMORPHOUS` | 粘体型 | **光源のみ** |
| `INCORPOREAL` | 非実体 | **光源のみ** |
| `FORMLESS` | 不定形 | **光源のみ** |
| `GASEOUS` | 気体 | **光源のみ** |
| `VORTEX` | ボルテックス | **光源のみ** |
| `XAREN` | ザレン型 | **光源のみ** |
| `SPHERE` | 球体 | **光源のみ** |

- **通常スロットの集合は 4 通りだけ**: 全 13 / 全 13 − クローク /
  全 13 − 両手 / 光源のみ。**部分的な集合を持つ体構造は存在しない**。
  体構造を追加する際もこの 4 通りから選ぶこと (獣に部分スロットを足すと
  同じ不整合が再発する)。
- **獣への装備付与は経路ごとに結果が違う**。
  | 経路 | 結果 |
  |---|---|
  | `equip_kind` / `equip_tval` | `wield_slot()` が `-1` を返し**所持品に入る** (死亡時は `drop_all_inventory()` で床へ落ちる) |
  | 役割装備 (SOLDIER / WARRIOR / ARCHER / RANGER / MAGE) | 各関数冒頭の `can_equip_to()` ガードで**そもそも支給されない** |
  | 武装度充填 | `is_armament_capable()` ガードで**走らない** (職業なしの人型も `has_armed_profession()` ガードで走らない) |
  | 床の品の拾得 (TAKE_ITEM) | **所持品に入る**。「拾った」は出るが「装備した」は出ない |

  **例外は拡張スロットに適合する単品**。`wield_slot()` は通常スロットが体構造で
  不可なら `find_extended_slot()` を試すため、尾の指輪を持つ長胴型・蛇型・竜体には
  指輪 1 個が、両翼を持つ鳥型・有翼人・翼腕人・竜体にはアミュレット 1 個が
  **装備される** (`equip_kind` でも床の品の拾得でも同じ)。適合しなければ上表どおり
  所持品行き。つまり獣からは**持っていた物は手に入るが、着ていた物は無い**
  (拡張スロットの中身は下記のとおり死亡時に落ちないため)。
- **拡張スロットの中身は剥ぎ取れない**。`drop_all_inventory()` は
  `inventory` だけを走査し `extended_inventory` は見ないため、尾の指輪・
  両翼の装飾は死亡時に落ちない。獣の装飾を表すだけの枠として機能する。
- **プレイヤーがモンスターとして開始する経路への影響**: `can_equip_to()` は
  プレイヤー・モンスター共通なので、`player_birth_as_monster` で四足型等を
  選ぶと**光源以外の装備品を身に着けられなくなる** (拡張スロットがある鳥型・長胴型・
  蛇型はそれに加えて拡張スロットのみ)。体構造に忠実な帰結だが、実験的モードの難度が
  上がる点は注意。光源は全体構造で装備できるので、暗がりの探索は可能。
- **竜体 (`DRACONIC`) だけは非人型だが全 13 スロットを持つ**。体構造ポリシー
  自身が「武具を手にする存在」として設計しており、部分的な集合ではないため
  本方針の対象外とした。竜から装備を剥がせなくしたい場合は
  `body-structure-policy.cpp` の `DRACONIC` 行を空マスク + `false` にする。

**体構造はもう 1 つの軸「武具を自ら調えるか」(`is_armament_capable()`) も持つ。**
true は**人型系 3 種と `DRACONIC` のみ**で、武装度 (`armament_level`) による
装備充填の対象をこの軸で絞る。概念としては `is_allowed()` (構造上その部位が
在るか) とは独立だが、**現状の体構造では両者が一致する** (通常スロットを持つ
4 種のみ true)。将来「首輪だけ着ける獣」等を足す場合に「スロットはあるが
自分で武具は調えない」と表せるよう残してある。詳細は
「武装度による装備枠の充填」節を参照。

**武装度充填にはさらに「職業を持つか」の軸がある**
(`MonraceDefinition::has_armed_profession()`)。体構造が人型でも職業フラグを
1 つも持たない個体は武装度由来の装備を持たない。体構造の軸が「獣は武具を
調えない」を表すのに対し、こちらは「職業に就いていない者は武具を調えない」を
表す。同じく「武装度による装備枠の充填」節を参照。

- **`SPHERE` (球体)** は「手足も頭も首も無い、**球そのものが身体である存在**」用に
  追加した体構造。`INCORPOREAL` / `FORMLESS` / `GASEOUS` / `VORTEX` / `XAREN` と
  同じく**装備枠が一切ない**。五者の関係は `INCORPOREAL` = 実体なし /
  `FORMLESS` = 実体あり・形が不定 / `GASEOUS` = 実体が気体 /
  `VORTEX` = 回転・流動する現象 / **`SPHERE` = 形の定まった球体**。
- **適用済み: 25 体**。**17 体は旧体構造が `INCORPOREAL`、泡 8 体は `AMORPHOUS`** で、いずれも光源しか装備できないので
  **実挙動は一切変わらない** (思い出タグが `[非実体]` / `[粘体型]` → `[球体]` になるだけの
  意味論の是正)。

  | id | 種族 | 根拠 |
  |---|---|---|
  | 298 | 凍った球体 | 名前 |
  | 299 | 跳ねる火の玉 | 名前 (火の玉) |
  | 300 | 電気の球体 | 名前 +「スパークするエネルギーの球体」 |
  | 582 | ウィル・オー・ウィスプ | 「発光する奇妙な**光球**」 |
  | 912 | 宙に浮かぶ宝珠 | 名前 +「空中に浮かぶ金属製の宝珠」 |
  | 1336 | 美大ボール | 名前 |
  | 1422 | 『金のスニッチ』 | 「この**球体**を捕ったものは」 |
  | 1454 | ブラッジャー | クィディッチの鉄球 |
  | 1906 | マイアの戦闘球 | 名前 |
  | 1953 | ボール・ライトニング | 名前 (球電) |
  | 2040 | 重力の球体 | 名前 +「漆黒の球体」 |
  | 2063 | レギオン | 「その**球体**の内から触手と目玉が」 |
  | 2067 | 深淵の球体 | 名前 +「名状しがたい球体」 |
  | 2083 | 地獄の球体 | 名前 +「固まり集まった球体」 |
  | 2096 | 糞の球体 | 名前 +「汚臭を放つ糞の球体」 |
  | 2109 | 暗黒の球体 | 名前 +「闇そのものが球体になったもの」 |
  | 2110 | 閃光の球体 | 名前 +「光そのものが球体になったもの」 |
  | 1151〜1158 | 泡 (アクア・イリュージョン) 8 体 | 「小さな泡」「潰すと小さな泡になる」 |

  - **判定基準は「名前か解説文が、その個体自身の形を球 (球体/球/玉/ボール/宝珠/
    光球) と述べているか」**。表示シンボル `*` 一括ではない。
  - **`*` の残り 16 体は対象外**。生首・顔面系 (目力先輩 1338 / 『This Man』1351 /
    涅槃先輩 1468 / 哀叫拓也 1772 / ラザロ 1776 / 巨大目力先輩 2060) は球ではなく
    頭部、星型・月型の ぷよ (2078 / 2079 / 2081)、鐘 (債務者の弔鐘 2119)、
    兎型ドローン (ウサウサストライカー 2152)、りんご (蠢くりんご 1476)、
    光体だが球と書かれない 黄色い光 (81)、形の記述が無い 死兆星 (1959) /
    スタビライザー (1982) / シグマウイルス (2316) はいずれも該当しない。
  - **`e` (目玉・ビホルダー) 系は対象外**。眼球は球ではあるが解説文は
    「体を持たない目玉」であって球体とは述べず、ビホルダーには触手もある。
    ガス・スポア (519) も「ビホルダーそっくりの外見」止まり。
  - **`E` のウィル・オー・ウィスプ (582) だけは `*` 以外から採った**。
    「発光する奇妙な**光球**」と球であることが明示されているため。ここは判断が
    入る線引きで、霊体扱いを優先するなら `INCORPOREAL` へ戻してよい
    (どちらでも挙動は同じ)。
  - **`&` の各種発生装置 (2097 / 2098 / 2099) も対象外**。球を発生させる
    「機械の箱」であって、自身は球ではない。
- **`WING_ARMED_HUMANOID` (翼腕人)** は「ハーピー・鴉人のように、**両腕そのものが
  翼になった**存在」用に追加した体構造。**`HUMANOID` から利き手・逆手だけを外した
  構成**で、拡張スロットは `WINGED_HUMANOID` と同じ両翼の装飾。武器も盾も持てない
  代わり、**背に翼を負うわけではないので体の上 (クローク) は羽織れる**
  (`WINGED_HUMANOID` とはここが逆になる)。
  - **利き手・逆手だけを外す最小構成にしてある**。射撃 (弓) と指輪は残しており、
    どちらも武装度充填の対象 7 部位に含まれないため生成には影響しない
    (`equip_*` で明示指定した場合のみ効く)。手で構えるものを全て外したければ
    `INVEN_BOW` / 指輪をマスクから追加で落とすこと。
- **適用済み: 3 体**。いずれも直前まで `WINGED_HUMANOID` だった。

  | id | 種族 | 旧体構造 (2 段階前) | 挙動の変化 |
  |---|---|---|---|
  | 51 | ホワイト・ハーピー | HUMANOID | **利き手・逆手を失う** (クロークは維持) |
  | 157 | ブラック・ハーピー | HUMANOID | **利き手・逆手を失う** (クロークは維持) |
  | 2014 | ベルカの鴉人 | BIPEDAL | **体の上・腕を得る** (利き手・逆手は無いまま) |

  - **ハーピー 2 体は明確な弱体化**。利き手は武装度充填の対象 7 部位の 2 番目で
    予算配分も大きいため、`HUMANOID` 時代に持っていた武器を失い近接ダメージが
    素手相当まで下がる。設定 (「女性の顔をした鳥」= 腕が翼) に合わせた是正。
  - **ベルカの鴉人は小幅な強化**。`BIPEDAL` のままではクローク・篭手も装備でき
    なかったため。ただし `WINGED_HUMANOID` 経由で一時的に得ていた利き手・逆手は
    本体構造では持たない (解説文が武器を持つとは述べていないため)。
  - **カイム (1555) は `WINGED_HUMANOID` のまま**。「翼から生えた**二本の腕**を
    持つ…**魔法のサーベルを携えている**」と、翼とは別に腕があり武器も持つため。
  - **`AVIAN` (鳥型) との違い**は「人型の胴体を持つか」。`AVIAN` は全身が鳥なので
    体の上・腕・光源・指輪も装備できないが、`WING_ARMED_HUMANOID` は胴から下が
    人型なのでそれらを装備できる。
- **`WINGED_HUMANOID` (有翼人)** は「有翼のデーモン・天使のように、人型の体に
  翼が生えた存在」用に追加した体構造。**`HUMANOID` から体の上 (クローク) だけを
  外した構成**で、拡張スロットとして `AVIAN` / `DRACONIC` と同じ両翼の装飾を持つ。
  背の翼が邪魔でマント・クロークの類を羽織れない一方、**手も脚も人型なので武器・
  盾・鎧・兜・篭手・靴は通常どおり扱える**。
- **これは実挙動を変える (小幅なバランス変更)**。`INVEN_OUTER` (体の上) は武装度
  充填 `get_armament_slot_entries()` の対象 7 部位に**含まれる**ため、`HUMANOID`
  から移した 40 体はクローク 1 枠ぶんの AC を失う (充填順は 胴 → 利き手 → 頭 →
  逆手 → 脚 → 腕 → 体の上 で体の上が最後なので、失われるのは繰り越し後の
  余り予算ぶん)。代わりにその予算は他部位へ回るため、総 AC の低下は 1 枠の
  実額よりは小さい。AVIAN / WORM / INSECTOID が「挙動不変の意味論是正」だったのに
  対し、**本体構造は意図的なバランス変更**である点に注意。
- **適用済み: 43 体**。

  | シンボル | 内容 | 体数 | 旧体構造 | 挙動の変化 |
  |---|---|---|---|---|
  | `A` | 天使 22 体 (天使〜熾天使 / ウリエル / ラファエル / アヴァシン 等) | 22 | HUMANOID | **クローク枠を失う** |
  | `U` | 有翼の大悪魔 8 体 (夜鬼 / ニカデーモン / クトゥルフ 等) | 8 | HUMANOID | **クローク枠を失う** |
  | `u` | 有翼の小悪魔 10 体 (インプ / クアシト / ガーゴイル / サキュバス 等) | 10 | HUMANOID | **クローク枠を失う** |
  | `V` | 吸血鬼の使者『スリングウェシル』 | 1 | HUMANOID | **クローク枠を失う** |
  | `B` | パズズ / カイム | 2 | BIPEDAL | **利き手・逆手・腕を得る** |

  - **`B` の 2 体だけは強化側**。いずれも `AVIAN` 移行時に「解説文が人間型の腕・体を
    明言している」として除外した個体で (パズズ=「羽を持った**人間型**の
    モンスター」、カイム=「翼から生えた**二本の腕**を持つ…**魔法のサーベルを
    携えている**」)、`BIPEDAL` のままでは武器を持てず設定と食い違っていた。
    **本体構造はその積み残しの受け皿**でもある。
  - **両腕そのものが翼になっている個体は `WING_ARMED_HUMANOID` (後述) へ分離した**
    (ハーピー 2 体 + ベルカの鴉人)。本体構造は「普通の人型の背中に翼が生えた者」
    専用で、手は人間と同じに残る。
  - **`A` の除外 5 体**: 自称天使『まひろ』(1455、天使を名乗る精神異常者) /
    「敵」の赤子 (1596、「ふわりと浮く」= 翼なし) / 『ピュアオディオ』(1613、
    概念的存在) / 創造神『KMR』(1633) / 新宿の『母』(1699、全裸の巨大な女性)。
    いずれも解説文に翼の記述が無く、天使であることが形態を意味しない個体。
  - **判定基準は「解説文が翼を明言しているか、または原典で翼が定義的か」**。
    `U` / `u` では解説文に翼・羽の記述がある個体 (夜鬼「蝙蝠の翼」/
    ストリガルドワー「灰色の鞣し革のような翼」/ ニカデーモン「翼を持ち」/
    渇血悪魔「羽根の生えた犬型」/ クトゥルフ系「背中に細長い翼」/
    スコトフォビア「翼と角の生えた男性の姿」/ ガーゴイル「羽の生えた」) と、
    原典で翼が定義的な archetype (インプ / クアシト / ホムンクルス /
    サキュバス / インキュバス / レッド・アリーマー / 鴉天狗) に限った。
  - **バルログ系 (720 / 839 / 856 / 940 / 1446 / 1663 / 1765) は対象外**。
    原典の翼の有無が定説として割れており、解説文も「全身が炎で覆われた屈強な
    人間型」としか述べていないため。同様に Doom 由来の悪魔 (サイバーデーモン /
    地獄の男爵 / マンキュバス / カコデーモン)・ヘル=ビースト・大悪魔
    (メフィストフェレス / アスモデウス / デモゴルゴン) も解説文に翼の記述が無く
    据え置いた。
  - **翼はあるが人型でない個体も対象外**。バイアクヘー (659、「頭部、胸部、腹部と
    いう昆虫のような体」) と忌まわしき狩人 (663、「巨大な黒い蛇か芋虫に似た
    生き物」) は `HUMANOID` のまま残した (前者は `INSECTOID` 相当だが、
    それはバランス変更になるため別途)。ヒポグリフ (209) / グリフォン (279) /
    マンティコア (472) / フェルダグリフ (1868) / ペガサス (990) /
    ドラコリスク (703) は有翼だが四足獣・竜なので該当しない。
- **`INSECTOID` (節足型)** は「外骨格と多数の脚を持つ節足動物」用に追加した
  体構造。**スロット構成は `QUADRUPED` と同一** (首・胴・頭) で、いわば
  **「四足型の節足動物版」**。昆虫・蛛形類・多足類・甲殻類をまとめて受けるため、
  トークンは設計書どおり `INSECTOID` だが**表示名は「昆虫型」ではなく「節足型」**に
  してある (蜘蛛・蠍・カニは昆虫ではないため)。設計書が挙げていた「多腕」拡張
  スロットは `ExtendedSlotType` に該当値が無いため未実装。
- **適用済み: 71 体**。

  | シンボル | 内容 | 体数 | 旧体構造 | 挙動の変化 |
  |---|---|---|---|---|
  | `c` | ムカデ 13 + 巨大カニ + バンダースナッチ 等 | 15 | SERPENTINE | **頭スロットを得る** |
  | `a` | 巨大アリ各種 + 『女王アリ』 | 9 | QUADRUPED | なし |
  | `K` | キラー・ビートル / 殺人クワガタ / 死番虫 等 | 13 | QUADRUPED | なし |
  | `S` | 蜘蛛・サソリ・ダニ (シェロブ / ウンゴリアント 等) | 30 | QUADRUPED | なし |
  | `I` | 虹色の蝶人 / シャン / AMIDA / B7723c | 4 | AMORPHOUS | なし |

  - **`a` / `K` / `S` の 52 体はスロット構成が `QUADRUPED` と同一なので実挙動が
    一切変わらない** (思い出タグが `[四足型]` → `[節足型]` になるだけ)。
  - **`c` の 15 体だけは頭スロットを得る**ため兜を被るようになる (武装度予算の
    範囲内で小幅な AC 上昇)。**これは是正**で、ムカデに頭が無いわけではなく、
    元々「蛇型」に入っていたことの方が誤りだった。
  - **コカトリス (1084) だけ `SERPENTINE` に残した**。`c` シンボルだが節足動物では
    なく、鶏の体に蛇の尾という構成なので「首・胴 + 尾の指輪」が適合する。
    結果として **`SERPENTINE` の現在の所属はこの 1 体のみ**になった。
- **`I` (蟲の群れ 41 体) と `F` (トンボ等 9 体) は今回対象外**。どちらも現在
  `AMORPHOUS` (指輪のみ = 武装度充填の対象部位ゼロ) なので、`INSECTOID` へ移すと
  **胴と頭の装備を新たに得る=明確なバランス強化**になる。`I` は「蟲の大群」の
  ように単一の身体を持たない群体が多く `AMORPHOUS` にも理がある一方、
  **`F` の巨大トンボが「粘体型」なのは明らかに不整合**なので、バランス変更を
  許容できるタイミングで別途移行する余地がある。
- **`l` (魚・鯨・イカ 56 体) と `R` (トカゲ・恐竜 38 体) は節足動物ではない**ので
  対象外。`l` は設計書に未実装案として残る `AQUATIC` の候補。
- **`WORM` (長胴型)** は「ミミズ〜蛇〜東洋竜のような、手足を持たない長い胴が
  身体の主体である生き物」用に追加した体構造。**スロット構成は `SERPENTINE` と
  完全に同一** (首・胴 + 尾の指輪)で、これは「長い胴のみ」という括りが
  `SERPENTINE` のスロット構成そのものだったため。**新しいスロット構成の
  追加ではなく、`SERPENTINE` が担っていた意味論の実体を
  正しい名前の枠へ移す整理**である。
- **適用済み: `w` (蠕虫・軟体) 29 体 + `J` (蛇・ウナギ) 18 体 = 47 体**。
  47 体とも旧体構造は `SERPENTINE` なので**実挙動は一切変わらない**
  (思い出の表示タグが `[蛇型]` → `[長胴型]` になるだけ)。
  - `w` = イモムシの大群各色 / 巨大ヒル / 巨大ナメクジ / ドール /
    クトーニアン / 王蟲 / ワームとぐろエンジン / 甲鱗のワーム 等
  - `J` = 大白ヘビ / マムシ / キング・コブラ / 電気ウナギ / コアトル /
    ツチノコ / ヨルムンガンド / 『混沌のサーペント』 等
  - **東洋竜 (蛟・応龍の類) は現状 1 体も存在しない**。ワイアーム系 20 体は
    すべて四足の西洋竜で `DRACONIC`、三上山の『大ムカデ』(1088) は竜神ではなく
    ムカデ。`WORM` は「将来そこへ入れる枠」として用意してある状態。
  - **`蛇人間` (364) は境界例**。「直立した」と書かれており人型寄りだが、
    元から `SERPENTINE` で武器を持てない扱いだったため、挙動を変えないよう
    そのまま `WORM` へ移した。
- **`SERPENTINE` (蛇型) には多足類 16 体だけが残っている**。移行前の 63 体は
  `w` 29 + `J` 18 + **`c` 16 (ムカデ 13 / 巨大カニ / シャウラス 2 /
  コカトリス)** という内訳で、`c` 群は元々「蛇型」として明らかに不整合だった
  (ムカデは脚だらけ、巨大カニに至っては蛇ですらない)。設計書に未実装案として
  残る `INSECTOID` (多腕・多脚) を起こす際にまとめて再仕分けする方針で、
  **それまでの暫定置き場として `SERPENTINE` に残置**している。
  思い出では引き続き `[蛇型]` と表示されるが、これは移行前から同じ。
- **`AVIAN` (鳥型)** は「前肢が完全な翼になった鳥類」用に追加した体構造。
  `BIPEDAL` が「鳥型・恐竜型」を兼ねていたのを分離したもので、**`BIPEDAL` から
  光源スロットを外し、`DRACONIC` と同じ両翼の拡張スロットを加えた形**。
  翼で松明やランタンは掲げられないという理由で光源を落としてある。
  分離にあわせて `BIPEDAL` の説明は「二足型 (恐竜型・翼手型)」に改めた
  (残る 14 体はコウモリ 9 体 + 子泣きじじい等)。
- **実挙動は一切変わらない**。武装度充填 (`get_armament_slot_entries()`) が
  対象とするのは 胴・利き手・頭・逆手・脚・腕・体の上 の 7 部位で、
  **光源はそもそも対象外**。`BIPEDAL` ∩ 対象部位 = `AVIAN` ∩ 対象部位 =
  {胴・頭・脚} で完全に一致するため、移行した 39 体の装備生成は従来どおり。
  変わるのは思い出の表示タグが `[二足型]` → `[鳥型]` になる点と、
  `equip_kind` で光源を明示指定した場合に所持品送りになる点だけ
  (現状そのような指定を持つ鳥はいない)。
- **適用済み: 表示シンボル `B` の 43 体のうち 39 体**。全 43 体が `BIPEDAL` だった。

  | 除外した 4 体 | 理由 (解説文) |
  |---|---|
  | 827 風の帝王『パズズ』 | 「羽を持った**人間型**のモンスター」 |
  | 1555 地獄の論客『カイム』 | 「翼から生えた**二本の腕**を持つ…**魔法のサーベルを携えている**」 |
  | 2014 ベルカの鴉人 | 「細長い**人間の体**に鴉の頭と翼をもった異形の人」 |
  | 1924 呟く狂王『アーロン・ムスク』 | シンボルは鳥だが中身は人間 (企業家のパロディ) |

  - **判定基準は「解説文が人間型の腕・体を明言しているか」**。特にカイムは
    サーベルを携えると書かれており、利き手スロットを失うと設定と食い違う。
    この 4 体は `BIPEDAL` のまま残した (人型に寄せるなら `HUMANOID` だが、
    既存の挙動を変えないため据え置き)。のちに『アーロン・ムスク』1924 は `HUMANOID` に、
    パズズ・カイムは `WINGED_HUMANOID` に、ベルカの鴉人は `WING_ARMED_HUMANOID` に改めた。
  - 機械・亡霊系 (BT-92 ブレナー 2157/2341、ハヤブサ 1146/1147) は
    「手を持たない飛行体」として `AVIAN` に含めた。
  - **`b` シンボルのコウモリ 9 体は対象外**。翼手類であって鳥類ではないため
    `BIPEDAL` のまま。
  - **`B` 以外の鳥らしきモンスターも対象外**にしてある。ハーピー (51 / 157)・
    ヒポグリフ (209)・グリフォン (279) は `H` (混成獣) で人型の腕を持つ扱い、
    コカトリス (1084) は `c` の `SERPENTINE`、森の『安藤』(1556) は
    ペンギンだが `t` (街の人間) の `HUMANOID`。いずれも既存分類を尊重した。

- **`FORMLESS` (不定形)** は「決まった形を持たない塊・雲・霧」用に追加した体構造。
  `AMORPHOUS` が持つ擬足の指輪すら無く、**装備枠が一切ない**。
  「泡立つ巨大な雲状の塊」「不定形の黒いねばねば」のような、体は在るが
  装身具を身に着けようがない存在に使う。
- **`INCORPOREAL` との違いは意味論**。どちらも装備枠ゼロだが、`INCORPOREAL` は
  幽霊・ベクターのような**実体を持たない**もの、`FORMLESS` は**実体はあるが
  形が定まらない**もの。挙動は現状同じだが、表示名と将来の分岐のために分けてある。
- **適用済み: クトゥルフ神話の不定形勢 12 体**。

  | id | 種族 | 旧体構造 | 解説文の根拠 |
  |---|---|---|---|
  | 848 | 森の黒山羊『シュブ=ニグラス』 | HUMANOID | 泡立ち、ただれた巨大な雲状の塊 |
  | 767 | ヴェールを与えるもの『ダオロス』 | HUMANOID | 形が入り組みすぎて目で確認できない |
  | 757 | 名状しがたきもの『ハスター』 | HUMANOID | 手足は骨がなくなって流動体のよう |
  | 714 | 双子のひわいなるもの『ツァール』 | QUADRUPED | 盛り上がった肉塊に無数の触手 |
  | 707 | 『ガタノソア』 | HUMANOID | 恐ろし過ぎて説明もできない姿 |
  | 662 | ツァトゥグァの落とし子 | HUMANOID | 不定形の黒いねばねば |
  | 1387 | ヨグ=ソトートの落とし子 | HUMANOID | 綱をよじり合わせたような触手と目玉 |
  | 845 | 全てにして一つのもの『ヨグ=ソトート』 | AMORPHOUS | 玉虫色の球の集合体 |
  | 833 | 不浄の源『アブホース』 | AMORPHOUS | 灰色がかった怖ろしい塊 |
  | 760 | ありうべからざるもの『ニョグタ』 | AMORPHOUS | 巨大な黒いアメーバ状 |
  | 685 | ショゴス | AMORPHOUS | 黒くネバネバした巨大な多細胞の原形質 |
  | 655 | 自存する源『ウボ=サスラ』 | AMORPHOUS | 泡立つ不定形の固まりに何百もの偽足 |

  - **旧 `HUMANOID` の 7 体が実挙動の変更**。剣も盾も篭手も装備できる状態だったのが
    構造的に不可になる。旧 `AMORPHOUS` の 5 体は指輪 2 枠を失うだけで、指輪は
    武装度の対象部位表に無いため**実挙動は変わらない**(意味論の是正)。
  - 旧 `HUMANOID` 側の 7 体は `armament_level: 0` も併せ持つ。体構造で既に装備不可
    なので**冗長だが残してある** (将来体構造を変えた場合の保険)。
  - **ショゴスは厳密には神格でなく「古のもの」の使役種族**だが、不定形の原形質
    そのものなので同時に移した。
  - `QUADRUPED` のまま残した蜘蛛・蛙・蛇型の神格 (アトラク・ナクア / ツァトゥグァ /
    イグ 等) は形が定まっているため対象外。これらは `armament_level: 0` のみで
    装備を止めている。
- **`GASEOUS` (気体)** は「毒ガス・煙・霧・大気そのものが体である存在」用に
  追加した体構造。`FORMLESS` と同じく**装備枠が一切ない**。
  `FORMLESS` が「実体のある塊だが形が定まらない」ものなのに対し、`GASEOUS` は
  **実体そのものが希薄な気体**である点が違う (三者の関係は
  `INCORPOREAL` = 実体なし / `FORMLESS` = 実体あり・形が不定 /
  `GASEOUS` = 実体が気体)。挙動は現状 3 者とも同じで、表示名と将来の分岐のために
  分けてある。
- **適用済み: 気体そのものが身体の 10 体**。**10 体とも旧体構造は `INCORPOREAL`**
  なので**実挙動は一切変わらない** (意味論の是正のみ)。

  | id | 種族 | 解説文の根拠 |
  |---|---|---|
  | 884 | 有毒ガス | 渦巻く黄色いガスの雲 |
  | 1250 | 可燃性ガス | 衝撃を与えると爆発する |
  | 365 | 吸血霧 | 意識を持った邪悪な霧 |
  | 625 | 不可解な煙霧 | 渦巻く螺旋状の霧で、常に形を変えている |
  | 2012 | コーラルの煙霧 | 増殖するエネルギー資源にして情報導体 |
  | 537 | 煙のエレメンタル | そびえ立つような漆黒の塊で、熱で火花を上げている |
  | 227 | 風のスピリット | 知能を持った旋風 |
  | 526 | 風のエレメンタル | そびえ立つような風の竜巻 |
  | 1141 | 年経た風のエレメンタル | あまりにも高くそびえ立つような風の竜巻 |
  | 687 | 風の女王『アリエル』 | そびえ立つような風の精霊 |

  - **風・大気系 4 体 (227 / 526 / 1141 / 687) を含めるのは判断の入る線引き**。
    空気は気体なので `GASEOUS` に入れたが、「ガス」と呼びたくないなら
    `INCORPOREAL` へ戻してよい (どちらでも挙動は同じ)。
  - **ボルテックス (`v`) 20 体は `GASEOUS` ではなく `VORTEX`** (後述)。火・水・
    冷気・破片・時間等、気体でないものを含む一群なので独立の体構造にしてある。
  - **ガス・スポア (519) / 霧の巨人 (552) は対象外**。前者は気体を詰めた球体、
    後者は名前に反して四本の附属肢を持つ塊で、どちらも形が定まっている。
- **`VORTEX` (ボルテックス)** は「渦・竜巻・奔流そのものが身体である存在」用に
  追加した体構造。`FORMLESS` / `GASEOUS` と同じく**装備枠が一切ない**。
  中身の属性 (火・水・冷気・破片・時間・混沌…) がばらばらでも、**「回転・流動する
  現象」という形態の共通項**で一群になるため、気体かどうかで割らずに独立の体構造に
  した (四者の関係は `INCORPOREAL` = 実体なし / `FORMLESS` = 実体あり・形が不定 /
  `GASEOUS` = 実体が気体 / `VORTEX` = 回転・流動する現象)。挙動は現状 4 者とも同じ。
- **適用済み: 表示シンボル `v` の全 20 体**。**20 体とも旧体構造は `INCORPOREAL`**
  なので**実挙動は一切変わらない** (意味論の是正のみ)。

  | id | 種族 |
  |---|---|
  | 354 / 355 / 358 / 359 | ファイア / ウォーター / コールド / エナジー・ボルテックス |
  | 587 / 588 / 599 / 600 | ネクサス / プラズマ / タイム・ボルテックス / 発光ボルテックス |
  | 751 / 752 / 897 / 1045 | カオス / エーテル / 破片 / 分解ボルテックス |
  | 1694 / 1695 / 1722 | ヴォイド / アビス / 糞便ボルテックス |
  | 682 | ロイガー (「力の"渦"として存在した」) |
  | 1370 / 1537 | 『いなずま・あらし』/ サメ台風 (嵐・台風) |
  | 1773 / 2100 | AI拓也 / クイックス (情報・線の奔流) |

  - **名前が「ボルテックス」でない 6 体 (682 / 1370 / 1537 / 1773 / 2100) も含めた**。
    シンボル `v` の一群として一貫させる方が扱いやすく、解説文もいずれも渦・嵐・
    奔流を述べているため。
- **`XAREN` (ザレン型)** は「岩の中を泳ぐ多腕多脚の異形」用に追加した体構造。
  手足自体は在るが、放射状に生えた腕と脚は人間用の武具の形に合わないため
  **装備枠が一切ない**。
- **適用済み: ザレン系 3 体**。**3 体とも旧体構造は `INCORPOREAL`** なので
  **実挙動は一切変わらない** (意味論の是正のみ)。

  | id | 種族 |
  |---|---|
  | 639 | ザレン |
  | 550 | ゾーン |
  | 283 | アンバーハルク |

  - **同じ `X` シンボルの残り 4 体 (BB素材の残骸 1640 / 多脚ひで 1691 /
    トイボックス 2022 / 『バイオ兵器コア』 2269) は対象外**。ザレンの近縁では
    ないため `INCORPOREAL` のまま残した。**`XAREN` はシンボル一括ではなく
    ザレン系という種族のくくり**である点に注意。
- **`AMORPHOUS` の表示名は `FORMLESS` 追加にあわせて「不定形」→「粘体型」に
  変更した**。enum コメントの「スライム・ジェル」という実態と、該当 114 体
  (ゼリー / モルド / ウーズ / ベトベト等) の顔ぶれに沿わせたもの。
  **JSON トークンは `AMORPHOUS` のまま**なのでデータ側の書き換えは不要。
- **`armament_level: 0` との使い分け**: 体構造は「構造的に装備できない」、
  武装度 0 は「装備できるが持たせない」。前者は `equip_*` で明示指定しても
  装備スロットに入らず所持品送りになるのに対し、後者は `equip_*` や役割フラグ
  (SOLDIER 等) を書けば装備が復活する。**設定上そもそも身に着けられない種族は
  体構造で表すほうが根本的**。
- **`AVIAN` の当初案との差**: 設計書
  (`docs/monster-body-structure-equipment-slots.md`) では `AVIAN` を 8 番に
  置く案だったが、`FORMLESS` 以降が先に末尾へ積まれたため**実際は 11 番**。
  enum 値は `body_slot_policies` の添字なので、設計書の番号ではなく
  実際の enum を参照すること。
- **enum への追加は末尾 (`MAX` の直前) に行うこと**。
  `body_slot_policies` が `enum2i()` の値で添字参照する `std::array` のため、
  中間挿入すると全種族のスロット可否がずれる。`body_structure` は monrace 定義
  (JSON 由来) でありセーブデータには載らないので、**セーブデータバージョンの
  更新は不要**。

### 全身鎧 (`FULL_BODY`) — Issue #568

体・頭・腕・足を 1 つで占める防具。種別は重鎧 (`HARD_ARMOR`) のままで、ベースアイテムの
フラグ `FULL_BODY` (`TR_FULL_BODY`) で区別する。

- **体の枠 (`INVEN_BODY`) にだけ入り、頭・腕・足の枠は空のまま**「覆われている」とみなす。
  クローク・盾・指輪等は併用できる。セーブデータの形式は変わらない。
- 判定は `ItemEntity::is_full_body_armor()` を使う。**`get_flags()` で見てはいけない**
  (固定アーティファクトではベースアイテムのフラグがアーティファクトのもので置き換わる)。
- **「頭・腕・足が空いている」ことを見る処理を足すときは、必ず覆われているかも見ること**
  (`CreatureEntity::is_slot_covered()` / 守っている防具の枠を返す `resolve_armor_slot()`)。
  対応済み: 修行僧の防具なし AC ボーナス / 篭手による MP 減少 / 酸の腐食 / 劣化攻撃 / 影のオーラの反撃。
- 着脱 (`do_cmd_wield()`): 両立しない品 (`find_conflicting_armor_slots()`) は確認のうえまとめて外す。
  1 つでも呪われていれば何も外さない。**続けて外すときは `inven_takeoff()` だけに頼らないこと**
  (先に装備から消すので、ザックがあふれていると品が消える。`take_off_conflicting_armor()` が床に落とす)。
- モンスター: `acquire_item()` は両立しない品を所持品に入れる。武装度による充填の候補には入れない
  (1 部位分の予算で 4 部位分の AC になるため)。着せたい種族は `equip_kind` で名指しする。
- 実装済みの品: 全身板金鎧 (834, AC50 / 重量500 / 50階)、アンガルタ制式パワードスーツ (835)。劔冑等は後の段階で足す。
- **アンガルタ制式パワードスーツ (835)**: AC70 / 重量600 / 耐酸・電・火・冷・毒。`STANDARDIZED` なので生成時にはエゴ・呪い・修正値が付かない
  (`curse_armor()` 等、後から掛かる効果までは防がない)。
  **`allocations` を書いていないので床や店には出ず**、アンガルタ装甲歩兵 1582 (`equip_kind` で必ず着る) から剥ぐのが、拾って得る唯一の方法。
  装甲歩兵としてゲームを始めた場合は最初から着ている。
  価値 8000G が歩兵の武装度予算 (39 × 50 = 1950) を超えるので、盾・クロークの充填は無くなる (役割装備の近接武器は残る)。
  **耐性が効くのは着たプレイヤーだけ**。敵が受ける属性ダメージは種族定義の耐性 (`resistance_flags`) で決まり、装備の耐性は見ない。
  文明水準は原子力時代 (`ATOMIC`)。支給品は個体の水準以下にする決まりなので、歩兵の `civilization` も `IRON` → `ATOMIC` にした。
- **メガデス戦闘服 (836)**: AC15 / 重量100 / 150G / 耐火 / `STANDARDIZED` / 工業化時代。10 階から希少度 20 で床にも出る。
  メガデス戦闘員 1302 が必ず着る。戦闘員は `equips_only_fixed_items` なので、ほかには何も装備しない。

### 発動すると壊れる品 (`broken_rate`) — Issue #1765

ベースアイテムの JSON に `"broken_rate"` (0〜100 [%]、省略時 0) を書くと、**発動に成功するたびにその確率で砕けて 1 個無くなる**
(`try_break_activated_item()`、`src/action/activation-execution.cpp`)。

- 効果が現れなかったとき (始動の失敗・方向の取り消し・*破壊*がかき消された等) は壊れない。呪われていても無くなる。
- 判定は `ItemEntity::get_activation_broken_rate()`。アーティファクトと、鍛冶師・エゴの発動で上書きされた品には効かない。
  確率は `*鑑定*` の発動の説明にも出る。
- 適用済み: 破壊のアミュレット (172、発動 `DESTRUCTION` = *破壊*、50%)。能力値を下げる重い呪いの品だが、砕ければ外れる。

### 反魔法地形・反攻撃地形 (`ANTI_MAGIC` / `ANTI_MELEE`) — Issue #1298 / #1299

地形フラグ。**その地形の上に立っているクリーチャーは、魔法を使えない (`ANTI_MAGIC`) / 白兵攻撃ができない (`ANTI_MELEE`)**。
ダンジョンフラグ `NO_MAGIC` / `NO_MELEE` の 1 マス版で、プレイヤーとモンスターの両方に効く。飛んでいても効く。

- 見るのは**行う側の足元だけ**。外から魔法や打撃を受けることはある。射撃・投擲・ブレスは封じない。
- 判定: 白兵は `FloorType::is_melee_prevented_at(攻撃する側の座標)` (ダンジョン全体の反攻撃も含む)。
  **白兵攻撃を足すときは `NO_MELEE` を直接見ずにこれを使うこと**。プレイヤーの魔法は `cmd_limit_anti_magic_terrain()`
  (`cmd_limit_cast()` に含む)、モンスターの魔法は `is_magic_prevented` (`msa_type` / `melee_spell_type`)。
- 歌と呪術は、反魔法地形に乗ると止まる。モンスタープレイの固有能力は、先天的なもの (ブレス等) だけ使える。
  巻物・魔道具・種族や突然変異の能力は、反魔法の装備・洞窟と同じく封じない。
- 用意した地形は反魔法の床 (345、紫の `.`) と反攻撃の床 (346、赤の `.`)。出現するのは虚空領域 (23) の床だけ (各 5/110)。
  ほかのダンジョンに出すには `floor.tiles` に書く。

### モンスターの武装度 (`armament_level`)

`MonraceDefinition` に `tl::optional<int> armament_level`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で個別モンスターの**武装度**を指定できる。
武装度は「生成時にどれだけ上質な装備を与えるか」を表す種族固有の値で、
職業フラグ (SOLDIER / WARRIOR / ARCHER / RANGER / MAGE) による装備部位の
決定とは独立した軸として、装備の**質**を決める土台となる。

```jsonc
"armament_level": 3000
```

- 指定範囲は `0 〜 MonraceDefinition::ARMAMENT_LEVEL_MAX` (= 100000)。
- **未指定のモンスターは種族レベル比例の既定値**
  `level * MonraceDefinition::ARMAMENT_LEVEL_PER_LEVEL` (= `level * 50`) を持つ。
  Lv40 なら 2000、Lv99 なら 4950。既定値算出の係数・上限はこの 2 定数で調整する。
- **フィールドを直接読まず必ず `monrace.get_armament_level()` を使うこと。**
  既定値はレベルから都度算出されるため、`armament_level` を直接読むと
  未指定個体で `tl::nullopt` になる。`tl::optional` のまま保持しているのは
  「明示指定された値」と「レベル由来の既定値」を区別できるようにするため。
- スキーマ `schema/MonraceDefinitions.schema.json` に `armament_level` を登録済。
- 既定値の算出規則は `src/test/system/monrace/test-armament-level.cpp` で検証している。

#### 武装度 0 による「装備一切なし」指定

`"armament_level": 0` を書くと `equip_monster_by_armament_budget()` が
`budget <= 0` で即 return するため、**武装度由来の装備が一切生成されなくなる**。
「体構造的には装備枠があるが、設定上およそ道具を身に着けない存在」に使う。

**適用済み: クトゥルフ神話の旧支配者・神格 19 体**。装備枠を持つ体構造
(`HUMANOID` / `QUADRUPED`) なのに解説文が明確に人型を逸しているものを選んである。

| id | 種族 | Lv | 体構造 |
|---|---|---|---|
| 857 | 『偉大なるクトゥルフ』 | 96 | HUMANOID |
| 848 | 森の黒山羊『シュブ=ニグラス』 | 91 | HUMANOID |
| 836 | クトゥルフの落とし子 | 86 | HUMANOID |
| 828 | 風に乗りて歩むもの『イタカ』 | 82 | HUMANOID |
| 1421 | ピカチャウ (ルルイエのすがた) | 80 | QUADRUPED |
| 814 | 蛇たちの父『イグ』 | 76 | QUADRUPED |
| 809 | 蜘蛛の神『アトラク・ナクア』 | 75 | QUADRUPED |
| 806 | ン・カイに眠るもの『ツァトゥグァ』 | 74 | QUADRUPED |
| 797 | 『ラーン=テゴス』 | 70 | QUADRUPED |
| 788 | 『グラーキ』 | 67 | QUADRUPED |
| 767 | ヴェールを与えるもの『ダオロス』 | 58 | HUMANOID |
| 757 | 名状しがたきもの『ハスター』 | 55 | HUMANOID |
| 714 | 双子のひわいなるもの『ツァール』 | 55 | QUADRUPED |
| 707 | 『ガタノソア』 | 46 | HUMANOID |
| 695 | 『ゾス=オムモグ』 | 45 | QUADRUPED |
| 681 | 丘からの恐怖『チャウグナール・ファウグン』 | 44 | QUADRUPED |
| 662 | ツァトゥグァの落とし子 | 41 | HUMANOID |
| 489 | 『ボクラグ』 | 33 | QUADRUPED |
| 1387 | ヨグ=ソトートの落とし子 | 32 | HUMANOID |

- **19 体とも役割フラグ (SOLDIER / WARRIOR / ARCHER / RANGER / MAGE) も
  `equip_*` 指定も持たない**ため、`armament_level: 0` だけで「装備一切なし」に
  なる。役割フラグや `equip_*` を持つ個体では、それらは別経路なので 0 にしても
  装備が残る点に注意。
- **`DROP_*` 系の一般ドロップは別機構**なので、倒したときのアイテムは従来どおり出る。
  変わるのは「生存中に身に着けている装備」と、その装備が死亡時に床へ落ちる分だけ。
- **`INCORPOREAL` / `AMORPHOUS` には書く必要が無い**。前者は全スロット不可、後者は
  指輪のみ可で指輪は武装度の対象部位表に無いため、**元から装備が生成されない**
  (アザトート / ヨグ=ソトート / クトゥグァ / ショゴス / ウボ=サスラ 等)。
- **人型・着衣が設定上重要な神格は対象外**にしてある。ナイアルラトホテップ (851) は
  「虹色のローブをまとい黄金の二重冠をいただく」、『黄衣の王』(735) は
  「襤褸を纏い青白き仮面をつけている」、ヒュプノス (787) は「ヒナゲシの冠」、
  ノーデンス (849) は「しわくちゃ老人のように見える」。ダゴン (595) /
  ハイドラ (596) は深き者の巨大化で半魚人型。
- **本来は `body_structure` の設定ミスに近いものも含む**。「泡立つ巨大な雲状の塊」
  (シュブ=ニグラス) や「不定形の黒いねばねば」(ツァトゥグァの落とし子) が
  `HUMANOID` なので剣も盾も持てる状態だった。`armament_level: 0` は武装度充填を
  止めるだけなので、より根本的に直すなら体構造を `AMORPHOUS` / `INCORPOREAL` へ
  変更する (ただし AC 計算や騎乗など他への波及があるため別途検討)。

**検証方法の注意 (実測で踏んだ罠)**: 「召喚して倒し、床に増えた装備品の数を数える」
方式で検証する場合、**`escorts` を持つ種族を選んではいけない**。ヨグ=ソトートの
落とし子 (1387) で測ったところ変更前後とも 7 個で変化が無く一見効いていないように
見えたが、実際には `escorts` で湧いた『混沌の獣人』を倒していただけだった
(撃破メッセージを出力して発覚)。`escorts` も `FRIENDS` も持たない
ツァトゥグァの落とし子 (662) で測り直すと、**変更前 7 個/体 → 変更後 0 個/体**と
明確に差が出る。

#### 固定装備だけを装備する種族 (`equips_only_fixed_items`)

`"equips_only_fixed_items": true` を書いた種族は、`equip_kind` / `equip_tval` で指定した品だけを装備する (既定 `false`)。

- 役割装備 (SOLDIER / WARRIOR の武器等) と武装度による充填をしない。職業フラグはそのまま残るので、
  思い出の表示やモンスターとして始めたときの職業は変わらない。
- 一般ドロップと、`TAKE_ITEM` で拾った品は装備せず所持品に入れる (死亡時に落とすのは従来どおり)。
- `armament_level: 0` は武装度による充填だけを止める指定で、役割装備と一般ドロップの装備は残る。
- プレイヤーから盗んだ品と、ペットに渡した品は対象外 (従来どおり装備できる)。
- 適用済み: メガデス戦闘員 1302 (メガデス戦闘服だけを着る) / しっと団団員 1562 (しっと団員マスク 837 と黒パンツ 838 だけを着る)。
  しっと団の 2 品はどちらも AC1 / `STANDARDIZED` / `JOKE` / 工業化時代で、10 階から希少度 20 で床にも出る。
  首領の『しっとマスク』1546 も黒パンツを着るが、こちらは `equips_only_fixed_items` ではないので、得た品も装備する。

#### 武装度による装備枠の充填 (`equip_monster_by_armament_budget`)

武装度を**購買力**とみなし、生成時に装備スロットを埋める
(`src/monster-floor/monster-drop-generator.cpp`)。

- **対象となるのは「武具を自ら調える体」だけ** (`CreatureEntity::is_armament_capable()`)。
  体構造ごとの `BodySlotPolicy::is_armament_capable()` が false の個体
  (四足型・鳥型・節足型・長胴型・蛇型・二足型・粘体型、および装備枠ゼロの
  非実体・不定形・気体・ボルテックス・ザレン型・球体) では
  `equip_monster_by_armament_budget()` が即 return し、**武装度由来の装備を
  一切持たない**。true は**人型系 3 種 (`HUMANOID` / `WINGED_HUMANOID` /
  `WING_ARMED_HUMANOID`) と `DRACONIC` のみ**。
  - **スロットの有無とは別軸の概念**である点が重要。`is_allowed()` (構造上その
    部位が在るか) と `is_armament_capable()` (自分で武具を調えるか) を混同しない
    こと。**現状の体構造では両者が一致する**ため実効差は無いが、将来「首輪だけ
    着ける獣」等を足す場合に「スロットはあるが自分で武具は調えない」と表せる。
  - **この軸が無かった頃は獣・鳥・蟲・蠕虫 458 体が安物の胴鎧や兜を着ていた**
    (実測: トラ Lv12 が「この世の終わりみたいなパンツ」を装備して落とす)。
    「ボロボロ低級な装備」が獣から大量に出る原因だったため後から追加した。
  - **種族定義で明示した装備 (`equip_kind` / `equip_tval`) と役割フラグ由来の
    装備 (SOLDIER / WARRIOR / ARCHER / RANGER / MAGE) はこの軸で弾かない**。
    製作者の明示指定なので、体構造が許すスロットなら従来どおり装備する。
    ただし**スロット可否は別途 `can_equip_to()` が課される**ので、通常スロットを
    持たない体構造では結果的に何も装備しない (四足型の MAGE 『カントラス』(830) は
    ローブの支給自体が `can_equip_to(INVEN_BODY)` で止まる)。人型系・竜体の MAGE
    なら従来どおりローブを着る。
  - `DRACONIC` を true にしているのは、体構造ポリシー自身が竜体に全 13 スロットを
    与えており「武具を手にする存在」として設計されているため。竜に鎧を着せたく
    なければ `body-structure-policy.cpp` の当該行を false にする。
- **さらに「自ら武具を調える職業」を持つ個体だけが対象**
  (`MonraceDefinition::has_armed_profession()`)。体構造が人型でも職業フラグを
  1 つも持たない個体は `equip_monster_by_armament_budget()` が即 return し、
  **武装度由来の装備を一切持たない**。グレムリン (153, `HUMANOID` / Lv8 /
  職業フラグなし) のように「武具を使うとは思えない人型」が武装度だけで鎧兜を
  着込む粗を防ぐためで、体構造の軸 (獣・蟲を弾く) に続く**第 2 の絞り込み**。
  - **判定に使う職業フラグ (19 種)**: `SOLDIER` / `WARRIOR` / `BERSERK` /
    `PALADIN` / `SAMURAI` / `NINJA` / `ROGUE` / `RANGER` / `ARCHER` / `GUNNER` /
    `MAGE` / `PRIEST` / `MINDCRAFTER` / `BARD` / `SMITH` / `KARATEKA` /
    `YAKUZA` / `NOBLE` / `MAGICAL_GIRL`。一覧は
    `monrace-definition.cpp` の匿名 namespace の `ARMED_PROFESSION_MASK`。
    いずれも `PlayerClassType` に対応がある「職業」である。
  - **`PlayerClassType` に対応があっても職業に数えないフラグ**: `PEASANT` /
    `RABBLE` / `CITIZEN` / `GRANDMA` / `SUMOU_WRESTLER` / `TANK`。前 4 つは
    身分・立場であって武具を調える職業ではなく、力士は廻しを締める体格の表現、
    `TANK` の該当個体 (『究極ダンジョン=クリーナー』451 / ファイレクシアン・
    ドレッドノート 1432 / 地ならし屋 1885 / スマートクリーナー 2016) は人型の
    機械なので、いずれも人間用の鎧兜を着込むのは不整合になる。
  - **個別に武装させたい個体は `armament_level` を明示指定する**。JSON で
    値を書いた個体は「その武装度で武装する」という製作者の意思表示として、
    **職業の有無に依らず充填する** (`!has_armed_profession() &&
    !armament_level` の 2 条件 AND でのみ弾く)。`tl::optional` のまま保持して
    いる意味 (明示指定とレベル由来の既定値の区別) がここで効く。現状で明示
    指定を持つ職業なしの個体は 3 体 (イタカ 828 / クトゥルフの落とし子 836 /
    偉大なるクトゥルフ 857) だけで、いずれも `0` なので挙動は変わらない。
  - **種族定義で明示した装備 (`equip_kind` / `equip_tval`) と役割装備は
    この軸でも弾かない**。前者は製作者の明示指定、後者はそもそも職業フラグが
    無いと走らないため。職業なしで無装備になった 1,064 体のうち 67 体は
    `equip_kind` / `equip_tval` を持つので、**解説文どおりの得物は残る**
    (例: 混沌の覇者『はぶ』770 のカオス・ブレード)。
- **対象スロット** (`get_armament_slot_entries()` の順に予算を割り当てる):
  胴 → 利き手 → 頭 → 逆手 → 脚 → 腕 → 体の上。
  指輪・首飾りは呪い付きや効果がランダムな品が多く、光源は燃料設定が要るため
  対象外。射撃 (弓) は射撃能力を持たない個体に持たせても無意味なので
  ARCHER / RANGER の役割装備に任せ対象外。
- **予算配分**: 残りスロット数で等分した額を各スロットの上限とし、余りは次の
  スロットへ繰り越す。1 部位に使い切らないため武装度が高いほど全身が上等になる。
- **選定基準は価値 (`cost`)**。予算内で最も高価な品の半額以上の候補から等確率で
  選ぶ。候補の品は希少度に応じた確率でしか並ばない (「希少度による品揃え」参照)。**性能 (AC / 打撃ダイス) を選定基準にしてはならない**: 本データには
  安価で高性能なフレーバー品 (`サイコフレームヘルメット` AC26 が 75G 等。
  `鉄の甲羅` AC22 も以前は 1G だった) があり、性能で選ぶと予算が効かず Lv5 個体でも防具AC計 41〜86 に
  達する。実測比較は下表。性能値 (`calc_armament_quality`) は
  「装備しても無意味な AC0 の品」を候補から除く用途にのみ使う。

  | 選定基準 | Lv5 | Lv20 | Lv40 | Lv99 |
  |---|---|---|---|---|
  | 価値 (採用) | 防具AC計 17 / 武器ダイス 5 | 26 / 6 | 37 / 10 | 42 / 20 |
  | 性能 (不採用) | 41 / 5 | 79 / 6 | 80 / 16 | 86 / 24 |

- **候補の除外条件**: 希少度が無いか 100 を超える品 (通常フロアに出ない品)・
  固定アーティファクト化する品 (`INSTA_ART`)・クエスト専用品・呪い付きの品
  (`CURSED` / `HEAVY_CURSE` / `PERMA_CURSE`)・価値 0 の品・性能 0 の品。
- **役割装備との関係**: SOLDIER / WARRIOR の近接武器、ARCHER / RANGER の弓、
  MAGE の軽装で既に埋まったスロットはそのまま残し、その価値を予算から差し引く
  (二重取りしない)。よって**役割装備の 3 関数より後**、一般ドロップより前に呼ぶ。
- **バランス影響**: 装備は AC (`CreatureEntity::get_ac()`) と近接ダメージ
  (`calc_weapon_melee_damage`) に反映されるため、**人型系・竜体で職業を持つ
  モンスターが強化される** (獣・蟲等は体構造の軸、職業なしは職業の軸で対象外)。
  既定値 `level * 50` では防具AC計が Lv5 で +17 / Lv99 で +42 程度、近接武器を
  持たなかった個体も武器を持つようになる。死亡時は装備ごと床へ落ちるため
  アイテム供給も増える。調整は `ARMAMENT_LEVEL_PER_LEVEL` (既定 50)・対象
  スロット表・体構造ごとの `is_armament_capable`・`ARMED_PROFESSION_MASK` で行う。
- **職業の軸を足した時点の実データ影響 (意図的な弱体化)**: 武装度充填の対象に
  なり得る体構造の 1,434 体のうち、職業フラグを持つのは **370 体**だけで、
  残り **1,064 体が武装度由来の装備を失う**。レベル帯別の内訳は Lv0 が 92 /
  Lv1-9 が 86 / Lv10-29 が 264 / Lv30-59 が 444 / Lv60 以上が 178 体。
  表示シンボル別では `p` (人間) 252 / `H` (混成獣) 96 / `t` (街の人間) 89 /
  `g` (ゴーレム) 89 / `h` (小人) 80 / `D` (古竜) 77 が多い。
  - **職業フラグを持たない高位ユニークも裸になる**。灰色の『ガンダルフ』(772) /
    アンバーの強者『ジェラード』(807) / 世紀末覇者『ラオウ』(1018) /
    黄金王『アル=ファラゾン』(978) / 『ルパート将軍』(934) /
    竜殺しの始祖『ミラーク』(1212) 等、Lv60 以上で `equip_kind` も職業フラグも
    持たない個体は 39 体ある。**武装させたい個体には職業フラグ (`WARRIOR` 等) を
    足すか `equip_kind` で得物を名指しするか `armament_level` を明示指定する**
    のが是正手段で、どれも既存の仕組みで足りる。
  - 元々 `is_armament_capable()` が false だった獣・蟲・不定形等は本変更の
    対象外 (以前から無装備)。
  - **実測 (A/B、同一バイナリ)**: 石の巨像 (558, `HUMANOID` / Lv36 / 職業
    フラグなし / `equip_kind` なし / `ONLY_GOLD` でも `DROP_*` でもない) を
    6 体召喚して撃破し、全感知して床の装備品 (`grid_map.found_items` の
    武器・防具 tval) の増分を数えた。

    | 条件 | 撃破数 | 装備品の増分 |
    |---|---|---|
    | `armament_level` 未指定 (職業ゲートが効く) | 5 | **0 個** |
    | `armament_level: 1800` を明示指定 (ゲートを抜ける) | 5 | **35 個 = 1 体あたり 7 個** |

    7 個は対象スロット (胴・利き手・頭・逆手・脚・腕・体の上) の数と一致する。
    **後者が本変更前の挙動**にあたり、職業を持たない Lv36 の石像が全身 7 部位を
    着込んでいたことと、`armament_level` の明示指定が逃げ道として機能することを
    同時に確認できる。
#### 高位ユニークへの職業指定 (9 体)

職業の軸を足したことで裸になった高位ユニークのうち、**メンテナが職業を名指しした
9 体**に職業フラグ・`player_class`・`realm_abilities` を付与した。これにより武装度
充填の対象へ戻り、同時に「どの職業の個体か」がデータとして残る。

| id | 種族 | Lv | 指定 | `flags` 追加 | `player_class` | `realm_abilities` | `realm_abilities2` |
|---|---|---|---|---|---|---|---|
| 1811 | 憤怒の上級王『フェアノール』 | 85 | 破邪パラディン | `PALADIN` | `PALADIN` | `CRUSADE` | — |
| 1825 | 聡明の上級王『フィンゴルフィン』 | 82 | 破邪パラディン | `PALADIN` | `PALADIN` | `CRUSADE` | — |
| 2203 | 太陽の光の王『グウィン』 | 83 | 戦士 | `WARRIOR` | `WARRIOR` | — | — |
| 858 | メルドールの神王『アンナタール』 | 98 | 仙術暗黒メイジ | `MAGE` | `MAGE` | `SORCERY` | `DEATH` |
| 1018 | 世紀末覇者『ラオウ』 | 69 | 修行僧 | `KARATEKA` | `MONK` | — | — |
| 772 | 灰色の『ガンダルフ』 | 60 | 破邪入メイジ | `MAGE` | `MAGE` | `CRUSADE` | — |
| 934 | 『ルパート将軍』 | 71 | 超能力者 | `MINDCRAFTER` | `MINDCRAFTER` | — | — |
| 1212 | 竜殺しの始祖『ミラーク』 | 73 | トランプレンジャー | `RANGER` | `RANGER` | `NATURE` | `TRUMP` |
| 978 | 黄金王『アル=ファラゾン』 | 64 | 戦士 | `WARRIOR` | `WARRIOR` | — | — |

**3 つのキーはそれぞれ別の軸を担う**。混同しないこと。

| キー | 効果 |
|---|---|
| `flags` の職業フラグ | `has_armed_profession()` を真にして**武装度充填を復活**させる。加えて `WARRIOR` は役割装備の近接武器、`MAGE` は軽装 (ローブ)、`RANGER` は弓を 1 点ずつ得る |
| `player_class` | C1 の `pclass` 付与。**現状は効果未反映**で、`player_birth_as_monster` でその種族を選んだときのプレイヤー職業にだけ効く。将来 C トラックで職業特典を反映する際の土台 |
| `realm_abilities` / `..2` | C6 の realm→`MonsterAbilityType` 写像。**本 9 体は全員 `skill.probability` を持つ (freq_spell > 0) ので実際に詠唱能力が増える** |

- **職業の割り当ては `PlayerRealm` の職業別領域テーブルに沿わせてある**
  (`src/player/player-realm.cpp` の `realm1_choices` / `realm2_choices`)。
  - `PALADIN` の第1領域は `{CRUSADE, DEATH}` なので**破邪パラディンは正規の構成**。
    パラディンに第2領域は無いため `realm_abilities2` は書かない。
  - `MAGE` は第1・第2領域とも 10 領域から自由なので `SORCERY` + `DEATH`
    (仙術暗黒) も `CRUSADE` 単体 (破邪入り) も正規。
  - **`RANGER` の第1領域は `NATURE` 固定**で、`TRUMP` は第2領域にしか置けない。
    よって「トランプレンジャー」は `NATURE` + `TRUMP` と書く
    (レンジャーは第2領域で呼び分けるのが慣例)。
  - `WARRIOR` / `MONK` / `MINDCRAFTER` は領域テーブルに項目が無い (領域魔法を
    使わない職業) ので `realm_abilities` を書かない。
- **`realm_abilities` による詠唱能力の増分 (実データ)**。詠唱**頻度**
  (`skill.probability`) は変えていないので「撃つ回数」は不変で、**撃つ中身の幅が
  広がる**変更になる。

  | 種族 | 既存能力数 | 新規 | 新規の内訳 |
  |---|---|---|---|
  | フェアノール | 12 | +4 | BO_LITE / SCARE / CAUSE_2 / CAUSE_4 |
  | フィンゴルフィン | 12 | +4 | BO_LITE / SCARE / CAUSE_2 / CAUSE_4 |
  | アンナタール | 24 | +11 | SLOW / BLINK / HOLD / TELE_TO / TELE_AWAY / CAUSE_1〜3 / BO_NETH / DRAIN_MANA / S_UNDEAD |
  | ガンダルフ | 20 | +3 | BO_LITE / BA_LITE / CAUSE_2 |
  | ミラーク | 9 | +9 | BO_FIRE / BO_COLD / BO_ELEC / BA_POIS / BLINK / TELE_AWAY / S_MONSTER / S_MONSTERS / S_HOUND |

  - 9 体とも実効レベル (`monrace.level/2`) が 30〜49 で
    `REALM_ADVANCED_ABILITY_MIN_LEVEL` (20) 以上なので、**基本能力と高位能力の
    両方**が入る。
  - **低位能力の混入で強化とは言い切れない**。アンナタール (Lv98) が `CAUSE_1` や
    `BLINK` を覚えると、`BA_MANA` 等の主力を撃つ代わりにそれらを選ぶ手番が生じる
    ため、実質的には**弱化しうる**。詠唱の幅を広げたくない場合は当該
    `realm_abilities` を外せばよい (職業フラグと `player_class` だけ残せば
    武装度充填と職業記録は保たれる)。
- **修行僧が武器を構える粗は解消済み**。当初 `KARATEKA` は役割装備を持たない一方で
  武装度充填の対象 7 部位に利き手が含まれるため、ラオウが価値基準で選ばれた近接
  武器を持っていた (実測で三節棍を構えた)。後述の
  「修行僧系モンスターの装備 (`KARATEKA`)」で**利き手・逆手を除いた専用スロット表**を
  足して素手に戻してある。
- **スキーマ変更は不要**。`player_class` / `realm_abilities` / `realm_abilities2` は
  C1 / C6 で既に `schema/MonraceDefinitions.schema.json` に登録済で、本件が
  **実データでの初めての使用例**になる。
- **実測 (ヘッドレス)**: 新データでゲームが正常起動し、リーダーが新キー 3 種と
  職業フラグを受け付けることを確認。さらにラオウ (1018、召喚能力も護衛も無いので
  他個体の装備が混ざらない) を召喚すると
  **「世紀末覇者『ラオウ』は三節棍で攻撃してきた。」**が出て、職業フラグによる
  武装の復活を確認した。なお 三節棍 (3d3) は中国武術の得物なので、この回は
  価値基準の抽選がたまたま修行僧らしい品を引いている (**毎回そうなる保証は無い**
  のが上記の粗)。

#### 役割装備の初期武器と和風武器 (SAMURAI)

職業フラグ (`kind_flags`) を持つモンスターには、武装度充填より**先**に
役割相応の得物を 1 点ずつ与える (`src/monster-floor/monster-drop-generator.cpp`)。

| フラグ | 与えるもの | スロット | レベル帯テーブル |
|---|---|---|---|
| `SOLDIER` / `WARRIOR` | 近接武器 (西洋武器) | 利き手 | `get_initial_weapon_tiers()` |
| **`SAMURAI`** | **近接武器 (和風武器)** | 利き手 | **`get_initial_samurai_weapon_tiers()`** |
| **`NINJA`** | **近接武器 (軽量な短刀類) + 盾なし・軽装のみ** | 利き手 / 防具全般 | **`get_initial_ninja_weapon_tiers()`** / **`get_ninja_armament_slot_entries()`** |
| `ARCHER` / `RANGER` | 弓 | 射撃 | `get_initial_bow_tiers()` |
| `MAGE` | 軽装 (胴体防具) | 胴 | `get_initial_robe_tiers()` |
| `KARATEKA` | 道着 (787) | 胴 | なし (常に道着。`equip_karateka_monster_keikogi()`) |

- どの表も**先頭から順に `monrace.level >= min_level` で最初に一致した段**を使い、
  その候補から等確率で 1 つ選ぶ。4 つの表の走査は共通ヘルパ
  `decide_initial_item(tiers, level, fallback)` に集約してある。
- **系統の優先順位は `NINJA` > `SAMURAI` > `SOLDIER` / `WARRIOR`**
  (`decide_initial_weapon_style()`)。`NINJA` を最優先にするのは、忍者の得物制限が
  「重い武器を持つと重装備判定に近付く」という**制約**であり、侍の和風武器が単なる
  **好み**であるのに対して破ると噛み合わなくなるため。実データで複数持ちは
  巨大サイバーワイアーム天使悪魔リッチ 929 の 1 体だけ (NINJA + SAMURAI +
  WARRIOR 等) で、これは忍者扱いになる。
- 種族定義の `equip_kind` / `equip_tval` は**本関数より先**に走るため、
  製作者が名指しした得物はそのまま残る (サムライ 901 / 葦名流門弟 1488 /
  『魔神龍之介』1958 のカタナ、神州無敵『桃太郎卿』1843 の野太刀)。
- **文明水準を持つ個体は、表の中でもできるだけ同じ時代の品を選ぶ** (`decide_initial_item()`、#9876)。
  同じ時代 → 1 段古い時代 → … の順に、レベルの合う段から下の段へ向かってその時代の品を含む最初の段を探し、
  その段のうちその時代の品 (と未分類の品) から選ぶ。表のどこにも選べる時代の品が無ければ従来どおり。
  表の品はほとんどが鉄器時代なので、変わるのは次の場合だけ:
  - **石器・青銅器時代の兵士・戦士は棍棒 (青銅器はムチも) を持つ** (スモール・コボルド 29 / コボルド 30 /
    スノットリング 87 / イウォーク 92 / ファルメル・ナイトプロウラー 1225 / ファルメル・ウォーモンガー 1227 /
    盗跖の手下 2054)。**Lv46・60 のファルメルも棍棒になる明確な弱体化**。石器時代の武器を表に足せば解消する。
  - 鉄器時代以降の個体は、段の中の古い時代の品 (Lv0 段の棍棒・Lv5 段のムチ・侍の Lv10 段の六尺棒) を持たなくなる。
  - メイジの軽装は、Lv15 段がローブだけ、Lv40 段が鋲付軟革よろいだけになる (軟革よろいは石器時代)。石器時代のメイジは軟革よろい。
  - 工業化時代以降の品は表に無いので、工業化時代以降の個体は鉄器時代の品を持つ。

**和風武器のレベル帯テーブル** (期待値は西洋側の同帯と揃えてあり、**和風化に伴う
強弱の変化はほとんど無い**):

| 最低 Lv | 候補 | 打撃ダイス期待値 | 西洋側の同帯 |
|---|---|---|---|
| 40 | 野太刀 (5d4) | 12.5 | Lv40: 11.3 / Lv60: 14.7 |
| 30 | カタナ (3d4) / 薙刀 (2d6) / 鉄棒 (2d7) | 7.5 | 8.5 |
| 20 | カタナ (3d4) / 脇差し (2d4) / 薙刀 (2d6) | 6.5 | 6.0 |
| 10 | 脇差し (2d4) / 忍者刀 (1d9) / 六尺棒 (1d11) | 5.3 | 4.8 |
| 5 | 短刀 (1d5) / 脇差し (2d4) | 4.0 | 3.7 |
| 0 | 短刀 (1d5) | 3.0 | 3.0 |

- **実データ (`SAMURAI` 持ち 27 種) の内訳**: Lv40 段 7 種 / 30 段 10 種 /
  20 段 6 種 / 10 段 3 種 / 0 段 1 種 (虎眼流入門者 Lv3)。**Lv5 段に該当する
  種族は現状いない**が、将来のデータ追加のために残してある。うち 4 種は
  `equip_kind` 指定済みなので役割装備は走らない。
- **候補は刀・薙刀・鉄棒といった侍の得物に絞ってある**。ヌンチャク (2d3)・
  錫杖 (1d7)・三節棍 (3d3) は和風だが武術家・僧の得物なので、虎眼流の入門者が
  ヌンチャクを振るような不整合を避けるため含めない。
- **最上段が Lv40 で止まるのは、和風武器の打撃ダイスが野太刀 (5d4) で打ち止めに
  なるため**。西洋側の Lv60 段 (首切りソード 4d5 / ヘヴィ・ランス 4d8 /
  グレート・ハンマー 4d6) に相当する和風武器が実データに無いので、Lv60 以上の
  個体も野太刀を持つ。隼の剣 (1d6) は速度特化で打撃ダイスが小さく価値 3500G と
  武装度予算を食い潰すため、青龍刀 (4d5) は中華風のため、いずれも候補に含めない。
- **バランス影響**: `SAMURAI` 持ちは全 27 種のうち 26 種が `SOLDIER` /
  `WARRIOR` を持たないため、**これまで利き手は武装度充填 (価値基準の任意の武器)
  任せだった**。本変更の実効は「価値基準で選ばれた西洋武器」→「レベル相応の
  和風武器」への置換で、和風武器は 30〜579G と安いため余った予算は他部位へ
  繰り越される (防具がやや上等になる)。調整は上表で行うこと。

#### 忍者系モンスターの装備 (`NINJA`)

`kind_flags` に `NINJA` を持つ個体には、**職業忍者 (`PlayerClassType::NINJA`) と
同じ装備プロフィール**を与える。根拠はすべて職業忍者側の実装にある。

| 項目 | 内容 | 根拠 |
|---|---|---|
| 近接武器 | **刀剣 (SWORD) の軽量な短刀類のみ** | 職業忍者の武器熟練度 (`ClassSkillDefinitions.jsonc` id 26) で SKILLED 以上になれるのは ダガー / 短刀 / 忍者刀 / 毒針 (MASTER) と マン・ゴーシュ / レイピア / スモール・ソード / ショート・ソード / 脇差し / 隼の剣 (SKILLED) だけ |
| 鈍器・長柄 | **持たせない** | `heavy_armor()` は忍者の場合「刀剣より重い分類の手持ち武器の重量」も防具重量に合算するため、持つだけで重装備判定に近付く |
| 盾 | **持たせない** (逆手スロットを対象外にする) | 盾を持つと `has_ninja_speed()` が偽になり加速・隠密ボーナスを失う |
| 胴 | **軽装 (SOFT_ARMOR) のみ** | `heavy_armor()` の重量判定 (防具重量 > 100 + レベル×4) に掛かると加速・隠密にペナルティ |
| 頭・脚・腕・体の上 | 従来どおり武装度予算で充填 | いずれも軽量な部位 |

**重要 — 盾・重鎧の制限は現状「整合性のための縛り」であって、モンスターに
ペナルティが生じるわけではない。** `CreatureClass::equals()` は
`!creature.is_player()` で常に false を返すため、`heavy_armor()` も
`has_ninja_speed()` も**モンスターでは発火しない** (加速・隠密の算出自体が
`PlayerSpeed` / `PlayerStealth` のプレイヤー専用経路)。よって実測で変わるのは
**近接武器と、盾枠を外したことによる AC** だけ。それでも職業忍者の基準に揃えて
おくのは、(a) 「忍者が大盾と重鎧で固めている」という見た目の不整合を避けるため、
(b) C1 (`player_class`) でモンスターに職業を付与する拡張や
`player_birth_as_monster` (NINJA 持ちを選ぶとプレイヤーの職業が忍者になる) で
同じ基準が効いてくるため。

**忍者の近接武器テーブル** (`get_initial_ninja_weapon_tiers()`):

| 最低 Lv | 候補 | 打撃ダイス期待値 |
|---|---|---|
| 20 | 忍者刀 (1d9) / 脇差し (2d4) | 5.0 |
| 10 | 短刀 (1d5) / ショート・ソード (1d7) / 脇差し (2d4) | 4.0 |
| 5 | 短刀 (1d5) / マン・ゴーシュ (1d5) / ショート・ソード (1d7) | 3.3 |
| 0 | ダガー (1d4) / 短刀 (1d5) | 2.8 |

- **最上段が Lv20 で止まるのは、職業忍者が扱える武器の打撃ダイスが忍者刀 (1d9) /
  脇差し (2d4) = 期待値 5.0 で打ち止めになるため**。隼の剣 (1d6) は Lv55 の忍者の
  象徴的な得物だが打撃ダイスはさらに小さく、価値 3500G が武装度予算を丸ごと
  食い潰すので含めない。毒針 (1d1) も打撃ダイスが無いので除く。
- **実データ (`NINJA` 持ち 12 種) は全て Lv20 以上**なので、現状使われるのは最上段
  だけ。下 3 段は将来のデータ追加のために残してある。うち 1 種
  (ソウカイヤの手下『オフェンダー』1848) は `equip_kind` でダガーを持つので
  役割装備は走らない。
- **これは意図的なバランス変更 (弱体化)**。`NINJA` 持ち 12 種はいずれも
  `SOLDIER` / `WARRIOR` を持たず、従来は利き手が武装度充填 (価値基準の任意の武器)
  任せだった。Lv45〜82 の個体は予算 2250〜4100 で 500〜850G 級の重い武器
  (首切りソード 4d5 等、期待値 12 前後) を持ち得たが、忍者刀 (期待値 5.0) に
  置き換わる。**モンスターには職業忍者の背後からの強打・会心補正が無いため、
  この差は素の弱体化になる**。許容できない場合は上表に 隼の剣 を足すか、
  `decide_initial_weapon_style()` で `NINJA` の優先順位を下げること。
- **盾を外した分の予算は他部位へ繰り越される**ため、防具 AC の総和は盾 1 枠ぶん
  丸ごと下がるわけではない。胴を軽装限定にした分も同様。
- `get_ninja_armament_slot_entries()` は**必ず `get_armament_slot_entries()` の
  部分集合であること** (後述の `get_monk_armament_slot_entries()` も同じ)。
  購入候補のキャッシュ `get_armament_candidates()` は既定の
  表から作るため、既定に無いスロットや種別を足しても候補が引けない。
  この絞り込みのため `pick_armament()` はスロット番号ではなく
  `ArmamentSlotEntry` を受け取り、キャッシュ済み候補を種別で再フィルタする。
- **役割のスロット表は武装度充填だけでなく一般ドロップにも効く**
  (`give_drop_item_to_monster()`)。`CreatureEntity::acquire_item()` の自動装備は
  体構造 (`can_equip_to()`) しか見ないため、**既定の表から外した組合せは一般
  ドロップ経路で明示的に弾く**。これが無いと `DROP_*` を持つ修行僧がドロップの
  武器を構えて素手打撃すべてに武器ダイスが乗り、忍者が盾や重鎧を身に着けてしまう
  (スロット表を絞った意味が消える)。判定は
  `is_restricted_by_role_slots(monrace, slot, tval)` で、**既定の表が扱わない部位
  (指輪・首飾り・射撃・光源) は制限しない** (これらは武装度充填固有の理由で
  対象外なだけで、装備を禁じる意図は無い)。種族定義の `equip_*` と役割装備は
  製作者の明示指定なので本経路を通さず、所有権の刻印と死亡時の落下も変わらない。

#### 修行僧系モンスターの装備 (`KARATEKA`)

`kind_flags` に `KARATEKA` を持つ個体には、**利き手・逆手を外した専用スロット表**
(`get_monk_armament_slot_entries()`) を使う。武装度予算で埋めるのは
**胴・頭・脚・腕・体の上の 5 部位だけ**で、既定の表 (7 部位) から手の 2 部位を
落とした部分集合になっている。

| 項目 | 内容 | 根拠 |
|---|---|---|
| 利き手 | **空けておく** | プレイヤー `MONK` の素手打撃判定 `is_martial_arts_mode()` (`src/player/player-status.cpp`) が `empty_hands()` の `EMPTY_HAND_MAIN` を要求する。**利き手に何かを持つと martial arts を失う** |
| 逆手 | **空けておく** | プレイヤー側は `can_attack_with_sub_hand()` が近接武器のみを見るため**盾は素手打撃を壊さない**。機械的な必要は無いが、修行僧が盾を構えているのは見た目の不整合なので併せて外した (**フレーバー上の判断**) |
| 胴 | **道着 (787)**。武装度充填でも軽装 (SOFT_ARMOR) のみ | 武術家らしい装いとして、武装度充填より先に役割装備で全員に着せる。スロット表を軽装限定にしているのは、プレイヤー `MONK` も `heavy_armor()` の重量判定 (5 部位の防具重量合計 > 100 + レベル×4) に掛かると加速 (Lv10 以降) と耐麻痺 (Lv25 以降) を失い、隠密にもペナルティを受ける。忍者と同じ扱いで重鎧を外す (`heavy_armor()` 自体はモンスターでは発火しないので、忍者の盾・重鎧制限と同様「整合性のための縛り」) |
| 頭・脚・腕・体の上 | 従来どおり武装度予算で充填 | 素手打撃に干渉しない |

- **体装備は全員が道着** (`equip_karateka_monster_keikogi()`)。レベルや文明水準に依らず、道着
  (AC4 / 3G) を着る (武装度に応じて上質・高級品になりうる)。`equip_kind` で胴の品を指定した個体はそちらが優先される (別の服を着せたい個体はこれで名指しする)。
  `NINJA` を兼ねる 929 は対象外 (優先順位は `NINJA` > `KARATEKA`)。敵として生成したときだけの処理で、モンスターとして始めたときの装備は変わらない。
  - **意図的なバランス変更**: 胴の AC は下がるが、道着が安いので余った予算は頭・脚・腕・体の上へ回る。
    下記の「胴の軽装限定」「抽選対象の AC」の記述は、道着を着せる前の武装度充填の試算。
- **モンスターの近接では利き手を空けることが実質的に効く**。
  `CreatureEntity::select_melee_weapon_slot()` は `HIT` / `PUNCH` / `SLASH` /
  `STING` のいずれでも手の武器を使うため、利き手が埋まると
  **`PUNCH` の素手連撃すべてに武器ダイスが乗る** (`calc_weapon_melee_damage`)。
  忍者の盾・重鎧制限が「モンスターでは発火しないが整合性のための縛り」だったのに
  対し、**こちらはモンスターの実挙動に直接効く**。
- **優先順位は `NINJA` > `KARATEKA`**。`decide_initial_weapon_style()` の得物の
  優先順位と揃えてある。実データで両方を持つのは**巨大サイバーワイアーム天使悪魔
  リッチ (929) の 1 体だけ**で、忍者の役割装備が利き手を埋めるため修行僧表との
  差は逆手 (盾) だけになる。
- **役割装備は別経路なので弾かれない**。`KARATEKA` と `WARRIOR` / `SOLDIER` /
  `SAMURAI` を併せ持つ個体は役割装備で利き手が埋まる (製作者の明示指定を尊重)。
  実データでは上記 929 のみが該当。
- **これは意図的なバランス変更 (弱体化)**。`KARATEKA` 持ちは全 27 体で、**26 体は
  武器役割も `equip_kind` も持たない**ため、これまで利き手は武装度充填 (価値基準の
  任意の武器) 任せだった。最高位の グレーター・カラテカ・デーモン (2235, Lv65) や
  古ウルクの修羅 (1478, Lv65) は予算 3250 で高価な武器を持ち得たが、本変更で
  **全員が素手に戻る**。素手打撃のダイスは元から強力 (ラオウは `PUNCH` 16d16 ×3) な
  ので、武器ダイスぶんの上乗せが消える形。
- **逆手を外した分・利き手を外した分の予算は他 5 部位へ繰り越される**ため、防具 AC の
  総和は 2 枠ぶん丸ごと下がるわけではない。胴を軽装限定にした分も同様
  (重鎧より安い軽装が選ばれた余りは頭・脚・腕・体の上へ回る)。
- **胴の軽装限定が実際に効くのは Lv50 以上の 6 体だけ**。胴はスロット表の先頭なので
  枠の上限は `武装度 / 5` = `level * 10` で、重鎧の最安値 (500G) に届くのは Lv50 以上。
  それ未満の個体は候補に重鎧が入らないため**抽選結果が変わらない**。実データの
  `KARATEKA` 27 体のうち該当は レッサー・カラテカ・デーモン (51) / 超電磁空手の達人
  『刀耳』(61) / グレーター・カラテカ・デーモン (65) / 古ウルクの修羅 (65) /
  ラオウ (69) / 巨大サイバーワイアーム天使悪魔リッチ (99) で、**うち 929 は NINJA も
  持つので元から忍者表 (胴は軽装限定) を使う**から、実効は 5 体。
  Lv65 の枠 650G で比べると抽選対象の AC は平均 11.6 (最大 14、錆びた鎖かたびら) →
  平均 9.5 (最大 11、革製スケイル・メイル) で**胴 1 枠あたり約 -2**。
  なお重鎧は AC 80 (ガンダリウム合金製プレート・メイル) まであるが 50000G なので、
  武装度予算では元々届かない。
- **一般ドロップで拾った武器も手に入らない**。`generate_monster_drop_items()` は
  役割装備・武装度充填より**後**に走るので、本スロット表で空けた利き手が残っている。
  この経路は `give_drop_item_to_monster()` を通して所持品送りにする (上記
  「武装度による装備枠の充填」の役割スロット表の項を参照)。**実データの
  KARATEKA 27 体のうち 26 体が `DROP_*` を持つ**ため、対処しないと素手の方針が
  ほぼ毎回破られる。
- 特定の修行僧にだけ武器を持たせたい場合は `equip_kind` で得物を名指しすればよい
  (固定装備は武装度充填より先に走り、本スロット表を経由しない)。
- **実測 (A/B、同一バイナリ)**: 前節の職業ゲートと同じ被験体 石の巨像
  (558, `HUMANOID` / Lv36 / `equip_kind` なし / `DROP_*` なし) を召喚・撃破し、
  床の装備品 (`grid_map.found_items` の武器・防具 tval) の増分を数えた。

  | 条件 | 撃破数 | 装備品の増分 | 1 体あたり |
  |---|---|---|---|
  | 職業なし + `armament_level: 1800` を明示指定 (既定の 7 部位表) | 5 | **35 個** (`SWORD` 4 / `HAFTED` 1 / `SHIELD` 5 / 防具 5 部位 各 5) | 7 個 |
  | `KARATEKA` を一時付与 (修行僧の 5 部位表) | 6 | **30 個** (`CLOAK` 6 / `GLOVES` 6 / `SOFT_ARMOR` 6 / `HELM` 6 / `BOOTS` 6) | 5 個 |

  後者は**利き手系 (SWORD / POLEARM / HAFTED / DIGGING / BOW) が 0、逆手 (SHIELD) も
  0**で、残る 5 部位がちょうど撃破数ぶんずつ出ている。前者が利き手の武器 5 個と盾
  5 個を含むのと対比して、スロット表の絞り込みが効いていることを確認できる。
  - **検証上の注意**: 前の試行で場に残った個体を 8 方向のデバッグ攻撃が巻き込むため、
    **ベースライン計測の前に掃討スイープを回すこと**。これを入れる前の計測では
    DELTA に武器 4 個・盾 4 個が混ざり、修行僧表が効いていないように見えた
    (掃討を足すとベースラインが 196 → 244 に上がり、差分 48 個が前の試行の残骸
    だったことが確定した)。

#### 装備品の文明水準 (`civilization`)

装備が「どの文明段階の産物か」を表す分類。シムアースの文明段階に倣った 8 段階で、
`BaseitemDefinition::civilization` (`CivilizationLevel`、
`src/system/baseitem/civilization-level-types.h`) に持つ。JSON
`lib/edit/BaseitemDefinitions.jsonc` の `civilization` キーで指定する。

```jsonc
"civilization": "IRON",
```

| トークン | 水準 | 目安となる素材・技術 |
|---|---|---|
| `STONE` | 石器時代 | 石・木・骨・毛皮を打ち削って作る品 |
| `BRONZE` | 青銅器時代 | 銅・青銅・金の鋳造、織物、初期の冶金 |
| `IRON` | 鉄器時代 | 鉄・鋼の鍛造。中世の武具一般 |
| `INDUSTRIAL` | 工業化時代 | 機械加工・火薬・ゴム・規格化された量産品 |
| `ATOMIC` | 原子力時代 | 合成樹脂・特殊合金・核技術 |
| `INFORMATION` | 情報化時代 | 電子制御・計算機・サイバネティクス |
| `SOLAR` | 太陽系進出時代 | 恒星間に至らない宇宙開発技術 |
| `GALACTIC` | 銀河系進出時代 | 恒星間航行を前提とする超技術 |

- **8 個のフラグではなく単一の enum フィールドにしてある**。水準は相互排他であり、
  フラグ 8 個では `STONE` と `ATOMIC` を同時指定した矛盾データを作れてしまう。
  また将来モンスター側の水準と突き合わせる判定 (後述) で順序比較を行うため、
  体構造 (`body_structure`) と同じ「列挙型 + JSON 文字列トークン」の形を採る。
- **enum 値の順序がそのまま文明の進み具合を表す**。中間への挿入はせず
  **末尾 (`MAX` の直前) に追加**すること。ベースアイテム定義は JSON 由来で
  セーブデータに載らないため、**セーブデータバージョンの更新は不要**。
- トークンは `baseitem_civilizations` (`src/definitions-reader/baseitem-tokens-table.cpp`)、
  読込は `BaseitemReader::set_baseitem_civilization()`。**未知のトークンは
  読込時エラー**なので、起動できること自体がトークンとデータの検証になる。
  スキーマ `schema/BaseitemDefinitions.schema.json` に 8 トークンの `enum` を登録済。
- 表示名は `civilization_level_name()`
  (`src/system/baseitem/civilization-level-types.cpp`)。「時代」は含まない
  (「石器」「青銅器」…) ので、文に埋める側が「〜時代の産物だ」を作る。
- `*鑑定*` は **「それは〜時代の産物だ。」** を出す
  (`src/perception/identification.cpp`)。**`trivial_info` の確定より前に積んでいる**
  点が重要で、武器・防具のほぼ全てに付く分類なので、後に積むと
  **全ての装備が「特筆すべき情報あり」になり「特に変わったところはないようだ。」が
  出なくなる**。既存の「製造元: 〜」(`alliance_idx`) と同じ扱い。

**分類の基準**: **その品の形と素材を作り出すのに必要な最低の技術段階**で決め、
**付与される魔力は水準に数えない**。「どの時代に流行ったか」ではなく
「どの文明なら作れるか」を見るので、魔術師の杖 (木の杖) は `STONE`、
コペシュ (青銅器時代の鎌状剣) は `BRONZE` になる。後述のモンスター側との
突き合わせを「その文明が作れる品か」で判定できるようにするための基準。

**付与済み: 武器 111 点 + 防具 131 点 = 242 点のうち 207 点。**

| 水準 | 武器 | 防具 | 代表例 |
|---|---|---|---|
| `STONE` | 16 | 14 | 石のナイフ / 棍棒 / 丸太 / 六尺棒 / スリング / ショート・ボウ / 矢 / 丸い小石 / 革製シールド / 軟革ブーツ / 毛皮のクローク / 軟革よろい |
| `BRONZE` | 5 | 30 | コペシュ / 黄金の槍 / 錫杖 / ムチ / ハープ / 金属製シールド / 金の冠 / ローブ / 道着 / 金属製スケイル・メイル / エルフのクローク |
| `IRON` | 77 | 29 | 刀剣・長柄・鈍器の大半 / 鉄ヘルメット / プレート・メイル各種 |
| `INDUSTRIAL` | 3 | 26 | 火炎放射器 / ロスマリヌス / ダイヤモンド・エッジ / サングラス / 軍服 / 軍靴 / ブリーフ / ダンボール箱 / アルミホイルハット |
| `ATOMIC` | 1 | 1 | 光線銃 / アンガルタ制式パワードスーツ |
| `INFORMATION` | 1 | 0 | 進化する銃 |
| `SOLAR` | 0 | 2 | ガンダリウム合金製プレート・メイル / サイコフレームヘルメット |
| `GALACTIC` | 0 | 2 | 惑星戦士用戦闘ジャケット / スカウター |
| 未分類 (`NONE`) | 8 | 27 | ミスリル・アダマンタイト製の品 / ドラゴン素材の品 / カオス・ブレード / 死の大鎌 / 影のクローク / 天上のクローク |

**未分類 (`NONE`) = 「一般的なファンタジーの中でもレアな品」 35 点。**
素材や由来そのものが実在の文明の産物でなく、**どの文明段階でも作れない**ため
意図的に分類しない (キーを省略する)。同種の品を足す場合もキーを書かないこと。

| 分類 | 品目 (id) |
|---|---|
| 幻想金属 | アダマンタイト製プレート・メイル (118) / ミスリル製プレート・メイル (119) / ミスリル製鎖かたびら (120) / ミスリルの弾 (196) |
| 竜素材 | ドラゴン・スケイルメイル 13 色 (400-412) / ドラゴン・ヘルム (413) / ドラゴン・シールド (414) / ドラゴン・グローブ (584) / ドラゴン・ブーツ (585) / ドラゴン・ビキニ (759) |
| 超常の武器 | カオス・ブレード (36) / 粉砕のメイス (57) / 切り裂きの大鎌 (72) / 魔術師の杖 (581) / 毒針 (592) / 死の大鎌 (594) / 隼の剣 (635) |
| 魔法の防具 | ミラー・シールド (122) / 影のクローク (124) / 魔法を防ぐクローク (692) / 天上のクローク (611) |
| 邪神の装具 | メンシスの檻 (696) / 黄衣の頭冠 (705) |

- **当初はミスリル・アダマンタイト・竜素材を `IRON` としていた** (「素材は文明の
  産物でなくとも、装具へ仕立てるには鉄器水準の鍛造を要する」という理由)。
  本方針変更でこれらは未分類に移した。**実挙動の差は `*鑑定*` の 1 行だけ**
  (水準による絞り込みは未実装のため)。
- **SF 側の水準 (`INDUSTRIAL` 以降) は据え置き**。これらは幻想ではなく技術なので、
  本分類が表そうとしている軸そのものにあたる。
- **エルフのクローク (90) だけは後から未分類を取り消し `BRONZE` に戻した**。
  未分類の品はどの水準の存在でも扱えるため (後述「水準による生成時装備の制限」)、
  石器水準のファルメルがエルフのクロークを羽織ってしまっていた。織物は青銅器水準の
  技術なので `BRONZE` が妥当で、これで石器水準の個体からは外れる。
  **未分類にする品を増やすときは、「その品を石器・青銅器水準の存在が着てよいか」を
  併せて考えること**。作れる水準が言えるなら未分類にせず水準を与えるほうがよい。
- **`INSTA_ART` 付きのアーティファクト専用ベース (冥界の大鉄杖 498 / 堂々たる鉄冠
  499 / 鏡 612 / 矢 613 / 釣り竿 615 / 棒 621 / 弓 622 / 服 623 / ハープ 671 /
  黄金の槍 831 / 進化する銃 588) は形と素材どおりの水準を維持している**。
  一点物であっても形自体 (弓・矢・服) は普通の文明が作れるものなので、
  「付与される魔力は水準に数えない」の原則をそのまま適用した。
- **矢弾は弓の水準に揃えてある**。スリング + 丸い小石 / ショート・ボウ + 矢 は
  `STONE`、クロスボウ + クロスボウの矢 は `IRON`。水準一致での装備付与を入れたときに
  「弓は持てるが矢が持てない」が起きないようにするため。
- **指輪・アミュレット・光源・薬・巻物等は対象外** (武器・防具のみ)。魔法的な装身具は
  文明に縛られる概念ではないため。

#### モンスターの文明水準 (`civilization`)

`MonraceDefinition::civilization` (`CivilizationLevel`) が、その種族が
**どの文明段階に属する存在か**を表す。ベースアイテム側の
`BaseitemDefinition::civilization` と**同一の列挙型・同一のトークン**を使う
(トークン表は `monrace_civilization`、`src/definitions-reader/monrace-tokens-table.cpp`)。
JSON `lib/edit/MonraceDefinitions.jsonc` の `civilization` キーで指定する。

```jsonc
"body_structure": "HUMANOID",
"civilization": "IRON",
```

- 読込は `RaceReader::set_mon_civilization()`。**未知のトークンは読込時エラー**
  なので、起動できること自体がトークンとデータの検証になる。スキーマ
  `schema/MonraceDefinitions.schema.json` に 8 トークンの `enum` を登録済。
- 未指定 (キー省略 = `NONE`) は**文明に属さない存在**。既定値なので、
  獣・不定形・精霊・竜・アンデッド・悪魔・天使等には書かない。
- 思い出 (`display-lore.cpp`) は体構造タグの直後に **`[鉄器文明]`** のような
  タグを出す (`NONE` は記載省略)。**要約表記 (`show_lore_summary`) を有効にした
  ときだけ表示される**点は体構造タグと同じ。スポイラー
  (`monster-info-spoiler.cpp`) には `Civ:` を追記。
- monrace 定義は JSON 由来でセーブデータに載らないため、**セーブデータ
  バージョンの更新は不要**。

**分類の基準**: **「その種族が、どの文明段階の社会に属する者か」**。
アイテム側が「どの文明なら作れるか」なのに対し、こちらは「どの文明の一員か」を
見る。自然の生物・超常の存在はどの文明にも属さないので `NONE`。

**付与済み: 全 2,363 種のうち 831 種。**

| 水準 | 種数 | 代表例 |
|---|---|---|
| `STONE` | 89 | コボルド各種 / イーク各種 / オーガ / トロル / 巨人・タイタン / ファルメル / リザードマン / イウォーク / スメアゴル / スノットリング |
| `BRONZE` | 6 | トゥメルの末裔ら 3 種 (Bloodborne の古代文明) / 盗跖とその手下 (古代中国) / クレイトス |
| `IRON` | 393 | 見習冒険者〜騎士・修行僧・忍者・侍の大半 / オーク / エルフ・ドワーフ・ホビット / 和風の鬼 / 旧来の街の住人 |
| `INDUSTRIAL` | 270 | 現代日本の街の人間 (サラリマン / ヤクザ / 拓也県民…) / GOLAN の軍人 / 淫夢・ネットミーム系 / 西部のならず者 / ヴィクトリア朝ロンドンのトッシャー |
| `ATOMIC` | 29 | 北斗の拳勢 (ラオウ / ケンシロウ / 拳王軍 / 聖帝兵 / 南斗の将 / 牙一族) / チェルノブ |
| `INFORMATION` | 16 | ニンジャスレイヤー勢 (ソウカイヤ / テクノカラテ) / クローン体 / 岩倉玲音 / ブル・ゲイツ / アームストロング上院議員 / ゲノム兵 |
| `SOLAR` | 12 | ガンダム勢 (デギン・ザ・グレート / 鉄華団) / 月面のパワードスーツ兵 (GX-77 / GX-87) / BT-91 マジュー / 刀耳 |
| `GALACTIC` | 16 | ドラゴンボールの宇宙勢 (サイヤ人 / 惑星戦士 / ナメック星人) / 超人ロック勢 / ジュラル星人 / ゾッグ / コーラル (AC6) 関係 |

**付与対象は「文明社会に属する人型知性体」に限っている**。表示シンボル
`p` / `t` / `h` / `k` / `o` / `O` / `T` / `P` / `y` / `n` の 905 種を対象とし、
うち 831 種へ付与、74 種は `NONE` のまま残した。

- **既定はシンボルごとの文明段階**で、個体ごとの例外を明示列挙する方式で分類した。
  既定は `p`=`IRON` / `t`=`INDUSTRIAL` (本作の街の人間は現代日本の人物が主) /
  `h`=`IRON` / `k`=`STONE` / `o`=`IRON` / `O`=`STONE` / `T`=`STONE` /
  `P`=`STONE` / `y`=`STONE` / `n`=`NONE`。
- **`O` の和風の鬼 9 種だけ `IRON`** (金棒を振るうため。緑鬼 1127 は
  `equip_kind` でバトル・アックスを持つのと整合する)。同様に `T` のうち
  武具を用いるオログ・闘トロル 3 種、`P` のうち人里の巨漢 5 種も `IRON`。
- **アンデッド・悪魔・天使・竜・獣・構造体 (`V` / `z` / `s` / `L` / `U` / `u` /
  `A` / `D` / `H` / `g` 等) は全て `NONE`**。生前どの文明の者であったかは問わない
  という線引きで、ミイラ (`M` = 古代文明の遺骸) やリッチ (生前の魔術師) も
  対象外にしてある。**広げる余地はあるが、その判断は保留した**。
- 対象シンボル内でも、神格・精霊・妖怪・異形は個別に `NONE` にしてある
  (メルコール / マンウェ / 閻魔大王 / 雪女 / 河童 / マインド・フレイヤー /
  ナーガ / レプラコーン / ジン系 等 74 種)。
- **`n` (ナーガ) は 9 種すべて `NONE`**。本作のナーガは道具を用いない蛇身の
  怪物として扱われているため。
- 分類は名前と解説文から個別に判断した。**個体単位で JSON を直せば済む**ので、
  違和感のある個体はその行の `civilization` を書き換える (または削除する) こと。

#### 水準による生成時装備の制限 (`is_civilization_usable`)

**武装度充填 (`equip_monster_by_armament_budget`) が、その個体の文明水準で
扱えない品を買わないようにしてある。** 扱える範囲の規則は共通述語
`is_civilization_usable(item_level, user_level)`
(`src/system/baseitem/civilization-level-types.{h,cpp}`) が定める
(**武装度充填はこの述語を直接呼ばず**、同じ範囲を `get_civilization_preference_order()` と
`pick_armament()` の未分類の扱いで実現している。後述「同じ時代の品を優先する」):

| 条件 | 結果 |
|---|---|
| 品側が `NONE` (幻想の品) | **常に可**。どの文明の産物でもないため水準で縛らない |
| 扱う側が `NONE` (文明に属さない存在) | **常に可**。従来どおり制限しない |
| 両者に水準がある | `item_level <= user_level` の**以下判定** |

- **「以下なら可」にしたのは、品側の分類が「作れる最低の技術段階」だから**。
  鉄器文明の兵士は棍棒 (`STONE`) も鉄剣 (`IRON`) も扱える。完全一致にすると
  鉄器水準の射手が `STONE` の矢を撃てない等の穴が開く。
- **既定の挙動が変わるのは「水準を持つ存在 × 水準を持つ品」の組み合わせだけ**。
  上表の 2 つの `NONE` 条項により、水準を付けていない 1,532 種のモンスターと
  未分類の 36 点の品は従来どおり。
- **絞り込みは `pick_armament()` の `is_allowed` 内、`best_cost` の算出より前**で
  行う。後段で弾くと「予算内で最高価な品の半額以上」の帯が空になり、該当スロットが
  裸になる。前段で除けば帯が 1 つ下の品へ自動的に落ちる。
- **`equip_kind` / `equip_tval` は対象外** (役割装備は後に同じ時代を優先するようにした。「役割装備の初期武器と和風武器」節を参照)。製作者の明示指定なので、処理では弾かない。
  代わりにデータ側で個体の水準以下の品に揃えてある (例外はコーウィンの銃士の銃。下記「同じ時代の品を優先する」の末尾を参照)。
- 無効化したい場合は `equip_monster_by_armament_budget()` から `pick_armament()` へ渡す文明水準を
  `CivilizationLevel::NONE` にすればよい (文明水準を持たない個体と同じく全候補から選ぶ)。
  `get_civilization_preference_order()` を空にするだけでは、水準を持つ個体は未分類の品だけから選ぶようになる。

**同じ時代の品を優先する (#9876)**。「以下なら可」だけでは時代の新しい個体ほど縛りが無くなる
(工業化時代のサラリマンが鉄器時代の剣と鎧を買える) ため、`pick_armament()` は
**同じ時代 → 1 段古い時代 → … の順に、予算内で選べる品のある最初の時代**から選ぶ。
順序は `get_civilization_preference_order()` (`civilization-level-types.{h,cpp}`) が返す。

- 新しい時代の品は従来どおり選ばない。文明水準を持たない個体は従来どおり全候補から選ぶ。
- 未分類 (`NONE`) の品は、選んだ時代の品と一緒に候補へ入れる。どの時代にも予算内の品が無ければ
  未分類の品だけから選ぶ。
- 時代は**部位ごと**に決める。工業化時代の近接武器は 1 点 (価値の高い品) しか無いので、
  予算が届かなければ利き手は鉄器時代の武器になる。工業化時代以降の品を増やせば自然に同じ時代の品が選ばれる。
- **これは意図的なバランス変更**。試算 (防具 AC の合計の平均。各 3,000 試行):

  | 水準 | Lv10 | Lv20 | Lv40 | Lv65 |
  |---|---|---|---|---|
  | `IRON` | 23.9 → **43.7** | 27.3 → **45.9** | 36.2 → **53.2** | 41.2 → **59.5** |
  | `INDUSTRIAL` | 22.8 → 15.0 | 26.0 → 15.0 | 35.6 → 25.0 | 41.1 → 23.9 |
  | `STONE` | 15.5 → 15.5 | 18.5 → 18.5 | 20.5 → 20.5 | 22.5 → 22.5 |

  鉄器時代の個体は、安い石器・青銅器の品が候補の帯から外れて鉄器の鎧・兜に揃うため**強くなる**
  (選ばれる品の時代は鉄器 31〜50% → 71〜86%)。工業化時代以降は軍服・作業着等の軽い品に替わって**弱くなる**
  (工業化 5〜8% → 43〜57%)。石器時代は元から石器の品しか選べないので変わらない。
  調整は `ARMAMENT_LEVEL_PER_LEVEL` か、品の価値・AC で行う。
- 役割装備の時代合わせは「役割装備の初期武器と和風武器」節を参照。
- **一般ドロップ (`make_object`) で得た品は、その個体の文明水準より新しい時代なら装備せず所持品に入れる**
  (`give_drop_item_to_monster()`、判定は `is_civilization_usable()`)。持っていても使いこなせないという扱いで、
  品の生成自体は変えないのでドロップの中身と生成時の乱数列は従来どおり。変わるのは AC・近接ダメージに
  効くかどうかと、死体を遺さない種族が死んだときに落とす順番 (所持品は装備より先に落ちるので、床の位置と以降の乱数が変わりうる) だけ (例: 石器時代のコボルドは鉄の剣を拾っても構えない)。文明水準を持たない個体・未分類の品は従来どおり装備する。
  モンスターとして始めた場合の初期所持品も同じ経路なので、新しい時代の品は装備されずザックに入る。
- **`equip_kind` で与える品も同じ時代に揃えた** (#9876)。個体の文明水準より新しい時代の品を与えていた 12 件のうち 11 件を差し替えた:
  イーク 9 体 (石器) のダガー (鉄器) → 新設の石のナイフ (石器) /
  オーガ・メイジ 430 (石器) のローブ (青銅器) → 軟革よろい (石器、石器時代のメイジの役割装備と同じ) /
  オーガ戦士 907 (石器) の金属製スケイル・メイル (青銅器) → サイ皮よろい (石器)。
  オーガ 2 体は解説文の装いも新しい装備に合わせて書き換えた (メイジ = 黒く染めた獣皮、戦士 = サイの皮の鎧)。
  **コーウィンの銃士 1094 (鉄器) の進化する銃 (情報化時代) は意図的な例外として残す**。異世界の銃で武装した兵という
  設定そのもので、銃のベースアイテムはこれしか無い (`INSTA_ART`) ため。
  `equip_kind` は製作者の明示指定なので、生成時に時代で弾く処理は入れていない。新しく書くときは個体の文明水準以下の品を選ぶこと。

**バランス影響 (実データでの試算、「以下なら可」を入れた時点。同じ時代の優先は上記)**。武装度充填に到達する 379 種のうち、
水準を持つのは 337 種で、実際に制限が効くのは **`IRON` 230 種 + `STONE` 14 種 +
`BRONZE` 2 種 = 246 種**。`INDUSTRIAL` 以上の 91 種は「以下なら可」でほぼ全ての品を
扱えるため実質無制限、`NONE` の 42 種は従来どおり。

| 水準 | Lv2 | Lv10 | Lv20 | Lv40 | Lv65 |
|---|---|---|---|---|---|
| `IRON` (230 種) | 10.7 → **12.5** | 26.9 → 23.8 | 29.2 → 27.3 | 35.5 → **36.1** | 44.9 → 44.9 |
| `BRONZE` (2 種) | 10.7 → 12.5 | 26.9 → 19.4 | 29.2 → 22.1 | 35.5 → 23.6 | 44.9 → 33.9 |
| `STONE` (14 種) | 10.7 → 8.5 | 26.9 → 15.5 | 29.2 → 18.5 | 35.5 → 23.0 | 44.9 → 27.5 |

(数値は防具 AC の合計の平均。4,000 試行の試算)

- **`IRON` 勢の強さはほぼ不変で、代わりに品目の不整合が消える**のが本変更の主眼。
  Lv2 の胴は「ブリーフ (10G)」が予算内最高価で単独候補だったのが「道着・ローブ」に、
  頭は「アフロのカツラ」が「硬革帽子」に、Lv5 の胴は「メイド服」が
  「鋲付軟革よろい」になる。**AC は下がるどころか低レベル帯では上がる**
  (安価なネタ品が帯から消え、同額帯の実用品が選ばれるため)。
- **`STONE` / `BRONZE` の 16 種は明確な弱体化**。コボルド各種・スノットリング・
  ファルメル 11 種・盗跖とその手下が対象で、Lv60 のファルメル・ウォーモンガーなら
  鋼鉄ヘルメット・鉄鋲底の靴・金属製タワー・シールド・大鎧が、テングの面・軟革
  ブーツ・革製ラージ・シールド・サイ皮よろいに置き換わる。意図した結果だが、
  許容できない場合は当該種族の `civilization` を上げるか外すこと。
- **全 7 スロットに `STONE` の候補が存在する**ので、どの水準でも「永久に空のまま」の
  部位は生じない (胴=軟革よろい〜皮石よろい / 利き手=棍棒〜六尺棒 /
  頭=硬革帽子〜テングの面 / 逆手=革製シールド / 脚=軟革・硬革ブーツ /
  腕=革グローブ / 体の上=毛皮のクローク)。ただし低レベルでは**予算が足りず**
  空く部位がある (Lv2 の `STONE` 個体は胴が裸になる)。
- **`INDUSTRIAL` 以上でも 1 点だけ効く**: サイコフレームヘルメット (`SOLAR`,
  AC26 が 75G) とスカウター (`GALACTIC`) が `INDUSTRIAL` / `ATOMIC` /
  `INFORMATION` の個体から外れる。「安価で高性能なフレーバー品」が中レベル帯の
  AC を押し上げていた分が是正される (Lv10 / Lv20 で約 -4 AC)。

**検証**: 境界条件は `src/test/system/baseitem/test-civilization-level.cpp` で
検証している (以下判定・両 `NONE` の無制限・enum 順序・表示名)。
実機では**同一バイナリで JSON だけを差し替えた A/B** を行った。
ファルメル・ウォーモンガー (1227, Lv60, `STONE`, SOLDIER, ドロップ個数フラグなし) を
毎回新しい階へワープして 1 体ずつ召喚・撃破し、その個体の周囲 4 マスの床アイテムの
増分を数える。

| スロット | A: `civilization: "STONE"` | B: `civilization` を削除 |
|---|---|---|
| 胴 | サイ皮よろい / 硬革よろい `[STONE]` | リング・メイル / 大鎧 `[IRON]` / 鋲付硬革よろい `[BRONZE]` |
| 頭 | テングの面 `[STONE]` | 星兜 / 鋼鉄ヘルメット `[IRON]` |
| 逆手 | 革製ラージ・シールド `[STONE]` | 金属製タワー・シールド `[IRON]` / 金属製ラージ・シールド `[BRONZE]` |
| 脚 | 軟革ブーツ / 硬革ブーツ `[STONE]` | 鉄鋲底の靴 `[IRON]` |
| 腕 | 革グローブ `[STONE]` | セスタス `[BRONZE]` |
| 体の上 | 毛皮のクローク `[STONE]` | エルフのクローク `[BRONZE]` / 毛皮のクローク `[STONE]` |
| 利き手 | グレート・ハンマー / 首切りソード `[IRON]` (役割装備なので対象外) | 同じ |

- **当初は体の上に `[NONE]` のエルフのクローク (1500G) が入っていた**。未分類の品は
  どの水準の存在でも扱えるため、石器水準のファルメルが幻想のクロークを羽織っていた。
  **エルフのクロークを `BRONZE` に分類し直して解消した** (上記「装備品の文明水準」節)。
  現在は 毛皮のクローク `[STONE]` に落ち、5 体中 4 体で確認できる (残り 1 体は
  繰り越し予算が 200G に届かず体の上が空になる)。
- **未分類のクロークは 影のクローク (7500G) / 天上のクローク (2500G) /
  魔法を防ぐクローク (2500G) が残っている**。体の上はスロット表の最後で繰り越し
  予算を受けるため、**武装度 3000 以上の石器・青銅器水準の個体が現れたらこれらを
  羽織る** (試算では Lv99 相当で発生)。ただし武装度充填に到達する `STONE` /
  `BRONZE` の個体は現状 16 種すべて Lv60 以下 (最高はファルメル・ウォーモンガー
  Lv60 / 天下の大盗賊『盗跖』Lv56) で、実測・試算とも 毛皮のクローク に落ちるため
  **実データでは発生しない**。高レベルの石器水準モンスターを追加する際は、
  これら 3 点にも水準を与えるか、`pick_armament()` が水準を持つ個体に未分類の品を
  許す 2 箇所 (選んだ時代の品に加える条件と、どの時代にも品が無いときの未分類だけの
  フォールバック) を外すことを検討する。
- **検証上の注意**: 床の品が混入するので**毎回新しい階へワープすること**。
  同じ階で繰り返すと前の試行のドロップが累積し、1 体の撃破で 10 個以上の装備品が
  出ているように見える。また 全感知を撃っても床の品が完全には拾えないため、
  増分には必ずノイズ (薬・巻物・別の防具) が混ざる。**スロットごとに毎回同じ
  水準の品が出るかどうか**で判定すること。

#### ネタ装備の分類フラグ (`NASTY` / `JOKE`)

「見習戦士がブリーフを履いている」類の不整合を扱うため、**ベースアイテム側に
「まともな装具ではない」ことを示す 2 つの分類フラグ**を持たせている。どちらも
JSON の `flags` 配列に書く (`lib/edit/BaseitemDefinitions.jsonc`)。

| フラグ | 意味 | 既存の効果 |
|---|---|---|
| `NASTY` (`TR_NASTY`) | **汚物・不潔系**。糞便・便器・下着の類 | `make_object()` の **NASTY プール**を構成する (`AM_NASTY` = `DROP_NASTY` 持ちモンスターのドロップ、および 1/1000 の nasty ロールで**このフラグを持つ品だけに限定**される)。`*鑑定*` で「それは例のアレだ。」 |
| `JOKE` (`TR_JOKE`) | **ネタ・衣装系**。下着・水着・コスプレ・かぶりもの | **分類のみ。現状ゲームプレイへの効果は無い**。`*鑑定*` で「それはまともな装具ではない。」 |

- **`TR_JOKE` はプレイヤーの能力値・耐性に一切影響しない** (`player-status-flags.cpp`
  の `switch (tr_flag)` で `TR_NASTY` と同じ「0 を返す」群に置いてある)。
  **この switch には `default:` が無く全列挙しているため、`tr_type` を追加したら
  必ずここに case を足すこと** (でないと `-Werror=switch` で落ちる)。
- `tr_type` の追加は**末尾 (`TR_FLAG_MAX` の直前) に行う**。アイテムのフラグ群は
  `rd_FlagGroup()` / `wr_FlagGroup()` でバイト数前置で保存されるため、
  **セーブデータバージョンの更新は不要** (本書「セーブ/ロードの統合」節の
  「件数をファイル側に持つ読込は安全」を参照)。
- スキーマ `schema/BaseitemDefinitions.schema.json` の `flags` は
  `{"items": {"type": "string"}}` で enum を持たないため**スキーマ変更は不要**。
  未知のトークンは reader が読込時エラーで弾く (`grab_one_item_flag_or_report`)。
  **逆に言えば、トークン登録 (`baseitem-tokens-table.cpp` の `baseitem_flags`) を
  忘れたまま JSON に書くとゲームが起動しない**ので、起動すること自体が
  トークンとデータの検証になる。
- トークン表 `baseitem_flags` は**ベースアイテム・エゴ・アーティファクトの
  3 reader で共用**される (`item-flag-reader.cpp` / `ego-reader.cpp`)。
  よって `JOKE` はエゴ・アーティファクトの `flags` にも書ける
  (現状そうした使用例は無い)。
- **2 つに分けた理由**: `NASTY` は上記のとおり既に生成プールの意味を持っており、
  ここへ下着・衣装を足すと `DROP_NASTY` 持ちのドロップ内容と 1/1000 ロールの
  中身が変わってしまう。**「汚物」と「ネタ」は別の軸**として扱う。

**`JOKE` 付与済み (17 点)**

| 分類 | 品目 (id) |
|---|---|
| 下着・水着 | ブリーフ (803) / スクール水着 (701) / バニースーツ (805) / ドラゴン・ビキニ (759) / 危ない水着 (614) / 黒パンツ (838) |
| 衣装 | メイド服 (768) |
| かぶりもの・変装 | アフロのカツラ (781) / カツラ (736) / かぼちゃマスク (767) / リボン (774) / つけ猫耳 (791) / つけうさ耳 (792) / しっと団員マスク (837) / プロレスマスク (839) |
| その他 | ダンボール箱 (704) / 丸太 (688) |

**`NASTY` 付与済みの装備品 (5 点、既存のまま)**: 人間便器マスク (686) /
胸まであるゴム長 (681) / この世の終わりみたいなパンツ (682) /
伸縮性のあるボクサー型のパンツ (683) / 六尺ふんどし (702)。
(`NASTY` は全 25 点あるが、残り 20 点は糞便・薬・ブロマイド等で装備枠に入らない。)

**希少度**: `JOKE` のうち規格品の 837・838 (20) と、希少度 11 で新設した 839 を除く 14 点と、`NASTY` の装備品のうち胸まであるゴム長 (681、元から 255) を除く 4 点は、`allocations` の `rarity` を一律 +10 してある
(1 → 11。通常生成の重みは 100 → 9)。ネタ装備を足すときは 11 以上を目安にすること。

**意図的に付与しなかった品**: 巫女服 (700) / 道着 (787) / 作業着 (777) /
軍服 (788) / 軍帽 (789) / 赤いベレー帽 (830) / 学帽 (780) / シルクハット (778) /
とんがり帽子 (793) / 鉢巻 (806) / メンポ (727) / テングの面 (707) / 能面 (734) /
オーラントの公使の帽子 (709) / メンシスの檻 (696) / アロハシャツ (770) /
スカウター (785)。いずれも**正当な衣服・装具**か、**`equip_kind` でフレーバーとして
既に使用中**のもの (アロハシャツ + サングラスはヘルジャパンからの亡命者 2068、
赤いベレー帽は GOLAN のレッドベレー 1828 等)。鉄の甲羅 (814, CLOAK AC22) は
ネタではなく**価値と性能の乖離**という別問題なので対象外 (価値を 1G から同じ AC22 の
パーシャル・プレート・メイルと同じ 1200G に改めた。鉄器時代の個体が着るのは、買った武器の値段により概ね Lv45〜60 以上になる)。

#### 希少度による品揃え (`calc_armament_stock_percent`)

**武装度充填の候補は、品ごとに 100 / 希少度 [%] の確率でしか並ばない** (通常のアイテム生成の重みと同じ値。
生成階層が複数あれば最も低い希少度を使う)。ネタ装備を個別に弾くのではなく、床に出にくい品はモンスターも持ちにくいという扱い。
ネタ装備 (希少度 11) は 9% なので、モンスターに持たせたくない品は `allocations` の `rarity` を上げればよい。

- 並ぶかどうかは、価値の基準 (予算内で最も高価な品) を求めるより前に決める。後で弾くと、候補が 1 品だけの価格帯で
  希少度に関わらずその品が選ばれる (以前は Lv2 の胴が 100% ブリーフだった)。
- **使う時代は品揃えを見ずに決める**。その時代の品が 1 つも並ばなければ、その部位は空のままで、予算は次の部位へ回る。
  古い時代へ下げると、鉄の甲羅 (AC22、希少度 1。当時は 1G) が工業化時代以降の全員に行き渡り AC が約 20 上がるため。
  結果として、工業化時代以降の個体は体の上 (その時代の品がダンボール箱だけ) が約 9 割、石器時代の個体は体の上 (毛皮のクロークだけ) が約半分空く。
- 試算 (各 3,000 試行): 工業化時代の個体が着るネタ装備は 1 体あたり 1.8〜3.0 点 → 0.2〜0.4 点。防具 AC の合計は多くの帯で ±4 以内
  (工業化 Lv20 は 15 → 23、文明水準なしの Lv65 は 45 → 39)。
- `equip_kind` / `equip_tval`・役割装備・一般ドロップには効かない (前の 2 つは品を名指ししており、一般ドロップは元から希少度で抽選する)。

#### 上質・高級品になる確率 (`calc_armament_quality_percents`)

**役割装備 (初期武器・弓・軽装・道着) と武装度充填の品は、武装度に応じた確率で上質・高級品になる** (`enchant_armament()`)。

| 種族レベル (既定の武装度) | 0 | 10 | 20 | 40 | 65 | 99 |
|---|---|---|---|---|---|---|
| 上質以上 [%] | 5 | 10 | 15 | 25 | 37 | 54 |
| うち高級品 (全体に対する割合) [%] | 0.2 | 0.6 | 1.5 | 4 | 9 | 19 |

- 上質以上の確率は `5 + 武装度 / 100` (上限 75)。そのうち 2/3 掛けの確率で高級品 (エゴ) になる (通常のアイテム生成と同じ比率)。
- 修正値の大きさとエゴの中身は通常のアイテム生成と同じ (`EnchanterFactory`)。強さの基準階は武装度 / 50 (= 既定では種族レベル)。
- 呪いの品にはならず、規格品 (`STANDARDIZED`) は強化しない。ランダムアーティファクトになったらエゴになるまでやり直す。
- 予算から引くのは素の品の価値だけ (強化された分は引かない)。
- `equip_kind` / `equip_tval` と一般ドロップには効かない (従来どおり `grade` / `apply_magic` と階層で決まる)。
- **意図的なバランス変更 (敵の強化)**。防具の修正値は AC、武器の修正値・スレイ・切れ味等は打撃に反映される。死体から得られる品も良くなる。

#### 固定アイテム指定: 生成時装備 (`equip_*`) と死亡時ドロップ (`drop_*`)

モンスター種族ごとの固定アイテムは **「いつ存在し始めるか」で 2 系統**に分かれ、
**それぞれ「ベースアイテムID指定 (`*_kind`)」「アイテム種別指定 (`*_tval`)」**の
2 通りで書ける。計 4 キーで、必須項目 (`id`/`tval` / `probability` /
`grade` / `dice`) の書式は 4 者とも完全に同一。任意の `kill_interval` のみ
`drop_*` 専用 (後述)。

| JSON キー | 対象の指定 | 意味 |
|---|---|---|
| `equip_kind` | ベースアイテムID | **生成時**に持たせて装備させる。撃破すれば所持品ごと床へ落ちる |
| `equip_tval` | アイテム種別 | 同上。品は指定種別の中から無作為に選ばれる |
| `drop_kind` | ベースアイテムID | **死亡時に初めて生成**される。生存中は所持していない |
| `drop_tval` | アイテム種別 | 同上。品は指定種別の中から無作為に選ばれる |

```jsonc
"equip_kind": [
  { "id": 94, "probability": "1_IN_1", "grade": 0, "dice": "1d1" },
],
"equip_tval": [
  { "tval": 23, "probability": "1_IN_2", "grade": 1, "dice": "1d1" },
],
"drop_kind": [
  { "id": 750, "probability": "1_IN_1", "grade": 0, "dice": "1d5" },
],
"drop_tval": [
  { "tval": 75, "probability": "1_IN_1", "grade": 0, "dice": "2d2" },
],
```

**確定「N 体に 1 体」指定 (`kill_interval`, `drop_*` 専用)**: 確率抽選ではなく
**種族の累計撃破数が N の倍数のときだけ確実に落とす**場合に使う。

```jsonc
"drop_kind": [
  { "id": 620, "probability": "1_IN_1", "grade": 0, "dice": "1d1", "kill_interval": 5 },
],
```

- 参照するのは `monrace.r_akills` (種族の累計撃破数)。これは
  `MonsterDamageProcessor::increase_kill_numbers()` で `monster_death()` より**先に**
  加算されるため、N 体目の撃破時に `r_akills == N` となり正しく発火する。
- **`probability` とは AND**。上例の `1_IN_1` + `kill_interval: 5` が「5 体に 1 体、
  もれなく」。`1_IN_2` + `kill_interval: 5` なら「5 体目のうち半分」になる。
- 省略時は 1 (毎回判定) で従来と完全に同じ。範囲は 1〜1000。
- **`equip_*` には指定できない**。累計撃破数は生成時に意味を持たないためで、
  指定すると**読込時エラー**になる (「モンスター生成時装備情報読み込み失敗」)。
- 思い出表示は「倒すと、**5 体目ごとに**おもちゃのカンヅメを 1d1 個落とす。」の形。
  `kill_interval` 指定かつ確率 1/1 のときだけ「確率1/1で」を省くため、
  **`kill_interval` 無しの既存エントリの表示は一切変わらない**。

**深度加重抽選 (`use_allocation_table`, `*_tval` 専用)**: 既定の一様抽選ではなく
**通常のアイテム生成 (`make_object`) と同じ深度・レアリティ加重**で品目を選ぶ。

```jsonc
"drop_tval": [
  { "tval": 30, "probability": "1_IN_1", "grade": 0, "dice": "1d1", "use_allocation_table": true },
],
```

- 実体は `floor.select_baseitem_id(floor.object_level, 0)` を tval 制約付きで呼ぶだけ。
  **生成階を超える深度の品は選ばれない**ため、浅い階で高級品が出ない。
- **候補が 1 つも無い階では何も生成しない** (`resolve_fixed_item_bi_id()` が 0 を返し、
  呼出側がスキップする)。`make_object()` が `tl::nullopt` を返すのと同じ振舞い。
- 省略時は false (一様抽選) で従来と完全に同じ。
- **`*_kind` には指定できない**。品目を名指しする指定では意味を持たないためで、
  指定すると**読込時エラー**になる。
- 同じ tval でも `grade` の魔法適用は従来どおり `apply_drop_kind_magic()` が行う。
  変わるのは**ベースアイテムの選び方だけ**。

**択一指定 (`exclusive_group`, 4 キー共通)**: 複数の候補から**どれか 1 つだけ**を
出す場合に使う。既定では各エントリの確率は独立に抽選されるため、
`1_IN_2` を 2 つ並べても「両方出る 25% / どちらも出ない 25%」になってしまう。

```jsonc
"drop_kind": [
  { "id": 30, "probability": "1_IN_2", "grade": 0, "dice": "1d1", "exclusive_group": 1 },
  { "id": 47, "probability": "1_IN_1", "grade": 0, "dice": "1d1", "exclusive_group": 1 },
],
```

- 同じ番号を持つエントリは**リスト順に確率抽選し、最初に当たった 1 つだけ**を採用して
  同グループの以降のエントリはスキップする (**先勝ちカスケード**)。上例は
  「1/2 で折れたダガー、外れたら必ず折れた剣」= `randint1(2)` の 50/50 と等価。
- 3 択以上も同様に書ける (`1_IN_3` → `1_IN_2` → `1_IN_1` で均等 3 択)。
  末尾を `1_IN_1` にしなければ「どれも出ない」確率が残る。
- グループは**1 つのリストの中で閉じる**。`drop_kind` と `drop_tval` に同じ番号を
  書いても別グループとして扱われる。
- **同じ番号のエントリは連続して並べること**。実行時は離れていても択一として扱うが、
  思い出表示は直前のエントリと同じ番号のときだけ「さもなくば」で繋ぐため、
  飛び飛びに書くと表示と実挙動が食い違う。**非連続の再利用は読込時エラー**
  (`validate_exclusive_groups()`)。間に別のエントリを挟みたくなったら、
  そのエントリを択一の前後どちらかへ動かす。
- 省略時は 0 (グループ無し = 従来どおり独立抽選)。指定可能な範囲は 1〜100。
- `kill_interval` とは AND。`kill_interval` で弾かれたエントリはグループを消費しない。
- 思い出表示は「確率1/2で折れたダガーを1個、**さもなくば**折れた剣を1個落とす。」の形
  (グループ末尾の確率 1/1 は表記を省く)。

**魔法的強化の抑止 (`apply_magic`, 4 キー共通)**: `false` にすると `grade` を無視し、
`ItemMagicApplier` を**一切呼ばずベースアイテムのまま**生成する。

```jsonc
"drop_kind": [
  { "id": 30, "probability": "1_IN_1", "grade": 0, "dice": "1d1", "apply_magic": false },
],
```

- **`grade: 0` は「魔法無し」ではない**。`grade 0` は `ItemMagicApplier(..., dun_level,
  AM_NO_FIXED_ART)` を呼ぶので、`chance_good = dun_level + 10` [%] で power ±1、
  さらにその 2/3 の確率で power ±2 になり、**エゴ化・呪い・ダイス増加が起こる**。
  power 2 では 1/40 でランダムアーティファクト化まで起こりうる。
  「素のアイテムを落とす」ハードコーディングを忠実に移行するには `apply_magic: false`
  が要る。
- 省略時は true (従来どおり `grade` に応じた強化) で既存エントリの挙動は不変。
- `grade` は必須項目のままなので、`apply_magic: false` のときは値が無視される
  (慣例として `0` を書く)。

**種別内の絞り込み (`sval_min`, `*_tval` 専用)**: 当該種別のうち
`sval >= sval_min` の品だけを候補にする。

```jsonc
"drop_tval": [
  { "tval": 23, "probability": "1_IN_1", "grade": 0, "dice": "1d1",
    "use_allocation_table": true, "sval_min": 3 },
],
```

- 「折れていない剣」(`kind_is_sword` の `sval > 2`) のように、種別の中の一部を
  除きたいハードコーディングを忠実に移行するための指定。SWORD の sval は
  1 = 折れたダガー / 2 = 折れた剣 / 4 以降が実用品なので `sval_min: 3` で一致する。
- `use_allocation_table` の有無どちらでも効く。深度加重抽選では制約関数に、
  一様抽選では候補列挙時に `sval >= sval_min` を課す。
- 省略時は 0 (下限なし) で従来と完全に同じ。**下限なしの既存エントリは
  `lookup_baseitem_id()` の従来経路をそのまま通る**ため挙動は不変。
- 候補が 1 つも無くなる指定は**読込時エラー**になる (`has_any_baseitem_of_kind()`
  が sval_min 込みで検査する)。
- **`*_kind` には指定できない**。品目を名指しする指定では意味を持たないため、
  指定すると読込時エラーになる。

**分類指定 (`category`, `*_tval` 専用)**: tval 単体ではなくベースアイテムの分類で
候補を絞る。魔法書のように複数 tval に跨る指定に使う。

```jsonc
"drop_tval": [
  { "category": "SPELL_BOOK", "probability": "1_IN_1", "grade": 0, "dice": "1d1" },
],
```

- 指定できるのは `SPELL_BOOK` (`BaseitemKey::is_spell_book`) と
  `HIGH_LEVEL_BOOK` (`BaseitemKey::is_high_level_book`)。それぞれ旧
  `kind_is_book` / `kind_is_good_book` と同じ判定。**`HIGH_LEVEL_BOOK` は
  sval >= 2 かつ ARCANE_BOOK を除く**点に注意。
- **`category` 指定時は必ず深度加重抽選**になる (`make_object` と同じ経路)。
  `tval` は省略でき、書いても無視される。`use_allocation_table` の指定も不要。
- トークンは `monrace_drop_category` (`monrace-tokens-table.cpp`)。
- **移行済み**: ラアルの破壊集大成 (557)。旧実装の
  「10 階未満は無し / 50 階以上は 1/5 で高位書 / それ以外は通常書」を
  `min_dun_level` + `exclusive_group` の 2 エントリで表現している。

**固定アーティファクト化の許可 (`allows_fixed_artifact`, 4 キー共通)**:
`true` で `AM_NO_FIXED_ART` を外し、通常のアイテム生成と同じく固定
アーティファクト化を試みる。

```jsonc
"drop_tval": [
  { "tval": 40, "probability": "1_IN_1", "grade": 0, "dice": "1d1",
    "use_allocation_table": true, "allows_fixed_artifact": true },
],
```

- **`make_object()` からの移行では原則必要**。`make_object(killer, mo_mode, restrict)`
  は `ItemMagicApplier` に **`AM_NO_FIXED_ART` を渡さない**ので、power 2 になれば
  `calculate_rolls()` が 1 を返し `try_become_artifact()` で固定アーティファクトに
  なりうる。対して `grade` 0〜2 は `AM_NO_FIXED_ART` 付きなので `rolls = 0` に
  固定され、**固定アーティファクトが一切出なくなる**。
- 省略時は false (従来どおり固定アーティファクト化しない) で既存エントリの挙動は不変。
- `grade: 3` は元から `AM_NO_FIXED_ART` を付けないため本キーの影響を受けない。
  `apply_magic: false` のときも無意味 (強化自体を行わないため)。

**固定アーティファクト指定 (`fixed_artifact`, `*_kind` 専用)**: エントリが発火したとき、
指定した固定アーティファクト (`ArtifactDefinitions.jsonc` の `id`) が未生成なら
**必ずそれを生成する**。`allows_fixed_artifact` が「確率的に化けうる」指定なのに対し、
こちらは「この品はこの固定アーティファクトである」という名指し。

```jsonc
"equip_kind": [
  { "id": 108, "probability": "1_IN_1", "grade": 0, "dice": "1d1", "fixed_artifact": 23 },
],
```

- 生成はアーティファクトのベースアイテム (`ArtifactType::bi_key`) で行い、
  `make_named_art_item()` (`src/artifact/fixed-art-generator.cpp`) が床に置かずに作る。
  作った時点で生成済み (`ArtifactRecords::set_generated`) にする。
  `grade` / `apply_magic` は無視する。
- **既に生成済みなら `id` のベースアイテムを従来どおり生成する** (個数ダイスで 2 個目
  以降になった分も同じ)。`id` はアーティファクトのベースアイテムに揃えておくこと。
  この代わりの品には `grade` / `apply_magic` が効く (`grade: 0` でも階層に応じて修正値・エゴ・呪いが付きうる)。
  ただし**固定アーティファクト専用のベースアイテム (`INSTA_ART`) なら代わりを作らない** (素の品が存在しないため)。
- **装備した固定アーティファクトの価値は武装度予算から引かない** (`calc_equipped_armament_cost()`)。
  ベースアイテムが高価な品 (トゥルカスの指輪 150000G 等) で予算が尽き、鎧や盾が無くなるのを防ぐ。
- `equip_*` なら敵としての生成とモンスタープレイの開始 (#9716) の双方で効く。
  `drop_*` でも書けるが、死亡時に落とす固定アーティファクトは従来の `artifacts` で書ける。
- 未知のアーティファクト ID・`*_tval` への指定は読込時エラー。
- 「既知の伝説のアイテム」の一覧 (`do_cmd_knowledge_artifacts()`) は、床の品と同じく**モンスター・死体が持つ未鑑定の品も伏せる**。
  伏せないと、一覧からその階に持ち主が居ることが分かってしまう。
- **適用済み**: 名前か解説文が持ち主を名指ししている品を、その持ち主に持たせてある (37 体 42 点)。

  | id | 種族 | 固定アーティファクト |
  |---|---|---|
  | 138 | 無法者『ロビン・フッド』 | 森の狩人ロビンフッドのショート・ボウ (221) |
  | 383 | アルベリヒの息子『ハーゲン』 | ハーゲンのスピア (99) |
  | 505 | 『石川五右衛門』 | 『斬鉄剣』 カタナ (150) |
  | 670 | 『影のジャック』 | 影のジャックのクローク (43) |
  | 762 | 青き衣の『フンディン』 | 青き衣のフンディンの鎖つき鉄球 (214) |
  | 771 | 万色の『サルマン』 | 万色のサルマンの魔術師の杖 (279) |
  | 772 | 灰色の『ガンダルフ』 | 『グラムドリング』 ブロード・ソード (73) / 賢者ガンダルフの魔術師の杖 (120) / インカヌスのローブ (131) |
  | 773 | アンバーの狂気の夢想家『ブランド』 | 『ワーウィンドル』 ロング・ソード (84) / 狂気の夢想家ブランドのライト・クロスボウ (126) |
  | 791 | 女魔術師『フィオナ』 | 女魔術師フィオナのダガー (70) |
  | 794 | アーデンの森の主『ジュリアン』 | アーデンの森の主ジュリアンの金属製スケイル・メイル (23) |
  | 799 | 陰謀家『ケイン』 | 陰謀家ケインのダガー (65) |
  | 820 | アヴァロンの主『コーウィン』 | アヴァロンの主コーウィンのガントレット (55) / 『グレイスワンダー』 サーベル (72) |
  | 839 | 白炎のバルログ『ルンゴルシン』 | 『カルリス』 バスタード・ソード (71) |
  | 856 | バルログの長『ゴスモグ』 | バルログの長ゴスモグのムチ (212) |
  | 858 | メルドールの神王『アンナタール』 | 神王アンナタールの御目 目を象った装飾品 (270) |
  | 872 | 『八岐大蛇』 | 『草薙之剣』 カタナ (128) |
  | 873 | せっかくだから『コンバット越前』 | 『クリムゾン』 進化する銃 (16) |
  | 878 | 『ディオ・ブランドー』 | 『石仮面』 鉄ヘルメット (146) |
  | 974 | 黒衣の騎士『アシュラム』 | 『ソウルクラッシュ』 カオス・ブレード (154) |
  | 979 | 大江山の鬼の王『酒呑童子』 | 酒呑童子の鉄棒 (194) |
  | 1004 | 異世界からの勇者『ピップ』 | 『エクスカリバー・ジュニア』 スモール・ソード (179) |
  | 1096 | 濃尾無双『岩本虎眼』 | 『虎殺七丁念仏』 カタナ (248) |
  | 1358 | 盗賊『鼠小僧』 | 鼠小僧の黒装束 (272) |
  | 1375 | 迫真空手の達人『AKYS』 | 迫真空手免許皆伝の道着 (288) |
  | 1398 | スーパーモンキー『孫悟空』 | 『如意金葹棒重一万三千五百斤』 鉄棒 (157) |
  | 1538 | 『ヨロシク仮面』 | ヨロシク仮面のブリーフ (289) |
  | 1546 | アベックの禍『しっとマスク』 | アベックの禍しっとマスク (296、ベースはプロレスマスク 839。`FULL_NAME` なのでこの名前だけが出る) |
  | 1606 | 処刑者『スモウ』 | 処刑者スモウのグレート・ハンマー (273) |
  | 1705 | 黄金の鉄の塊で出来たナイト『ブロントさん』 | 『グラットンソード』 バスタード・ソード (281) |
  | 1711 | 勇猛なる『トゥルカス』 | 勇猛なるトゥルカスの指輪 (9) |
  | 1811 | 憤怒の上級王『フェアノール』 | フェアノール王の硬革ブーツ (60) |
  | 1825 | 聡明の上級王『フィンゴルフィン』 | 上級王フィンゴルフィンのセスタス (59) / 『リンギル』 ロング・ソード (82) |
  | 1935 | 更生せる『セオデン』 | 更生せるセオデン王のビークド・アックス (93) |
  | 1946 | 森エルフの王『スランドゥイル』 | スランドゥイル王の硬革帽子 (36) |
  | 1958 | 『魔神龍之介』 | 『村正』 カタナ (144) |
  | 1996 | 金髪の『ケレゴルム』 | 金髪のケレゴルムの革製ラージ・シールド (31) |
  | 2288 | 王妃『べルシエル』 | ベルシエル王妃の鉄冠 (35) |

  - 火の巨人『スルト』(837) の『神々の黄昏』(78) は打撃 -60 / AC -50 の呪いの剣で、装備させるとスルト自身が弱くなるため、
    `artifacts` (確率 100) の死亡時ドロップにしてある。
  - 『八岐大蛇』(872) は手が無いので『草薙之剣』は所持品に入るだけで、打撃には乗らない (尾から剣が出る逸話どおり)。
  - 武器を振るう個体は武器のダイスと修正値が打撃に乗るため、**近接が明確に強くなる** (石川五右衛門の『斬鉄剣』は 1 打撃 +46 前後で 4 回攻撃等)。
  - 持ち主がはっきりしないものは対象外: 真世界アンバーの宝冠・審判の宝石 (王位を争った品)、《一つの指輪》、『ストームブリンガー』
    (剣そのものがモンスター)、農夫マゴットの鎌 (農場に置き忘れた品)、『チェンソー』等。
- **モンスター・死体の所持品も床の品と同じ規則で扱う** (`for_each_item_held_by_monsters()`、
  `src/floor/floor-util.cpp`)。`equip_*` / `TAKE_ITEM` 等で持っている固定アーティファクトについて:

  | 時点 | 床の品 | モンスター・死体の所持品 |
  |---|---|---|
  | フロアの保存 (`exe_leave_floor()`) | 落とした時点で `drop_near()` が所在フロアを記録 | 保存直前に所在フロア (`set_floor_id`) を記録 |
  | フロアの破棄 | `wipe_o_list()` | `wipe_monsters_list()` |
  | 破棄時の差し戻し | 保存モード (または生成中) なら未鑑定のものを未生成に戻す | 同じ条件で同じ |
  | 保存フロアの読込 (`new_floor_allocation()`) | 所在がこの階なら生成済みに戻し、違えば消す | 同じ (違えば所持品から消す) |

  よって保存モードでは、所持者ごとフロアを離れれば (倒さなくても) その固定アーティファクトは
  再び生成されうる。離れている間に別の場所で生成し直されて所在が書き換わっていれば、戻ったときに
  旧所持者の分が消えるので重複しない。**所在を書き換えるため、通常の生成 (`ItemMagicApplier`) と
  `fixed_artifact` 指定の生成は `ArtifactRecords::mark_newly_generated()` で生成済みにし、旧い所在を消す**
  (床に置けば `drop_near()` が、フロアを保存すれば `exe_leave_floor()` が新しい所在を記録する)。
  これが無いと、作り直した品を床に置かず装備したまま離れた場合に旧い所在が残り、旧所持者の分も復元されてしまう。
  **1 体だけ消える場合 (`delete_monster_idx()`。テレポート・レベル、逃走、捕獲、抹殺、モンスター同士の
  戦闘での死等) も、同じ条件で差し戻す** (`release_held_fixed_artifacts()`)。倒したときの所持品は
  `monster_death()` が死体か床へ移してモンスター側から消すので対象にならない。拡張スロットの品は死体に残らず
  失われるので、死亡時にも差し戻す。**所持品ごと別の場所へ移してからモンスターを消す処理 (ペットの階移動・変身等) では
  `MonsterBelongings::KEPT` を渡すこと** (渡さないと、まだ存在する品が未生成に戻り重複する)。

**浅階ガード (`min_dun_level`, 4 キー共通)**: 生成階 (`dun_level`) がこの値未満なら
発火しない。

```jsonc
"drop_tval": [
  { "tval": 30, "probability": "1_IN_1", "grade": 0, "dice": "1d1",
    "use_allocation_table": true, "min_dun_level": 20 },
],
```

- 旧 `on_dead_mimics()` が持っていた `if (dun_level <= N) return;` (「浅い階では
  落とさない」) を忠実に移行するための指定。`dun_level <= 19` なら
  `min_dun_level: 20` と書く。
- 省略時は 0 (制限なし) で従来と完全に同じ。範囲は 0〜128。
- `kill_interval` と同様、これで弾かれたエントリは `exclusive_group` を消費しない
  (発火資格が無いだけで、抽選自体を行わないため)。
- `equip_*` にも指定できる。この場合はモンスター生成時の階層で判定される。

**生成基準階について (`object_level` と `dun_level`)**: `make_object()` は
`floor.object_level`、`apply_drop_kind_magic()` は `floor.dun_level` を渡すが、
**死亡時ドロップの時点では両者は一致する**。`process_dungeon()` が毎回
`base_level = dun_level` → `object_level = base_level` と設定しており、
`object_level` が上振れするのはフロア生成中の金庫部屋・vault と箱の開封時
(`chest.cpp`) だけで、いずれも `switch_special_death()` が走る文脈ではない。
よって `make_object()` からの移行で生成基準階の差は生じない。

**この 2 系統の区別は意味論上重要**:

- `equip_*` = 「その個体が身に着けている / 持っている」。生成時に materialize され、
  装備できるスロットが空いていれば装備、体構造的に無理なら所持品に入る。
  **装備すれば AC (`CreatureEntity::get_ac()`) と近接ダメージ
  (`calc_weapon_melee_damage`) に反映される**。
- `drop_*` = 「倒して初めて得られる」。**生存中は存在しない**ので戦闘力に影響しない。
  ボトルのノームのように「自身が薬瓶の身体だが自分では使えない」もの、死体から
  剥いで得られる素材などがこちら。

**非装備品を `equip_*` に入れた場合**: `wield_slot()` が FOOD / POTION 等を
`default: return -1` で弾くため自動装備は起きず、`acquire_item()` が
`store_item()` へフォールして**所持品欄 (パック) に入る**。死亡時は
`drop_all_inventory()` がパック・装備スロットの両方を走査するので床へ落ちる。
**ただし落下条件が違う**: 下記「ドロップ条件ガード」を参照。

#### ドロップ条件ガード (`drop_item` と `drop_chosen_item`)

固定アイテムが実際に床へ出る条件は 2 系統で異なり、`drop_*` の方が**厳しい**。

| 系統 | ガード | 落ちない状況 |
|---|---|---|
| `equip_*` (所持品経由、`drop_all_inventory()`) | `monster_death()` の `if (drop_item)` | 量子消失 / モンスター同士の近接戦 / ペットの効果死 |
| `drop_*` (`drop_fixed_items_on_death()`) | `md_ptr->drop_chosen_item` | 上記に加えて**クローン体・カメレオン・闘技場・モンスター闘技場・ペット討伐** |

- `drop_chosen_item` は `MonsterDeath` のコンストラクタで
  `drop_item && !cloned && !is_chameleon && !inside_arena && !is_phase_out && !is_pet`
  として算出される (`monster-death-util.cpp`)。`drop_item` を第 1 項に含むので
  `equip_*` 側の条件を**完全に包含**する。
- **`drop_*` に `drop_chosen_item` を課すのが正しい**理由: 4 キーへ移行する前の
  個別ハードコーディング (`on_dead_can_angel()` / `on_dead_bottle_gnome()` /
  `drop_specific_item_on_dead()` 等) は**すべて冒頭に
  `if (!md_ptr->drop_chosen_item) return;` を持っていた**。固定アーティファクト
  (`drop_artifacts()`) も同じガードを使う。当初 `drop_fixed_items_on_death()` は
  これを持たずクローン量産・闘技場量産が可能だったため、後から追加して
  **移行前の挙動を正確に復元**した。
- 一方 `equip_*` は「その個体の所持品」なので、他の所持品と同じ `drop_item` 条件で
  落ちるのが正しい。クローン体でも装備は落ちる (一般ドロップ品と同じ扱い)。
  **この非対称は意図的**。
- **`kill_interval` との相互作用**: `r_akills` は `increase_kill_numbers()` で
  クローン体・闘技場・ペット討伐でも無条件に加算されるため、ガードで弾かれた
  撃破も撃破数を消費する。つまり「5 体目ごとにもれなく」は**正規の撃破 5 体**では
  なく**通算 5 体目が正規の撃破だったとき**に発火する。これは旧
  `on_dead_can_angel()` (`drop_chosen_item` ガード + `r_akills % 5`) と
  **まったく同じ挙動**なので、移行による差ではない。

実装:

- 生成時装備は `equip_monster_fixed_items()`
  (`src/monster-floor/monster-drop-generator.cpp`) が `equip_kinds` / `equip_tvals` を
  走査して `acquire_item()` する。**呼出順は「生成時装備 → 役割装備 → 武装度充填」**で、
  種族固有の「らしさ」が最優先でスロットを確保し、装備した分の価値は武装度予算から
  差し引かれる。
- 死亡時ドロップは `drop_fixed_items_on_death()`
  (`src/monster-floor/special-death-switcher.cpp`) が `drop_kinds` / `drop_tvals` を
  走査して `drop_near()` する。`equip_*` は所持品として既に存在し
  `drop_all_inventory()` で落ちるため、この経路では**扱わない** (二重取りしない)。
- 等級 (grade) の魔法適用は両経路で `apply_drop_kind_magic()` を共用し、品質が
  変わらないようにしてある。
- `*_tval` から実際のベースアイテムを決めるのは
  `resolve_fixed_item_bi_id(entry, is_itemkind)`。**`BaseitemKey(tval)` (sval 省略)**
  で `lookup_baseitem_id()` の無作為抽選経路に入る。
  **`BaseitemKey(tval, 0)` と書いてはいけない**: これは「sval 0 のベースアイテム」の
  完全一致検索になり、SWORD 等 sval 0 が存在しない種別で例外を投げてゲームが落ちる
  (旧 `on_dead_drop_tval_item` がこの誤りを抱えていた)。
- **候補となるベースアイテムが 1 つも無い種別 (NONE / GOLD 等) は読込時にエラーで
  弾く** (`has_any_baseitem_of_kind()`)。データ不備を実行時の異常終了ではなく
  起動時のエラーにする。

**`*_tval` のバランス上の注意**: 抽選は当該種別の**全 sval から一様**で、モンスターの
レベルも武装度も考慮しない。`"tval": 23` (刀剣) と書くと Lv12 の個体が
エスパドン (2d9) を装備することもある。格を揃えたい場合は `*_kind` で個別指定するか、
将来的に武装度予算で絞る仕組み (`pick_armament()` の流用) を入れること。

思い出表示は 4 リストとも `display_drop_entries()` テンプレートで共通化し、
導入句と結びだけを変えている (`equip_*` = 「〜を装備している。」/ `drop_*` =
「倒すと、〜落とす。」)。`*_tval` は個別のアイテム名ではなく**種別名**で表示する
(名称はアイテム生成ウィザードの `tval_desc_list` を共用。表に無い
NONE / GOLD / BOTTLE / NO_AMMO は総称「アイテム」へフォールバック)。

**実データの移行**: 旧仕様では `drop_kind` のうち装備品を `is_wearable_drop_kind()`
(ベースアイテムの tval で判定) で自動的に生成時装備に回していた。本整理で
**意味をキー名で明示**する方針にしたため、この暗黙の振り分けは廃止し、
当時装備されていた 28 エントリ (25 体) を `equip_kind` へ移した
(例: ボウガンのガキ → 硬革帽子 + ライト・クロスボウ、汚いイタズラ小僧 → 汚れたボロ服)。
装備品でない 63 エントリは `drop_kind` に残る。合計 91 エントリは不変で、
**挙動も移行前と同一**。拳王親衛隊『ザルカ』/『カシム』のように装備品と非装備品を
併せ持つ個体は 2 キーに分割された (首切りソード = `equip_kind`、「あべし」「ひでぶ」
= `drop_kind`)。

**制服・組織装備の付与 (アライアンス単位のフレーバー装備)**: 特定の勢力に属する
モンスター群へ「その組織の制服」を `equip_kind` で一括付与していく方針。
第 1 弾としてアライアンス `GOLAN` の全 5 種
(総帥『カーネル』1607 / 軍曹『マッド』1608 / GOLAN兵 1687 / GOLAN将校 1692 /
レッドベレー 1828) に **軍服 (id 788, tval 36 SOFT_ARMOR, AC6)** と
**軍帽 (id 789, tval 32 HELM, AC3)** を `1_IN_1` / grade 0 / `1d1` /
`apply_magic: false` で付与した。5 種とも `body_structure` が `HUMANOID` なので
`wield_slot()` はそれぞれ `INVEN_BODY` / `INVEN_HEAD` を返し、**確実に胴と頭へ
装備される**。

- **付与対象の見つけ方**: `lib/edit/MonraceDefinitions.jsonc` の
  `"alliance": "<名前>",` で grep する。`src/alliance/alliance-<名前>.cpp` の
  `MonraceId` 参照と件数が一致するか突き合わせると漏れが無い。
- **武装度予算との関係に注意**: 固定装備は武装度充填 (`equip_monster_by_armament_budget`)
  より**先**に走ってスロットを確保し、その価値が予算から差し引かれる。軍服は
  価値 3G と安いので、**胴スロットを安価な制服が占有し、本来そこへ充てられた
  予算 (Lv16 の GOLAN兵 なら約 114G) が他スロットへ繰り越される**。防具 AC の
  総和はやや下がる代わりに頭・脚・腕が上等になる、というトレードオフになる。
  これは「種族固有のらしさを最優先」という設計どおりの挙動。
- **支給品には `"apply_magic": false` を付ける**。`grade: 0` は素の品ではなく
  `dun_level + 10` [%] でエゴ化・呪い・修正値の増減が起こるため、指定前の実機検証では
  `軍服 [6] {呪われている}` や `{高級品}` が出ていた。制服は組織の支給品であって
  戦利品ではないので、`apply_magic: false` で素の `軍服 [6]` / `軍帽 [3]` に固定する
  (既存 `equip_kind` 28 エントリは既定の強化ありのまま。制服系のみこの扱い)。
- **種族名と食い違う場合はベースアイテムを新設して差し替える**。「GOLANのレッドベレー」
  (1828) だけは軍帽ではなく **赤いベレー帽 (id 830, tval 32 HELM, sval 28, AC3)** を
  被る。これは本件のために `lib/edit/BaseitemDefinitions.jsonc` へ新規追加した頭部
  装備で、既存の頭部装備と同じ書式 (level 25 / weight 10 / cost 30 / base_ac 3 /
  allocations depth 25 rarity 2) で末尾に追記してある。
- **ベースアイテムの新設は末尾追記なら後方互換**。savefile は
  `ItemLoaderBase::load_item()` が鑑定情報の件数をファイルから読み、
  `i < baseitem_records.size()` を超える分は dummy へ捨てるため、**件数が増えても
  旧セーブはそのまま読める** (新規アイテムが未鑑定状態で始まるだけ)。
  セーブデータバージョンの更新は不要。
- **sval の enum 登録は C++ から名前で参照する場合のみ**。`sv-protector-types.h` の
  `sv_helm_type` には軍帽 (23) すら載っておらず、コードが個別に判定しないアイテムは
  登録不要。
- **第 2 弾: アライアンス `FRIEZA-CLAN` の全 3 種**
  (下級惑星戦士 1551 / 惑星戦士『ラディッツ』1653 / サイヤ人『ナッパ』1022) に
  **惑星戦士用戦闘ジャケット (id 771, tval 36 SOFT_ARMOR, sval 22, AC15, 3200G)** を
  `1_IN_1` / grade 0 / `1d1` / `apply_magic: false` で付与した。3 種とも
  `body_structure` は `HUMANOID` なので `wield_slot()` が `INVEN_BODY` を返し確実に
  装備される。
  - **ベースアイテムは新設不要だった**。id 771 は既に存在し、`"alliance": "FRIEZA-CLAN"`
    と `STANDARDIZED` フラグ・flavor「フリーザ軍が制式装備している超質ラバー製の鎧だ。」
    を持ちながら、**どのモンスターからも参照されていなかった**。新規データを足す前に
    まず既存ベースアイテムを名前で検索すること。
  - **`STANDARDIZED` (`TR_STANDARDIZED`) は `apply_magic: false` と実質同義**。
    `ItemMagicApplier::execute()` は `try_make_artifact()` の直後にこのフラグで
    early return するため、エゴ・呪い・修正値が一切付かない。本件では house rule に
    合わせて `apply_magic: false` も明示したが動作上は冗長 (実測でも素の
    `惑星戦士用戦闘ジャケット [15]` が出る)。
  - **武装度予算を食い潰す点が GOLAN (軍服 3G) と対照的**。ジャケットは 3200G で
    3 種の予算 (`level * 50` = 700 / 1200 / 2500) を全て上回るため、
    `equip_monster_by_armament_budget()` が `budget <= 0` で即 return し
    **胴以外の充填装備 (頭・逆手・脚・腕・体の上) が無くなる**。
  - **役割装備は予算外なので残る**。`equip_armed_monster_initial_weapon()` は
    武装度予算を参照しないため、`WARRIOR` を持つ 1551 / 1653 は近接武器を保持する。
    役割フラグを持たない 1022 (ナッパ) はジャケットのみの素手になる。3 種とも
    `blows` に強力な PUNCH / KICK を持つ素手戦闘型なので、**原作どおりの
    「戦闘ジャケット 1 枚で素手で戦う」姿になる意図的なバランス変更**。
  - **同じドラゴンボール系でも対象外にした 3 体**: 栽培マン (1650、フリーザ軍が
    用いる植物人造人間だが原作で防具を着けない) / 原始サイヤ人 (1938、解説文が
    「フリーザの旗下に入る**前**」と明言) / ナメック星人の若者 (2304、フリーザの
    侵略に抗う側)。いずれも `alliance` が `FRIEZA-CLAN` ではない点でも一致する。
- **固定アーティファクト専用のベースアイテムは `INSTA_ART` + `allocations` 省略**。
  「冥王メルコールの大槍」(artifact 269) のために新設した **黄金の槍
  (id 831, tval 22 POLEARM, sval 31, 2d9, weight 300, cost 1800, level 55)** は、
  グロンドのベース「冥界の大鉄杖」(498) と同じ形で `flags` に `INSTA_ART` を持ち
  **`allocations` を一切書かない**。これにより:
  - 素の「黄金の槍」が通常のアイテム生成に出てくることは**一切ない**
    (アロケーションテーブルに載らないため)。
  - 代わりに `ArtifactType::try_make_instant_artifact()` 経由で**アーティファクトとして
    直接生成**される。発生率はアーティファクト側の `rarity` (`one_in_(rarity)`) と
    `level` が決め、269 は `rarity: 255` (スキーマ上限・データ内最大) / `level: 110` で
    自然生成は極めて稀。実質メルコール撃破が入手経路になる。
  - `equip_monster_by_armament_budget()` は `INSTA_ART` 付きベースアイテムを候補から
    除外する (`monster-drop-generator.cpp`) ため、武装度充填で他のモンスターが
    持つこともない。
  - **検証**: ウィザードの `c` (アイテム生成) で当該ベースアイテムを選ぶと
    `wiz_create_item()` が bi_key 一致の固定アーティファクトを探して
    `Allocated(INSTA_ART).` と出す。実測で
    `★冥王メルコールの大槍 (6d9) (+32,+20) [-10] (+3)` が生成されることを確認済み。
  - **アーティファクトの `base_item` 変更はセーブデータ非互換にならない**
    (アーティファクト定義は JSON 由来でセーブに載らない) が、**既に生成済みの
    当該アーティファクトを所持しているセーブでは見た目のベース名が変わる**。

**フレーバー整合の付与 (解説文が名指しする武具を実際に持たせる)**: 種族解説文が
「〜を持っている」「〜を振り回す」と具体的な武具を名指ししているのに、システム上は
何も持っていない (= 武装度充填が価値基準で選んだ任意の品を持つ) 個体が多数ある。
これを `equip_kind` で埋めていく方針。**解説文が既に書いていることをデータ化する
だけ**なので、フレーバーの新規創作は伴わない。

- **確率は解説文の断定度に合わせる**。「斧を持っている」のように断定している個体は
  `1_IN_1`。「〜のこともある」程度なら `1_IN_5` 等。第 1 弾では、解説文が断定
  しているのに `1_IN_5` だった **きこり (6, ハチェット) / 漁師 (2120, スピア)** を
  `1_IN_1` に是正した。
- **`apply_magic` は既定 (強化あり) のまま**。制服・支給品 (GOLAN) と違い、個人の
  得物なので深度なりの強化が付くのはむしろ自然。
- **武装度予算との関係**: 固定装備が利き手スロットを先に確保し、その価値が予算から
  差し引かれる。よって「任意の高価な武器」が「解説文どおりの武器」に置き換わるだけで、
  総戦力は上下どちらにも小幅に振れる (解説文の武器が高価なら他スロットが貧弱になる)。
- **第 1 弾の付与 (13 体)**: いずれも `1_IN_1` / grade 0 / `1d1`。

  | id | 種族 | Lv | 解説文の記述 | 付与 |
  |---|---|---|---|---|
  | 1166 | チーターマン『アリエス』 | 11 | 棍棒を振り回している | 棍棒 (542) |
  | 1168 | チーターマン『アポロ』 | 15 | クロスボウからの一撃 | ライト・クロスボウ (75) |
  | 1488 | 葦名流門弟 | 17 | 戦国の剣術を学んだ素肌剣術の武者 | カタナ (41) |
  | 901 | サムライ | 25 | 剣をピクリとも動かさずに構え | カタナ (41) |
  | 511 | 智天使 | 33 | 聖なるウォーハンマーを手に持ち | ウォー・ハンマー (55) |
  | 1127 | 緑鬼 | 36 | 灼けた斧で劫罰を与え続ける | バトル・アックス (68) |
  | 1416 | 狂戦士『バストラル』 | 37 | 伝説のバトル・アックス、ウィンドバーグ | バトル・アックス (68) |
  | 1898 | 断罪者『ミラルダ』 | 37 | 重い首切り斧を平然と振り回す | バトル・アックス (68) |
  | 1787 | 牛頭のデーモン | 38 | 大斧を奮う牛の頭をしたデーモン | グレート・アックス (67) |
  | 1914 | 聖騎士『リロイ』 | 39 | 神聖なる力を帯びた巨大な鉄鎚 | グレート・ハンマー (399) |
  | 631 | 闘トロル | 40 | シミターと重い鎧を好んで使う | シミター (32) |
  | 637 | アーチプリースト | 40 | 刺の付いたメイスを狂ったように打ちつけ | モーニング・スター (52) |
  | 648 | 撲殺の悪魔 | 40 | 二本の棍棒を乱暴に振り回す | 棍棒 (542) |

  - **13 体とも役割フラグ (SOLDIER / WARRIOR / ARCHER / RANGER / MAGE) を持たない**
    ため、これまで利き手は武装度充填任せだった。付与により解説文どおりの得物になる。
- **第 2〜4 弾で残りを一巡 (85 体)**。第 2 弾 = Lv0-29 の 22 体、第 3 弾 = Lv30-49 の
  39 体、第 4 弾 = Lv50 以上の 24 体。**合計 100 体に `equip_kind` が付いた**
  (第 1 弾 13 + 確率是正 2 + 85)。個別の対応表はコミットメッセージを参照。
  - **複数装備は第 2 弾以降で解禁**。「剣と弓」「大剣と大盾」「鎧と兜」「ローブと杖」
    のように解説文が 2 点を名指しする場合は 2 点とも付ける。ただし**合計価値が武装度
    予算 (`level * 50`) に収まる品を選ぶ**のが原則で、収まらない場合は主武器 1 点に絞る。
  - **予算超過を許容した例外は 2 体だけ**。暗黒城の魔術師『アンサロム』(1005) の
    魔術師の杖 (4000G / 予算 2750G) と混沌の覇者『はぶ』(770) のカオス・ブレード
    (4000G / 予算 3050G)。いずれも固有名のユニークで、その得物が個体の本体そのもの
    なので超過を受け入れた (**超過しても生成は成功する**。固定装備は武装度充填より
    先に無条件で付与され、予算が負になると他部位が空になるだけ)。
  - **既存の専用ベースアイテムは拾い上げる**。オーラントの公使 (1092) には
    「オーラントの公使の帽子」(709) が既にあり、解説文と完全に一致するため
    そのまま付与した。
  - **`INSTA_ART` のベースアイテム (☆専用で通常生成されない品) は装備させない**。
    冥王『メルコール』(861) は解説文が「冥界の大鉄杖『グロンド』」を名指しするが、
    そのベースアイテム「冥界の大鉄杖」(498) は `INSTA_ART` 付き・`allocations` 空で
    **生成すれば必ず☆になる品**であり、かつ**グロンドは『混沌のサーペント』(862) の
    `artifacts` ドロップ専用**とする方針なので装備させない (素で持たせると
    「偽グロンド」になる)。**メルコールには代わりに自身の固定アーティファクト
    「冥王メルコールの大槍」(artifact 269) を `artifacts` ドロップ (確率 100) で
    割り当てた**。同アーティファクトのベースとして新設した**黄金の槍 (id 831)** も
    `INSTA_ART` 付き・`allocations` 空なので (上記「固定アーティファクト専用の
    ベースアイテム」参照)、**これ自体を `equip_kind` へ書くことはしない**。
  - **一方「たまたま☆のベースでもある通常アイテム」は気にせず付与してよい**。
    メルコールの「鉄冠」(98) は固定アーティファクト「ベルシエル王妃の鉄冠」
    (artifact 35) のベースだが、`allocations` (depth 40 / rarity 1) を持つ通常生成品で
    `INSTA_ART` も無く、`grade` 0〜2 は `AM_NO_FIXED_ART` 付きなので
    **☆にはならず素の鉄冠として装備される** (☆側も通常どおり入手できる)。
    ロング・ソード (11 個の☆のベース) / ダガー (10 個) / カタナ (9 個) / ローブ /
    クローク / 軍服 も同様で、**`equip_kind` 109 エントリ中 82 が何らかの☆のベース**に
    あたる。これを除外条件にするとありふれた武具がほぼ全て使えなくなるため、
    判定は上記のとおり `INSTA_ART` の有無で行う。
  - **新規ベースアイテムが要るため見送った 2 体**: 黒衣の騎士『アシュラム』(974) の
    「魔剣」、哀しみの『レイべン』(1602) の「特殊合金のマント」。該当する品が無く、
    近縁品での代替は解説文の核を損なうため保留 (赤いベレー帽と同じく新設で対応可能)。
  - **対象外と判断した約 10 体**: 解説文の武具名がプレイヤー側の装備を指すもの
    (デイドラ・ブラック・ドラゴン 1066「生半可な鎧では」)、ジャンルの比喩
    (ネクロマンサー『アビゲイル』1991「剣と魔法のファンタジー世界」)、ゲーム用語
    (『汚い忍者』1939「空蝉盾」)、爪牙や素手のみの個体 (グレート・クリスタル・
    ドレイク 1201 / 超電磁空手の達人『刀耳』2284) 等。

**貧窮層への「汚れたボロ服」付与 (街の `t` 貧乏人)**: 表示シンボル `t` (街の人間)
のうち**設定上あきらかに困窮している個体**に **汚れたボロ服 (id 102, tval 36
SOFT_ARMOR, sval 1, AC1, 1G)** を `equip_kind` で与える。制服 (GOLAN / FRIEZA-CLAN)
が「組織の支給品」なのに対し、こちらは「その人物が着ている唯一の衣服」という
フレーバー整合の付与にあたる。

- **新規付与 9 体** (いずれも `1_IN_1` / grade 0 / `1d1`)。

  | id | 種族 | Lv | 根拠 |
  |---|---|---|---|
  | 11 | わめくキチガイ | 0 | 街の浮浪者一群 (9/10/12/13 と同じ RABBLE) |
  | 15 | 歌を口ずさむ幸せな酔っぱらい | 0 | 同上。街をふらつく酔漢 |
  | 17 | 貧しげな傭兵 | 0 | 名前が「貧しげな」+「仕事が見つからないことが彼をいっそう貧しくしている」 |
  | 1286 | レッサー不潔で醜い哀れな身なりの…キチガイ人間 | 0 | 名前に「不潔」「哀れな身なり」 |
  | 1393 | 老人『ミスミ』 | 0 | 食糧難の村へ種もみを運ぶ老人 |
  | 1738 | 薬中 | 0 | 幻覚の中で戦う薬物中毒者 |
  | 1812 | バル・ベルデ市民 | 0 | 「過酷極まる政情不安定な国家の民…多くが荒みきっている」 |
  | 2007 | コーラル中毒者 | 0 | 「ルビコン3の過酷な環境を奇跡的に生き延びてきた中毒者」 |
  | 2044 | アンパンマン（アレの方） | 0 | シンナー中毒の浮浪者 |

- **既存 8 体の確率を `1_IN_5` → `1_IN_1` に是正**した (1 汚いイタズラ小僧 /
  9 泣きじゃくる白痴 / 10 醜い浮浪者 / 12 哀れな身なりの乞食 / 13 不潔な病人 /
  1822 ホモガキ / 1870 拓也県民 / 1882 肉便器女)。この `1_IN_5` は旧 `drop_kind`
  からの機械的移行で付いた値で、**「浮浪者」「乞食」「哀れな身なり」と名前が断定
  している以上 5 体に 4 体が全裸になるのは不整合**。きこり (6) / 漁師 (2120) の
  確率是正と同じ判断基準 (「解説文の断定度に合わせる」) に沿う。
- **バランス影響はほぼ皆無**。18 体とも Lv0〜Lv0 で武装度予算
  (`level * ARMAMENT_LEVEL_PER_LEVEL` = 0) が 0 のため
  `equip_monster_by_armament_budget()` は即 return しており、そもそも充填装備を
  一切持っていなかった。付与されるのは AC1 / 価値 1G の最下級防具 1 枚だけで、
  床へ落ちる分も無価値。
- **`apply_magic` は既定 (強化あり) のまま**。既存 8 体と書式を揃えるためで、
  Lv0 の街では `chance_good = dun_level + 10` が 10% 程度と低く、まれに
  `{呪われている}` 等が付いてもボロ服らしさを損なわない。
- **対象外にした主な個体**: 全裸と明記されている者 (『INUE君』1337 /
  教育実習生『神谷』1622)、露出狂 (1736 / 2104)、勤め人 (マケグミ・サラリマン
  1645 / カチグミ・サラリマン 1646 — 貧しくてもスーツを着ている)、
  街のクズだが困窮していない者 (チンピラ 1618 / 取り立て人『HND△』2246)、
  全身が合金製と書かれている『ひで』(1356)、街ではなく森に出る水生の村民 (1495)。
- **ヘルジャパンからの亡命者 (2068) は後から対象外に変更**した。当初はボロ服を
  付与していたが、「亡命者を自称しているが実態は無法地帯へ勘違いで踏み込んだ
  先進国の観光客」という設定に改めたため、下記「観光客の身なりと財布」へ移した。

**観光客の身なりと財布 (ヘルジャパンからの亡命者 2068)**: 「野蛮な後進国から逃げてきた
亡命者」を自称しているが、実態は**無法地帯へ勘違いで踏み込んだ先進国の観光客**という
設定に改めた。貧窮層 (ボロ服) の対極で、**身なりが良く金を持っている**ことをデータで
表現する。

| 項目 | 変更前 | 変更後 |
|---|---|---|
| `equip_kind` | 汚れたボロ服 (102, AC1, 1G) | **アロハシャツ (770, tval 36, AC1, 18G)** + **サングラス (689, tval 33 CROWN, AC0, 500G)** |
| 金銭 | なし | `DROP_GOLD` + `DROP_90` + `DROP_1D2` |
| `stat_modifiers.CHR` | -2 | **+2** |

- **アロハシャツ + サングラスは体構造 `HUMANOID` の別スロットに入る**
  (`wield_slot()` が SOFT_ARMOR → `INVEN_BODY`、CROWN → `INVEN_HEAD`)。どちらも
  解説文が「見栄え良い」「保護眼鏡」と観光客そのものなので新規ベースアイテムは不要。
  サングラスは価値 500G で、Lv0 の武装度予算 (`level * 50` = 0) では絶対に選ばれない品
  なので、**この指定が無ければ身に着けることはない**。
- **CHR を正にしたのは表示上の一貫性のため**。CHR は `get_money_for_creature()` 経由で
  本人の `au` (所持金) に効くが、**モンスターの `au` は床へ落ちない** (プレイヤーが
  EAT_GOLD で盗られる側の値を読むだけ) ので、実際の入手金額には影響しない。
  床へ出る金は下記のドロップフラグが決める。
- **実測**: 6 体を召喚・撃破して `$73` / `$130` 等の金塊が計 300G 強、アロハシャツと
  サングラスも確実に落ちた。金塊 1 個の額は `make_gold()` の `3*cost + 1d(6*cost)` で、
  `DROP_GOLD` = GOLD sval 11 (金塊, cost 16) なので **49〜144G**。`DROP_90` +
  `DROP_1D2` で平均約 2.4 個のドロップ枠が立ち、そのうち約半分が金になる
  (残りは `object_level` = (dun_level + monrace.level)/2 = 0 相当の雑多な品)。
- **経済への影響**: 撃破 1 体あたり金 100G 前後 + サングラス (価値 500G) が入る。
  Lv0 の街モンスターとしては大きめの収入源なので、絞りたい場合は
  サングラスの確率を下げる (`1_IN_2` 等) か `DROP_1D2` を外すこと (`rarity: 4` で
  出現自体は多くない)。

**旧落とし穴 (修正済) — `ONLY_GOLD` がシンボル `$` 以外では「何も落とさない」指定に
なっていた**: `generate_monster_drop_items()`
(`src/monster-floor/monster-drop-generator.cpp`) のドロップ枠ガードが

```cpp
if (!do_item && !monrace.symbol_char_is_any_of("$")) {
    drop_numbers = 0;   // ★ ここで全ドロップが消えていた
}
```

となっており、**`ONLY_GOLD` かつ表示シンボルが `$` でない種族はドロップ枠が 0 に
潰されていた**。上流 hengband の `decide_drop_numbers()` は
`if (!drop_item && r_ptr->symbol_char_is_any_of("$"))` = 「ドロップ禁止文脈で、かつ
**金そのものである `$` 種族**ならドロップを消す」という意味のガードで、
**判定対象 (`drop_item` ↔ `do_item`) とシンボル条件の否定がどちらも反転していた**。
生成時ドロップへの移行 (PR #8828) で本ファイルが新設された際に入った誤りで、
**`ONLY_GOLD` + ドロップ個数フラグを持つ非 `$` 種族 78 体のドロップ個数指定が
丸ごと死んでいた** (きこり 6 / あてどなくふらつく商人 16 / ベビードラゴン各色 /
陽気なレプラコーン 258 / スフィンクス 295 等)。

現在は意味的に正しい形へ修正済み:

```cpp
// 金も品物も生成できない指定 (ONLY_GOLD と ONLY_ITEM の同時指定等の矛盾データ) ならドロップ枠を潰す。
if (!do_gold && !do_item) {
    drop_numbers = 0;
}
```

- この条件は `ONLY_GOLD` と `ONLY_ITEM` を同時指定した矛盾データ以外では成立しない。
  `$` シンボルの `ONLY_GOLD` 種族 5 体・`ONLY_ITEM` 種族の挙動は修正前後で不変で、
  **変わるのは上記 78 体だけ** (`ONLY_GOLD` 指定どおり金を落とすようになる)。
- **これは意図的なバランス変更**。78 体が本来のデータ指定どおりに金を落とすため、
  序盤〜中盤の収入が増える。絞りたい場合は当該種族のドロップ個数フラグ
  (`DROP_60` / `DROP_90` / `DROP_1D2` 等) をデータ側で調整すること。
- **実測**: きこり (6, `ONLY_GOLD` + `DROP_60`) を 4 体召喚・撃破すると
  「`$18` の価値がある銅塊を見つけた」と金が床へ出る (修正前は 1 枚も出なかった)。
  なお `DROP_GOLD` 等の財宝種別フラグが無い種族は
  `BaseitemMonraceService::lookup_fixed_gold_drop()` の既定経路になるため、
  金塊ではなく銅塊等の安価な財宝が出る。

**イークへの軽量刃物の付与 (`y` シンボル)**: イークは Angband 系で最弱の代表種で、
bakabakaband でも近年かなり増えている。**基本的に非力だが、それでも多少は相手を
殺傷し得る軽量の刃物を持っていることが多い**という設定にし、**石のナイフ (id 833,
tval 23 SWORD, sval 34, 1d4, 重量 8, 5G)** を `equip_kind` で与えた。確率は
「持っていることが多い」に合わせて **`3_IN_4`** (grade 0 / `1d1` / `apply_magic` 既定)。
- **当初はダガー (id 43, 鉄器時代) を与えていた**が、イークは石器文明 (`civilization: "STONE"`) なので、
  同時代の品に揃えるため (#9876) 石器時代の刃物 **石のナイフ** を新設して差し替えた。
  ダガーと同じ 1d4 で、重量・価値だけ軽い。`allocations` (depth 0 / rarity 1) を持つので床にも普通に出て、
  石器時代の個体の武装度充填の候補にもなる。職業の武器熟練度 (`ClassSkillDefinitions.jsonc` の
  刀剣 sval 34) は全職業でダガーと同じにしてある。

- **付与 9 体** (表示シンボル `y` の全 12 体のうち)。

  | id | 種族 | Lv | 備考 |
  |---|---|---|---|
  | 1059 | イークの大統領『ノボータ・ケシータ』 | 0 | UNIQUE。最も非力 (EAT_GOLD 1d3) |
  | 52 | ブルー・イーク | 2 | 「人間に近い姿をした小さな生物」 |
  | 2349 | イークの観光客 | 3 | 「馬乗りのイークだ。馬はどこかへ逃げた」 |
  | 141 | ブラウン・イーク | 8 | |
  | 2348 | イーク・アーチャー | 9 | 既存のショート・ボウ (73) に**追加**。弓＋脇差しの構成 |
  | 180 | ボルドールの息子『オルファックス』 | 10 | UNIQUE |
  | 224 | マスター・イーク | 12 | |
  | 237 | イークの大王『ボルドール』 | 13 | UNIQUE。「やっぱりイークだ」 |
  | 2056 | レッド・イーク | 14 | 凶暴種 |

- **対象外 3 体**: カミカゼ・イーク (179、`EXPLODE` 単発の「生ける武器」そのもので
  刃物を持つ意味がない)、シルバー・イーク (2061, Lv42) / ゴールド・イーク (2218, Lv56)
  (サイオニック・半幽体の高位種で `PUNCH`/`KICK` の素手 4 連撃。**「非力」の対極**で
  あり、4 打撃すべてに武器ダイスが乗るため明確な強化になってしまう)。
- **バランス影響は意図的な小幅強化**。装備武器の打撃ダイスは**各近接打撃に加算**
  される (`calc_weapon_melee_damage`) ので、石のナイフ 1d4 で 1 打撃あたり平均 +2.5。
  ブルー・イークは 2d4 (平均 5) → 平均 7.5 で約 1.5 倍、ボルドール (3 打撃) は
  合計 +7.5。「ちょっとは殺傷し得る」という狙いどおりの量。
- **武装度充填との関係が重要**。利き手は武装度充填 (`equip_monster_by_armament_budget`)
  の対象 7 部位に含まれるため、**イークは元から価値基準で選ばれた任意の武器を
  持っていた**。本付与の実効は「ランダムな武器」→「3/4 は石のナイフ固定」への置換で、
  石のナイフは 5G と安いので余った予算は他部位 (胴・頭・盾等) へ繰り越される。
  よって `3_IN_4` の外れた 1/4 は**素手ではなく充填任せの武器**になる。
- **実測** (ブルー・イーク 8 体召喚、ダガーだった頃): 「ブルー・イークは**ダガーで攻撃してきた**。」が
  繰り返し出て、撃破後に床へ「**ダガー (1d4)**がある。」。繰り越し予算由来の
  「革製スモール・シールド [3]」も落ちた。なお 8 体同時だと Lv1 の新規キャラは
  普通に殺されるので、群れで出た場合の圧は上がっている。

**検証方法 (フレーバー付与の確認)**: 思い出に「確率1/1で〜を装備している。」が出ることを
確認したうえで、**`ONLY_GOLD` を持ち `DROP_GOOD` / `DROP_GREAT` を持たない種族で実際に
床へ落ちるかを測る**のが決定的。この個体は一般ドロップで道具を落とさないため、**倒した後に該当 tval の品が
床に現れたら、それは装備由来と確定できる** (きこり 4 体を倒して POLEARM が 4 個出現、
召喚前の周辺 POLEARM は 0 個)。`ONLY_ITEM` / `DROP_*` を持つ種族 (サムライ等) では
一般ドロップと区別が付かないので、この測り方は使えない。

- **ガード修正後も有効**。`ONLY_GOLD` は一般ドロップ枠を**金に固定する**指定で
  (`do_gold && !do_item` なので全枠が金分岐に入る)、道具は 1 つも出ない。
  ガード修正で増えるのは**金塊・銅塊等の財宝だけ**なので、装備由来の道具との
  区別は従来どおり付く。

**ハードコーディングからの移行例 (<コーン>の血戮悪魔)**: 特定モンスターの固定
アイテムが C++ に直書きされている場合、この 4 キーへ移せる。血戮悪魔は
`on_dead_bloodletter()` が死亡時に 15% でカオス・ブレードを生成していたが、
種族解説文が「ヘルブレードを装備していて」と述べるとおり**本来は装備している**もの
なので、`equip_kind` (id 36 = カオス・ブレード, `15_IN_100`, grade 0, `1d1`) へ移し、
`special-death-switcher.cpp` の関数と `MonraceId::BLOODLETTER` の case を削除した。

- 旧実装の `ItemMagicApplier(..., AM_NO_FIXED_ART | md_ptr->mo_mode)` は、この種族が
  `DROP_GOOD` / `DROP_GREAT` / `DROP_NASTY` をいずれも持たず `mo_mode == 0` のため
  **grade 0 と等価**。
- **装備化により近接ダメージが上がる**(カオス・ブレード 6d5)。旧実装では死亡時に
  湧くだけで生存中の戦闘力には影響しなかったため、これは意図的なバランス変更。
  死亡時に落ちる点は所持品経由で従来どおり。
- 生成基準階は `object_level` から `dun_level` に変わるが、死亡時ドロップの時点では
  両者は一致するので差は無い (上記「生成基準階について」参照)。

**ハードコーディングからの移行例 (ボトルのノーム)**: `on_dead_bottle_gnome()` が
死亡時に必ず「致命傷の治癒」の薬を生成していたものを `drop_kind`
(id 241, `1_IN_1`, grade 0, `1d1`) へ移した。**自身が薬瓶の身体だが自分では使えない**
ため `equip_*` ではなく `drop_*` が正しい (血戮悪魔とは逆の判断)。旧実装は
`ItemMagicApplier` を一切呼ばなかったが、この薬に対しては `grade 0` の適用が
**完全な no-op** なので等価: `AM_NO_FIXED_ART` で `calculate_rolls()` が 0 を返し
`try_make_artifact()` は何もせず、POTION には専用 enchanter が無く
(`OtherItemsEnchanter` に POTION の case が無い)、`apply_cursed()` も
価値 100G (非 worthless) かつ `gen_flags` 空のため無効果。

**ハードコーディングからの移行例 (いなり男)**: `on_dead_inariman1_2()` / `on_dead_inariman3()` が
死亡時に必ずスシを生成していたものを `equip_kind` へ移した。
『第二のいなり男』(id 1519) → id 741「スシの詰め合わせ(いなり抜き)」、
『第三のいなり男』(id 1520) → id 742「ほぼ食い尽くされたスシの詰め合わせ」
(いずれも `1_IN_1`, grade 0, `1d1`)。**彼らはスシを配達で持ち歩いている**設定
なので `drop_*` ではなく `equip_*` が正しい (ボトルのノームとは逆の判断)。
スシは非装備品 (FOOD) なので所持品欄に入り、戦闘力には影響しない。
旧実装の `ItemMagicApplier(..., AM_NO_FIXED_ART | md_ptr->mo_mode)` は両種族とも
`DROP_GOOD` / `DROP_GREAT` / `DROP_NASTY` を持たず `mo_mode == 0` なので
**grade 0 と完全に等価**。シンボルは `t` なので `default:` 落ちも無害。

- **振舞いの差**: 旧実装は無条件に死亡時生成だったが、`equip_*` は所持品経由なので
  `monster_death()` の `if (drop_item)` ガード配下になる (モンスター同士の戦闘や
  量子消失では落ちない)。「配達中の持ち物」という意味論に合うため意図的に受入れている。

- **`INARIMAN_1` (id 1518) には元々 case が無かった**。関数名は
  `on_dead_inariman1_2` だったが switch からは `INARIMAN_2` しか呼ばれておらず、
  第一のいなり男はスシを落とさない。移行でこの振舞いは変えていない。

**ハードコーディングからの移行例 (エンゼル)**: `on_dead_can_angel()` が死亡時に
「おもちゃのカンヅメ」(id 620) を生成していたものを `drop_kind` へ移した。
金のエンゼル (id 1010) は `1_IN_1`、銀のエンゼル (id 1011) は `1_IN_1` +
`"kill_interval": 5` (いずれも grade 0, `1d1`)。シンボルは `A` なので
`default:` 落ちも無害。

- **銀のエンゼルは `kill_interval` で旧実装と完全に同じ**: 旧実装の
  `monrace.r_akills % 5 == 0` (確実に 5 体に 1 体) を、本件のために追加した
  `"kill_interval": 5` + `"probability": "1_IN_1"` でそのまま表現している。
  両エンゼルの種族解説文「金なら1匹、銀なら5匹で**もれなく**おもちゃの
  カンヅメが当たります。」を満たす (当初 `1_IN_5` の確率近似で入れたが、
  「もれなく」の保証を破るため `kill_interval` を新設して置き換えた)。
- **等級適用は完全等価**: 旧実装も `AM_NO_FIXED_ART` を渡していたので grade 0 と
  一致する (`calculate_rolls()` は 0)。生成基準階も死亡時ドロップでは
  `object_level == dun_level` で差が無く、そもそも CHEST の enchanter
  (`generate_chest()`) は渡された `lev` も `power` も使わず `get_baseitem_level()` と
  `dun_level` を直接読む。当該ベースアイテムは `gen_flags` 空・価値 500000G
  (非 worthless) なので `apply_cursed()` も無効果。
- **ドロップ条件も旧実装と一致**: 当初 `drop_fixed_items_on_death()` は
  `drop_chosen_item` ガードを持たず、価値 500000G のおもちゃのカンヅメが
  クローン命令や闘技場で量産できてしまっていた。後に同関数へガードを追加して
  解消済み (上記「ドロップ条件ガード」参照)。`r_akills` がガードで弾かれた撃破でも
  加算される点も旧実装と同じ。

**ハードコーディングからの移行例 (ケット・シー)**: `CAIT_SITH` の case が
`drop_specific_item_on_dead(kind_is_boots)` で靴を生成していたものを
`drop_tval` (tval 30 = BOOTS, `1_IN_1`, grade 0, `1d1`, `use_allocation_table: true`)
へ移した。シンボルは `f` なので `default:` 落ちも無害。

- **`use_allocation_table` が必須**: BOOTS は 6 種しか無く、うち 1 つが
  ドラゴン・ブーツ (深度 60 / 10000G)。既定の一様抽選にすると**どの深さでも
  1/6 でドラゴン・ブーツ**が出てしまうため、旧実装 (`make_object`) と同じ
  深度加重抽選を使う。本キーはこの移行のために新設した。
- **失われたガード**: 旧実装の `dun_level <= 0` (地上では落とさない) は
  当時 4 キーで表現できず落ちていたが、後に新設した `min_dun_level: 1` で
  表現できる (本エントリには未指定のまま。地上のケット・シーからも靴が出る)。
  `is_chameleon` の方は `drop_fixed_items_on_death()` への `drop_chosen_item`
  ガード追加で復元済み。
- 旧実装は `make_object` が `tl::nullopt` を返すと何も落ちなかったが、
  `use_allocation_table` の 0 スキップで同じ振舞いになる。
- 等級適用は grade 0 + **`allows_fixed_artifact: true`**。CAIT_SITH は `DROP_GOOD` /
  `DROP_GREAT` / `DROP_NASTY` を持たず `mo_mode == 0` なので強化の強さは grade 0 と
  一致するが、`make_object` は `AM_NO_FIXED_ART` を渡さないため固定アーティファクトの
  ブーツが出うる。当初この点を見落として grade 0 のみで移行しており、
  `|` グループの移行 (後述) で `allows_fixed_artifact` を新設した際に補った。

**ハードコーディングからの移行例 (『イェンダーの魔法使い』第二形態)**: `YENDOR_WIZARD_2`
(id 1361) の case が `drop_specific_item_on_dead(kind_is_amulet)` でアミュレットを
生成していたものを `drop_tval` (tval 40 = AMULET, `1_IN_1`, grade 0, `1d1`,
`use_allocation_table: true`) へ移した。ケット・シーと完全に同じ形。
シンボルは `p` なので `default:` 落ちも無害。

- **AMULET でも `use_allocation_table` が必須**: 31 種あり深度 12〜70 に広がる上、
  **12 種は allocation エントリが空** (印籠 100000G / 勾玉 90000G 等、通常生成されない品)。
  一様抽選にするとこれらも引いてしまうが、アロケーションテーブル経由なら
  確率エントリが無いため自動的に除外される。
- **AMULET の最浅深度は 12** なので、それより浅い階では候補ゼロで何も落ちない
  (旧実装の `make_object` が `tl::nullopt` を返すのと同じ)。ただし
  `select_baseitem_id()` の深度ブースト (`CHANCE_BASEITEM_LEVEL_BOOST`) で稀に出る。
  これもバニラのアイテム生成と同じ振舞い。
- 失われたガードはケット・シーと同じ (`dun_level <= 0` は未指定のまま。
  `is_chameleon` は `drop_chosen_item` ガード追加で復元済み)。
- 等級適用もケット・シーと同じく grade 0 + **`allows_fixed_artifact: true`**
  (固定アーティファクトのアミュレットが出うる点を後から補った)。
- **検証上の注意**: YENDOR_WIZARD_2 は UNIQUE なので一度倒すと同じセーブで再召喚
  できない (`cur_num`/`mob_num` の制約)。テスト時は新規キャラが必要。

**ハードコーディングからの移行例 (折れたデスソード)**: `B_DEATH_SWORD` (id 953) の
case が `ItemEntity item({ SWORD, randint1(2) })` で折れたダガー / 折れた剣を
50/50 で落としていたものを `drop_kind` 2 件 (id 30 = 折れたダガー `1_IN_2`、
id 47 = 折れた剣 `1_IN_1`。いずれも grade 0, `1d1`, `exclusive_group: 1`,
`apply_magic: false`) へ移した。**シンボルが `|` でミミック分岐に該当する**ため、
本移行にあわせて `on_dead_mimics()` に抑止条件を足している (下記)。

- **`exclusive_group` が必須**: `randint1(2)` は択一なので、独立抽選のままでは
  「両方落ちる / どちらも落ちない」が各 25% 生じる。先勝ちカスケードで
  「1/2 でダガー、外れたら必ず剣」と書くと旧実装と完全に同じ分布になる。
- **`apply_magic: false` が必須**: 旧実装は `ItemMagicApplier` を一切呼ばず素の
  アイテムを落としていた。`grade: 0` でも `dun_level + 10` [%] で power ±1 が付き、
  折れたダガーがエゴ化・呪い・ダイス増加し、極稀 (power 2 の 1/40) には
  ランダムアーティファクトにまでなってしまう。本キーはこの移行のために新設した。
- **ドロップ条件は旧実装と一致**: 旧実装の
  `if (!md_ptr->drop_chosen_item) return;` は、後に
  `drop_fixed_items_on_death()` へ同じガードを追加したことで復元済み
  (上記「ドロップ条件ガード」参照)。
- `next_mon` でデスソード (id 107) に進化する個体だが、進化は死亡処理を経ないので
  ドロップには影響しない。

**ハードコーディングからの移行例 (`|` グループ = デスソードの類)**: `on_dead_mimics()` の
`case '|':` が `drop_specific_item_on_dead(kind_is_sword)` で剣を生成していたものを
`drop_tval` へ移し、**`case '|':` ブロックごと削除**した。対象は表示シンボル `|` の
4 体で、移行後の姿は次のとおり。

| id | 種族 | Lv | 移行後 |
|---|---|---|---|
| 107 | デスソード | 8 | `drop_tval` (tval 23) |
| 420 | ヘルブレード | 27 | `drop_tval` (tval 23) |
| 698 | 『ストームブリンガー』 | 45 | 指定なし = 何も落とさない |
| 953 | 折れたデスソード | 4 | `drop_kind` 2 件 (前述) |

- **デスソード / ヘルブレード**の指定は
  `{ tval: 23, 1_IN_1, grade 0, 1d1, use_allocation_table: true, sval_min: 3,
  allows_fixed_artifact: true }`。旧 `make_object(killer, mo_mode, kind_is_sword)` を
  3 つの任意キーで分解して再現している:
  - `use_allocation_table` … `make_object` と同じ深度加重抽選
  - `sval_min: 3` … `kind_is_sword` の `sval > 2` (折れたダガー / 折れた剣を除く)
  - `allows_fixed_artifact` … `make_object` が `AM_NO_FIXED_ART` を渡さないこと
- **`mo_mode` は常に 0**。`MonsterDeath::mo_mode` はどこからも代入されておらず
  初期値 0 のままなので、`drop_specific_item_on_dead()` は全種族で
  `make_object(killer, 0, restrict)` と等価だった。よって grade 0 で一致する。
- **『ストームブリンガー』は JSON に何も書かない**のが正解。旧実装は `case '|':` の
  冒頭で `MonraceId::STORMBRINGER` を名指しして `return` していた (自分自身が
  唯一無二の魔剣なので剣を落とさない) が、`case '|':` を消せばこの除外も一緒に
  消え、指定の無い種族は何も落とさないという既定に吸収される。**ハードコードされた
  MonraceId 参照が 1 つ減る。**
- **ドロップ条件は旧実装と一致**: 旧実装の
  `if (!md_ptr->drop_chosen_item) return;` は `drop_fixed_items_on_death()` への
  ガード追加で復元済み。ヘルブレードは Lv27 相当の剣が出るため、クローン体や
  闘技場で量産できないことが特に重要 (上記「ドロップ条件ガード」参照)。
- `case '|':` の削除が `on_dead_mimics()` 全廃 (下記) の第一歩になった。

**ハードコーディングからの移行例 (残り 5 シンボル = `on_dead_mimics()` の全廃)**:
`|` に続いて `( / [ \\ ]` の 5 シンボルも `drop_tval` へ移し、
**`on_dead_mimics()` と `drop_specific_item_on_dead()` を削除**した。
`switch_special_death()` の `default:` は `return;` だけになり、**表示シンボル文字で
ドロップを決める暗黙の仕組みはコードから無くなった**。

| シンボル | 旧 restrict | tval | 旧浅階ガード | `min_dun_level` | 対象種族 |
|---|---|---|---|---|---|
| `(` | `kind_is_cloak` | 35 CLOAK | `dun_level <= 0` | 1 | クローカー(243) / 空飛ぶフンドシ(2133) / 空飛ぶブリーフ(2134) |
| `/` | `kind_is_polearm` | 22 POLEARM | `dun_level <= 4` | 5 | 生きたポール・アックス(908) |
| `[` | `kind_is_armor` | 37 HARD_ARMOR | `dun_level <= 19` | 20 | リビングアーマー(1035) / テヨの光盾(1311) |
| `\\` | `kind_is_hafted` | 21 HAFTED | `dun_level <= 4` | 5 | 地獄の鉄槌(627) |
| `]` | `kind_is_boots` | 30 BOOTS | `dun_level <= 19` | 20 | ★シヴァの化身の軟革ブーツ(1264) / 王冠ぷよ(2080) / ミミック(アナルアサシングローブ)(2092) |

- 対象は**全 10 体だけ**。指定はいずれも
  `{ 1_IN_1, grade 0, 1d1, use_allocation_table: true, allows_fixed_artifact: true,
  min_dun_level: N }` で、`|` グループと同じ 3 キー + 浅階ガードの再現。
  5 つの restrict はどれも純粋な tval 判定 (`kind_is_sword` だけが `sval > 2` を
  持っていた) なので `sval_min` は不要。
- **浅階ガードのために `min_dun_level` を新設**した。`|` の分岐だけはガードが
  無かったため前回は不要だったが、残り 5 つは全て持っている。
- **10 体とも早期 return 経路に該当しない**ことを確認済み: 最終召喚
  (`get_final_summons()`)・`NINJA` 種族フラグ・`switch` の個別 `case` のいずれも
  持たないため、現状どれも純粋に `default: on_dead_mimics()` へ落ちていた。
  よって発火条件は `drop_tval` への移行で一致する。
- **ドロップ条件は旧実装と一致**: 他の移行と同じく
  `if (!md_ptr->drop_chosen_item) return;` は `drop_fixed_items_on_death()` への
  ガード追加で復元済み (上記「ドロップ条件ガード」参照)。
- 併せて、使われなくなった `kind_is_cloak` / `kind_is_polearm` / `kind_is_armor` /
  `kind_is_hafted` / `kind_is_boots` の 5 フックを `object-kind-hook.{h,cpp}` から
  削除した (`kind_is_sword` は LOSTRINGIL のランダムアーティファクト生成で
  引き続き使う)。
- **折れたデスソードの移行で入れた抑止条件も一緒に削除**した。`on_dead_mimics()`
  自体が無くなり、シンボル由来の暗黙ドロップと明示指定が二重に掛かる状況が
  原理的に発生しなくなったため。

**移行時の注意 — `switch_special_death()` の `default:`**: 上記の全廃により、
個別 `case` を削除しても `default: return;` に落ちるだけで**何も起きない**。
かつては `default:` が `on_dead_mimics()` を呼び、表示シンボル文字が
`( / [ \ | ]` のいずれかなら勝手にミミック相当の装備がドロップしたため、
これらのシンボルを持つ種族の `case` を消すと意図しないドロップが増える罠が
あった (ボトルのノーム `g` と血戮悪魔 `U` は無害な `default: return` 落ちだった)。
**現在この罠は存在しない**ので、`case` の削除はシンボルに関係なく安全に行える。

- プレイヤーがモンスターとして開始する経路 (`player_birth_as_monster`) も、
  **生成時装備 (`equip_*`) は敵と同じく `equip_monster_fixed_items()` で付与する** (#9716)。
  `fixed_artifact` を指定した品はその固定アーティファクトになる (ジュリアンの鎧等)。
  呼出順も敵と同じく一般ドロップ (`generate_monster_drop_items`) より先。
  **金銭 (銅塊・金塊・オパール等の `ItemKindType::GOLD`) はプレイヤーには渡さない** (`is_gold_for_player()`)。
  敵は金銭を所持品として持って死亡時に床へ落とすが、プレイヤーの所持品に入ると落とすことも使うこともできない品になるため。
  一般ドロップ・`equip_*`・役割装備のいずれの経路でも、プレイヤーに渡る金銭は生成後に捨てる。
  初期所持金は従来どおり `get_money_for_creature()` と性格・種族の補正で決まる。
  死亡時ドロップ (`drop_*`) は敵でも死亡時に初めて生成される品なので付与しない。
  役割装備 (SOLDIER / WARRIOR 等の初期武器・弓・ローブ) と武装度充填は
  開始経路では呼んでいない。
- **既知のフレーバー上の粗**: 武装度充填は価値基準のため、高価だが弱いネタ装備
  が選ばれることがある。気になる場合は当該ベースアイテムの希少度か価値を見直す。
  なお「獣が胴鎧や兜を着る」粗は
  `BodySlotPolicy::is_armament_capable()` の軸で解消済み (上記
  「武装度による装備枠の充填」参照)。人型系・竜体の中で個別に装備を止めたい
  個体は `armament_level: 0` を指定する。
- **体構造的に装備できない部位へは自動装備しない** (`CreatureEntity::acquire_item()`)。
  `wield_slot()` が返した部位が `can_equip_to()` で許可されていなければ所持品送りに
  なる。この判定が無かった頃は、`equip_kind` で与えた品や床から拾った品
  (TAKE_ITEM) を**非実体や蠕虫が「装備」して AC・打撃ダイスを得てしまっていた**。
  所持品に入った品も死亡時は `drop_all_inventory()` で床へ落ちる。

### アイテムの正当な所有権 (`ItemEntity::rightful_owner`)

アイテムに**本来の所有者**をモンスター種族 ID で保持し、`*鑑定*` でそれを明かす。
プレイヤーが撃破・略奪して手に入れても刻印は消えないため、「この品は本来誰の物か」が
常に辿れる。この刻印を使った**社会的問題** (評判低下・店の買い叩きと買取拒否・
賞金首化・アライアンス敵対度上昇) は後述の
「略奪による社会的問題」節で実装済み。

```cpp
MonraceId rightful_owner{};   // MonraceId::PLAYER (= 0) は「記録なし」
```

- アクセサは `has_rightful_owner()` / `get_rightful_owner()` /
  `set_rightful_owner(id)` / `describe_rightful_owner()` (所有者の種族名)。
  「記録なし」の規約は `MonraceList::is_valid()` と同じ (`MonraceId::PLAYER`)。
- **`has_rightful_owner()` は種族定義の存在も確認する** (`MonraceList::contains()`)。
  種族は JSON 由来で増減しうるため、削除済み種族の ID が旧セーブに残っていても
  「記録なし」に落ちて `get_monrace()` の例外を踏まない。

#### 刻印する経路・しない経路

**モンスター生成時にその個体の持ち物として用意された品だけ**に刻む。
`monster-drop-generator.cpp` の匿名 namespace に置いた共通ヘルパ
`give_item_to_monster(monster, item)` が刻印してから `acquire_item()` する。

| 経路 | 刻印 |
|---|---|
| `equip_kind` / `equip_tval` (種族固有の持ち物) | **する** |
| 役割装備 (SOLDIER / WARRIOR / ARCHER / RANGER / MAGE) | **する** |
| 武装度充填 (`equip_monster_by_armament_budget`) | **する** |
| 一般ドロップ (`generate_monster_drop_items` の `make_object`) | **する** |
| 金銭 (`ItemKindType::GOLD`) | **しない** (通貨に所有権の記録は意味を持たない) |
| 床の品の拾得 (`monster-object.cpp`, TAKE_ITEM) | **しない** |
| プレイヤーからの窃盗 (`monster-eating.cpp`, EAT_ITEM) | **しない** |

後ろ 2 つを除くのは意味論上重要で、**拾得・窃盗では「正当な」所有権は移らない**。
「本来の」所有者だけを記録する、という定義を守るため生成時の経路のみに刻む。

#### `*鑑定*` での表示

`screen_object()` (`src/perception/identification.cpp`) が

```
この品の正統な所有権は〈種族名〉にある。
```

を出す。**`trivial_info` の確定より後に積んでいる**ため「特筆すべき情報」として
扱われ、他に何の特性も無い平凡な品でも `*鑑定*` でこの 1 行が表示される
(`trivial_info` より前に積むと `i <= trivial_info` で
「特に変わったところはないようだ。」に潰される)。既存の「製造元: 〜」
(`baseitem.alliance_idx`) と並ぶ位置づけ。

#### 名前に付く略奪品のマーク (▽ / `(P)`)

他者の所有権が刻まれた品 (`is_property_of_others()`) は、★☆ と同じ要領で名前の前に **▽** (英語版は `(P)`) が付く
(`describe_loot_mark()`、`src/flavor/named-item-describer.cpp`)。例: 「2つの ▽矢」「▽★ロング・ソード『リンギル』」/ `a (P) Dagger`。

- 刻印は拾う前から付いているので、**床や死体の中にある、まだ取っていない品にも付く** (取れば略奪になる品という目印になる)。
  鑑定の有無には依らない。モンスターとして始めたときの自分の種族の品には付かない。
- `OD_OMIT_LOOT_MARK` を渡すと付かない。自動拾いの照合・登録 (付けると `^` で始まる規則が当たらなくなる) と、
  敵が持ち物を使ったときのメッセージで使う。**品名を文字列として照合する処理を足すときは必ず渡すこと。**

#### アイテムのまとめ (stacking) への影響

`is_similar_part()` に **「所有者が違う品はまとめない」** 判定を追加した。
まとめてしまうと一方の刻印が黙って失われ、略奪品と自前の品の区別が付かなくなる。

- **副作用**: 略奪した消耗品・矢弾は自前の同一品とは別スタックになる。
  所有者ごとにも別スタックなので、複数種族から同じ矢を略奪するとスタックが分かれる。
  意味論的には正しい (盗品は区別される) が、インベントリが太るのが煩わしければ
  刻印対象を装備品のみ (`is_equipment()`) に絞るのが次善策。

#### セーブデータ (v57)

- 書込: `wr_item()` の末尾へ `wr_s16b(enum2i(get_rightful_owner()))` を**無条件**追記。
- 読込: `ItemLoader50::rd_item()` の `ART_NAME` 読込直後で、
  `older_than(57)` なら `MonraceId::PLAYER` を埋め、v57 以降は `rd_s16b()` で読む。
- **`rd_item()` は以降に早期 return を複数含む**ため、読込位置を関数末尾にしてはいけない
  (エゴ・光源の後処理で `return` される)。`ART_NAME` の直後が正しい位置。
- **フラグビットは使わなかった**。`SaveDataItemFlagType` は `u32b` で
  `MFLAGS2 = 0x40000000` まで埋まっており `0x80000000` の 1 ビットしか残っていない。
  最後の 1 ビットを消費せずに済むよう末尾無条件書込 + バージョンガードの形を採った。
  **以降のアイテムフィールド追加も同じ形にすること。**

### モンスターの行動中に自分が消える場合 (`process_monster`)

モンスターは自分の手番で巻物・杖・ロッドを使うので、**手番の途中で自分がフロアから消えることがある**
(テレポート・レベルの巻物・反射した攻撃・違法改造モンスターの自滅等)。`delete_monster_idx()` は
`CreatureEntity::wipe()` で所持品ごと破棄するため、消えた後に所持品の参照へ触ると解放済みメモリの参照になる (#9966)。

- 所持品を使う処理は、**効果を起こす前に消費する** (`monster_read_scroll()` / `monster_use_wand_or_rod()`)。
- 効果の後に手番を続けるなら、`monster.is_valid()` を確かめて消えていれば抜ける。

### 略奪による社会的問題 (`src/market/loot-notoriety.{h,cpp}`)

刻印 (`ItemEntity::rightful_owner`) の付いた品を**拾った時点**を「略奪の成立」とみなし、
インシデント (`CreatureEntity::incident_tree`) に記録した上で 4 系統の社会的問題を
引き起こす。発火点は `process_player_pickup_item()`
(`src/inventory/player-inventory.cpp`) の `record_looted_rightful_property()` 1 箇所のみ。

**自分の種族の刻印が付いた品は盗品として扱わない** (`is_property_of_others()`、#9715)。
モンスターとしてゲームを始めると、初期所持品は敵として生成される時と同じ経路
(`give_item_to_monster()`) で渡すため自分の種族の刻印が付く。これを置いて拾い直しても
略奪にはならず、店での買い叩き・買取拒否も受けない。判定は刻印の種族と
`creature.get_r_idx()` の比較で、通常のプレイヤー (`MonraceId::PLAYER`) には影響しない。
略奪かどうかを判定する箇所 (記録・買い叩き・買取拒否) は `has_rightful_owner()` ではなく
**必ず `is_property_of_others()` を使うこと**。`*鑑定*` の所有者表示は従来どおり出る。

**状態は全てインシデントに持ち、効果はその集計値から都度算出する。**
`CreatureEntity` にフィールドを増やしていないので、**セーブデータバージョンの更新は
不要** (`incident_tree` は既に保存対象)。

| インシデント ID | 内容 |
|---|---|
| `LOOT_RIGHTFUL_PROPERTY` | 略奪した刻印付きアイテムの累計個数 |
| `LOOT_RIGHTFUL_PROPERTY/VALUE` | 同・累計価値 (金額)。int32 で飽和させる |
| `LOOT_RIGHTFUL_PROPERTY/ALLIANCE/<TAG>` | 同・所有者のアライアンス別個数 |
| `LOOT_NOTORIETY/PRESTIGE_LOST` | 略奪で失った社会的地位の累計 (系統 1) |
| `LOOT_NOTORIETY/STORE_REFUSED` | 盗品の買取を断られた累計回数 (系統 2) |
| `LOOT_NOTORIETY/BOUNTY_LEVEL` | 到達した賞金首ランク (系統 3) |

#### 系統 1: 街の評判低下 (社会的地位の低下)

累計略奪数が `LOOT_PRESTIGE_INTERVAL` (既定 10) の倍数に達するごとに
**`prestige` (社会的地位) が 1 下がる** (0 が下限)。下がった時に
「亡き者の持ち物を剥いで回っているという噂が広まっている…」を表示する。

- `prestige` は `price_item()` の markup に `-min(prestige/10, 30)` で効くので、
  評判の低下はそのまま店の価格に跳ね返る (既存機構への相乗り)。
- `c` の性格画面「威信」に出るため、プレイヤーから見て可視。
- **拾った瞬間ではなく一定数ごとに段階的に下げる**のは「噂が広まる」という意味論に
  合わせたもの。既に 0 の個体 (モンスター運用開始等) では何も起きない。

#### 系統 2: 店の買い叩き・買取拒否

- **買い叩き (常時)**: 刻印付きの品は買取価格を
  `LOOT_STORE_SALE_DISCOUNT_BASE` (10) + `..._PER_RANK` (10) × 賞金首ランク [%]
  割り引く (上限 `..._MAX` = 60%)。**売却時のみ**で、買う側の価格は変えない。
- **買取拒否 (賞金首のみ)**: 賞金首ランクが
  `LOOT_STORE_REFUSAL_BOUNTY_LEVEL` (1) 以上だと、**正業の店は刻印付きの品を
  一切扱わない**。`store_sell()` でアイテム選択の直後に
  「おっと、そいつは他人様の持ち物だね。うちじゃ扱えないよ。」を表示して中断し、
  `LOOT_NOTORIETY/STORE_REFUSED` を記録する。
- **ブラック・マーケットは盗品でも買う**。我が家・博物館は売買ではないので対象外。
  換金経路を完全に塞がないための逃げ道で、**闇市は元から半値**なので
  「足元を見る故買屋」として機能する。

**重要 — 割引は `markup` ではなく基本価格に掛けること。** 当初 markup に加算したが、
`calc_store_price()` の売却補正は `min(400 - markup, 100)` で

- markup が 300 以下では **飽和して一切効かない** (店主の `inflate` が低い店では無効)
- markup が 400 を超えると **売値が 1 に落ちる** (崖)

という使えないレバーだった (実測: ブラック・マーケットで売値 $1)。基本価格側に
パーセントで掛けると店主の強欲さに依らず単調・有界になる (実測: 同じ条件で $20)。

#### 系統 3: 賞金首化

略奪総額が `LOOT_BOUNTY_VALUE_UNIT` (既定 20000) ごとに**賞金首ランクが 1 上がる**
(上限 `LOOT_BOUNTY_LEVEL_MAX` = 5)。上がった時に
「あなたの首に賞金が懸けられた！」を表示する。

- **累計価値の算出には `object_value_real()`** (`src/object/object-value.cpp`) を使う。
  `ItemEntity::calc_price()` を使ってはいけない: 未鑑定の品では
  `get_baseitem_price()` の当て推量になり、**武具・防具は `default` 落ちで 0** と
  評価されてしまう (未鑑定の★を剥いでも賞金首にならない)。`object_value_real()` は
  鑑定状態に依らない真の価値を返し、呪い・壊れ品は自身で 0 を返すので
  「無価値な品を剥いでも賞金は懸からない」という意味論も保たれる。

- **効果**: ランク 1 以上で、`WILD_TOWN` フラグを持つ**街の住人が友好的に生成され
  なくなる** (`one_monster_placer.cpp` の `force_hostile` へ OR-in)。
  実データでは `FRIENDLY` + `WILD_TOWN` の種族が **38 体**あり、これらが敵に回る。
- **既に場に居る個体の態度は変えない** (噂が広まるのは次に湧く個体から)。街のフロアは
  入場時に生成されるため、賞金首になってから街へ入り直すと population 全体に効く。
- 既存の賞金首機構 (`AngbandWorld::bounties` = プレイヤーが狩る側) とは**無関係の別概念**。

#### 系統 4: アライアンス敵対度上昇

そのアライアンスに属する者から剥いだ個数 × `LOOT_ALLIANCE_IMPRESSION_PER_ITEM`
(既定 50) を印象値から差し引く (上限
`LOOT_ALLIANCE_IMPRESSION_PENALTY_MAX` = 20000)。

- **`Alliance::calc_impression_point_total()` (非 virtual) を新設**し、
  アライアンス固有の `calcImpressionPoint()` (pure virtual) に全アライアンス共通の
  補正を足す形にした。**印象値を参照する側は必ず `calc_impression_point_total()` を
  呼ぶこと。** `calcImpressionPoint()` を直接呼ぶと共通補正が抜ける
  (呼出元は `floor/wild.cpp` の襲撃判定と `knowledge/knowledge-alliance.cpp` の 2 箇所)。
- 74 個のアライアンス実装を書き換えずに共通補正を足すための構成。61/74 しか
  `calcIronmanHostilityPenalty()` を呼んでいないため、そちらへの相乗りは不可だった。
- 無所属 (`NONE`) は所有権の記録対象にならないので常に 0。

#### 表示

`知識` → `(l) これまで行った行為` に略奪の記録を出す
(`knowledge/knowledge-incident.cpp`)。**キャラクタダンプ (`C` → `f`) の
`[これまでの出来事]` 節にも同じ内容が出る** (下記「キャラクタダンプの追加節」参照)。
系統 4 のアライアンス印象値も同ダンプの `[各アライアンスへの印象値]` 節に出る。

```
あなたはこれまで他者の持ち物を45個略奪した (総額 $65231)。
    その悪評で社会的地位を4失った。
    あなたの首には賞金が懸かっている (ランク3/5)。
    盗品の買取を1回断られた。
    ウトゥムノに属する者から45個剥いだ (印象値 -2250)
```

#### バランス調整

**全て `loot-notoriety.cpp` の匿名 namespace の定数 1 箇所で調整できる。**
既定値は「獣の装備を剥いで小銭を稼ぐ分には実害が無く、高価な装備を剥いで回ると
確実に不便になる」水準を狙ったもの。実測では Lv79 の人型を数体倒して剥ぐと
$65000 / ランク 3 に達する (= 正業の店が盗品を買わなくなる)。

**注意: 既定で有効なので、これは既定バランスを変える変更である**
(JSON オプトインの C トラック等とは性質が違う)。無効化したい場合は
`LOOT_PRESTIGE_INTERVAL` を巨大にし、`LOOT_BOUNTY_VALUE_UNIT` を巨大にし、
`LOOT_STORE_SALE_DISCOUNT_BASE` / `..._PER_RANK` を 0 にすればよい。

#### 検証

派生値の境界は `src/test/market/test-loot-notoriety.cpp` で検証している
(賞金首ランクの閾値と飽和・割引率の単調性と上限・店舗種別ごとの買取拒否・
アライアンス別ペナルティの比例と飽和・`WILD_TOWN` 以外に波及しないこと・
種族定義が失われた刻印が「記録なし」に落ちること)。

実機では以下を確認済み:

- 略奪 45 個 / $65231 で社会的地位 -4・賞金首ランク 3/5・ウトゥムノ印象値 -2250
  (アライアンス概要画面の表示値にも反映)
- 防具屋で刻印付きの品を売ろうとすると拒否メッセージが出て中断。**同じ店で
  未刻印の初期装備 (鎖かたびら) は通常どおり売れる**
- ブラック・マーケットでは刻印付きの品が売れる ($20)
- セーブ/ロード後も記録が残る (インシデント経由なので当然)
- **A/B**: 同じ `サカバンバスピス` (FRIENDLY + WILD_TOWN + 中立) が、
  無名のキャラクターでは `friendly=true`、賞金首ランク 3 のキャラクターでは
  `friendly=false` で生成される

### キャラクタダンプの追加節 (インシデント一覧 / アライアンス印象値)

#### `[これまでの出来事]` (インシデント一覧)

`CreatureEntity::incident_tree` の記録は知識画面
(`知識` → `(l) これまで行った行為`) だけでなく、**キャラクタダンプ
(`C` → `f`、`file_character()` → `make_character_dump()`) の
`[これまでの出来事]` 節**にも出力される。

- 整形は `write_incident_report(CreatureEntity &creature, FILE *fff)`
  (`src/knowledge/knowledge-incident.{h,cpp}`) に集約し、知識画面
  (`do_cmd_knowledge_incident()` = 一時ファイル + `FileDisplayer` のラッパ) と
  ダンプ (`dump_aux_incident()` in `src/io-dump/character-dump.cpp`) の双方が
  これを呼ぶ。**項目を追加・変更する際は `write_incident_report()` の 1 箇所を
  直せば両方に反映される。**
- `incident_tree` は `std::map` だが**全キーを機械的に並べるわけではない**。
  歩数・ダンジョン入場・攻撃・撃破 (種別別/アライアンス別)・食事 (死体別)・
  店舗入場・被打撃 (方法別/効果別)・死亡 (死因別)・略奪 (本書「略奪による
  社会的問題」節) 等、**意味のある単位で集計した curated な一覧**である。
  新しいインシデント ID を記録するだけでは表示されないので、表示したい場合は
  `write_incident_report()` に項目を足すこと。
- **記録が空のキャラクタでは節ごと省略する** (`incident_tree.empty()` ガード)。
  見出しだけが残るのを避けるため。
- **モンスターのダンプには出力しない**。`make_character_dump()` は
  `!creature.is_player()` の経路でステータスと突然変異のみを出すため、
  他の履歴系の節 (クエスト・闘技場・徳等) と同じ扱いになる。

#### `[各アライアンスへの印象値]` (アライアンス印象値の簡易一覧)

全アライアンス (`AllianceType::NONE` を除く 73 件) の「状態 / 名前 / 印象値 /
勢力指数」を 1 行ずつ並べた簡易一覧。知識画面の簡易表示
(`知識` → 各アライアンスの簡易情報) と**同じ表**をダンプにも出す。

- 整形は `write_alliance_impression_summary(CreatureEntity &creature, FILE *fff)`
  (`src/knowledge/knowledge-alliance.{h,cpp}`) に集約し、知識画面の簡易表示
  (`do_cmd_knowledge_alliance(creature, false)`) とダンプ
  (`dump_aux_alliance_impression()` in `src/io-dump/character-dump.cpp`) の双方が
  これを呼ぶ。詳細表示 (`detail == true`) は所属戦力の列挙を伴う別の表なので
  従来どおり `do_cmd_knowledge_alliance()` 内に残している。
- **印象値は必ず `Alliance::calc_impression_point_total()` から取る**。
  アライアンス固有の `calcImpressionPoint()` を直接呼ぶと略奪ペナルティ等の
  全アライアンス共通の補正が抜ける (本書「略奪による社会的問題」節の系統 4 参照)。
- 抽出にあわせて**簡易表示のヘッダ行を多言語化**した (従来は `_()` を通さず
  日本語固定で、英語版でも「状態 アライアンス名…」と出ていた)。英語では
  状態表記 (`Alive` / `Annihilated`) の幅が違うため書式を `%-11s` にして桁を揃える。
- インシデント一覧と違い**記録が空でも常に出力する**。印象値は略奪等の履歴が
  無くても属性・レベル由来で個体ごとに異なり、常に意味のある情報であるため。

### プレイヤー以外の手で死んだモンスターの記録 (`DEATH_BY_OTHERS`) — Issue #3380

プレイヤーが直接倒した数と、モンスター同士の争いや自滅で死んだ数は**別々に数える**。

| 記録 | 数えるもの |
|---|---|
| `MonraceDefinition::r_akills` / `r_pkills`、インシデント `KILL` 以下 | プレイヤーが倒した数 (従来どおり)。アライアンスの印象値はこちらだけを見る |
| インシデント `DEATH_BY_OTHERS` 以下 | プレイヤー以外の手で死んだ数。累計・アライアンス別・種族別と、死ぬのを見た数 (`WITNESSED`) |

- 実装は `src/monster-floor/monster-death-recorder.{h,cpp}`。死ぬ箇所で `record_monster_death_by_others()` を、
  フロアから消す前に呼ぶ。インシデントなのでセーブデータの形式は変わらない。印象値等で使うときは
  `get_death_by_others_count_of_alliance()` / `..._of_monrace()` を呼ぶ。
- **数える**: モンスターの打撃・呪文・射撃等による死 (ペットが倒した分も含む)、他のモンスターへの自爆の打撃 (`EXPLODE`) で
  自分が死んだ場合、量子生物の消滅、違法改造モンスターの故障爆発、
  モンスターが起こした地震での埋没。
- **数えない**: クローンでないユニーク (プレイヤー以外には殺されない)、モンスター闘技場の試合、主を失った召喚物の消滅、逃走・帰還。
- **プレイヤーが倒した扱いのまま**: プレイヤーへの自爆の打撃 (`EXPLODE`)・自壊カウンタの爆発・継続毒・触手の床での死。
  `MonsterDamageProcessor` を通り経験値も入るため、撃破数とそろえてある。
- 「見た数」は化け狸・カメレオンを正体の種族で数える (プレイヤーが倒した時と同じく、死ねば正体が分かる扱い)。
- 動員可能数 (`mob_num`) は従来どおりプレイヤーが倒したときだけ減る (アライアンスの勢力指数は抗争では減らない)。
- 表示: 知識の「倒した敵の数」の末尾 (見た数だけ) と「これまで行った行為」(キャラクタダンプにも出る。累計とアライアンス別)。

### モンスターの死亡時爆発 (`death_explosion`)

`MonraceDefinition` に `tl::optional<MonraceDeathExplosion> death_explosion`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で死亡時の `project()` 爆発を指定できる。
`switch_special_death()` の `case` が個別に `project()` を直書きしていたものを
データ化したもの。

```jsonc
"death_explosion": {
  "attribute": "CHAOS",
  "radius": 6,
  "damage_dice": "100d1",
},
```

- `attribute` のトークンは `monrace_attribute`
  (`src/definitions-reader/monrace-tokens-table.cpp`) を参照。`AttributeType` の
  enum 名がそのままトークンで、`NONE` を除く全種を登録済み。
- **固定ダメージは `"Nd1"` と書く**。`Dice::roll` は `randint1(1)` を N 回呼ぶが、
  `rand_range(1, 1)` は `a >= b` で即 return し**乱数を消費しない**ため、
  固定値を直書きしていた旧実装と乱数列が変わらない。
- 未指定なら爆発しない。半径は 0〜20。
- 発火は `switch_special_death()` の `on_dead_explosion_by_data()`。
  **`PROJECT_ITEM` を含むため床のドロップ品を巻き込んで破壊しうるので、
  死亡時ドロップより後に呼ぶ**(旧 `case` 群と同じ位置)。
- **範囲内のプレイヤーにも当たる**。`PROJECT_PLAYER` は騎乗中にプレイヤーを狙うためのフラグで、
  `PROJECT_KILL` があれば無くてもプレイヤーに効く (`project()`)。
- **`EXPLODE` 打撃とは別機構**。`method: "EXPLODE"` の打撃を持つ種族は
  `monster_death()` の `on_dead_explosion()` が別途爆発させる (半径 3 固定・
  属性は `mbe_info[effect].explode_type`・ダメージは打撃ダイス)。
  `地球はかいばくだん` は両方を持つので、挙動を検証する際は取り違えないこと。
- **`EXPLODE` 打撃の爆発は倒されたときにも起き、命中判定は無い**。属性が無い打撃 (`HURT` / `SUPERHURT` 等) の爆発は
  `AttributeType::EXPLOSION` で、**打撃と同じく AC で軽減し、全属性への完全な耐性 (`RESIST_ALL`) で無効になる**
  (プレイヤー・モンスター共通)。以前は `MONSTER_MELEE` だったため、完全な耐性の対象外とされ AC でも減らず、
  はぐれメタルでプレイしていると地雷犬等の爆発で即死していた。**爆発に `MONSTER_MELEE` を使わないこと。**
  粉砕 (`SHATTER`)・カオスの `EXPLODE` 打撃が命中したときの地震も爆発の一部として扱い、完全な耐性を持つプレイヤーには効かない
  (`earthquake()` の `by_explosion`。地形は従来どおり崩れる)。爆発によらない地震 (粉砕の打撃・地震の巻物等) は従来どおり効く。
- **移行済みの種族**:

  | id | 種族 | 属性 | 半径 | ダメージ |
  |---|---|---|---|---|
  | 815 | 混沌 | CHAOS | 6 | `100d1` |
  | 1013 | 『ロレント』 | FIRE | 3 | `20d10` |
  | 1445 | 地球はかいばくだん | DISINTEGRATE | 10 | `10000d1` |

- **`NINJA` 種族フラグ由来の爆発 (`on_dead_ninja`) は C++ のまま**。12 種族に
  共通する一括挙動で、「サヨナラ！」「%sは哀れ爆発四散した！」の 2 行メッセージも
  kind 全体の flavor のため、12 種族へデータ複製するのは保守性の後退になる。
  爆発そのものは共通ヘルパ `explode_on_death()` を `death_explosion` と共用する。

### モンスターの死亡時召喚 (`final_summon`)

倒すと別のモンスターが現れる種族は `final_summon` で指定し、現れたときの文は `message` の `SPEAK_SPAWN` に書く (書かなければ何も表示されない)。

- 上流 (hengband#5150) で処理をデータ化したとき、馬鹿馬鹿側のデータが抜けて誰も発動しなくなっていた。16 種族に入れ直した:
  ピンク・ホラー 242 / 暁の戦士 693 / 勇者『イケタ』949 / 泡 1152〜1154・1156〜1158 / トーテムモアイ 1161 /
  龍虫 1256・百足龍虫 1257 / 『ヴィネガー・ドッピオ』1366 / 入れ子の箱のミミック 1529〜1531。
- **ドッピオと箱のミミックは上流と ID が違う** (上流 1290・1338〜1340 → 馬鹿馬鹿 1366・1529〜1531)。上流の値をそのまま写すと、見習対魔忍や目力先輩が現れる。
- `final_summon` を持つ種族は `switch_special_death()` が召喚だけで抜けるので、`drop_kind`・`dead_spawn`・`death_explosion` 等は効かない。
- 似た `dead_spawn` (馬鹿馬鹿独自) は確率を分数、数をダイスで書く別の仕組みで、文は表示されない。

### モンスターの固定アーティファクトドロップ (`artifacts`)

`MonraceDefinition::drop_artifacts` (JSON キー `artifacts`) は元から配線済みだったが
実データでの使用種族は 0 だった。`switch_special_death()` の個別 `case` を移行する
にあたり、2 点を拡張して実用化した。

```jsonc
"artifacts": [
  { "drop_artifact_id": 111, "drop_probability": 100 },
  { "drop_artifact_id": 34, "drop_probability": 100 },
],
```

- **各エントリは独立に抽選する**。旧実装は `drop_artifact_from_unique()` が最初の
  1 個をドロップした時点で `return` していたため、『混沌のサーペント』のように
  グロンドと混沌の王冠を**同時に**落とす種族を表現できなかった。使用種族 0 だった
  ため互換性の問題なく変更している。
- **`required_attribute`** (任意): その属性で止めを刺したときだけ落とす。
  トークンは `monrace_attribute`。メカジキを冷気で倒したときだけ
  『フローズン・ソードフィッシュ』が出る、といった条件用。**確率抽選より先に**
  判定するので、条件を満たさない場合は乱数を消費しない。
- 既に生成済みのアーティファクトは `drop_single_artifact()` が弾く。
- 発火は `monster_death()` の `drop_artifacts()` で、`drop_chosen_item` ガード配下。
  `switch_special_death()` より**後**に走る。
- **ウィザードモードでは確率抽選を飛ばす** (`is_wizard` なら `evaluate_percent` を
  スキップ)。デバッグ時に「確率を上げたのに出ない」と悩んだら生成済みフラグを疑うこと。
- **移行済み**: 『混沌のサーペント』(862) のグロンド + 混沌の王冠、
  メカジキ (88) の『フローズン・ソードフィッシュ』(`required_attribute: "COLD"`,
  確率 9 = 旧 `randint1(100) >= 10` と同値)。

### モンスターの死亡時ランダムアーティファクト (`death_random_artifact`)

```jsonc
"death_random_artifact": { "tval": 23, "sval_min": 3 },
```

- 指定種別の装備品を「まともな☆になるまで振り直して」1 個落とす
  (`on_dead_random_artifact()`)。呪われている / 修正値が 0 以下の☆は捨てて振り直す。
- `sval_min` は `*_tval` と同じ意味。旧 `kind_is_sword` の `sval > 2` に対応。
- カメレオンは旧 `case` と同じく除外する。
- 発火は `switch_special_death()` 内で、**死亡時爆発より後**
  (爆発の `PROJECT_ITEM` で☆を壊さないため)。
- **移行済み**: 『イェンダーの魔法使い』(1360) のアミュレット (tval 40)、
  『ロストリンギル大佐』(1383) の剣 (tval 23, `sval_min: 3`)。

### 三種の神器ドロップ (`drops_sacred_treasures`)

```jsonc
"drops_sacred_treasures": true,
```

- 撃破者の性格が**「なまけもの」のときだけ**、未生成のナマケ装備
  (`NAMAKE_HAMMER` / `NAMAKE_BOW` / `NAMAKE_ARMOR`) から 1 つを無作為に落とす。
- **条件が撃破者 (プレイヤー) 側にある**ため処理自体は `on_dead_sacred_treasures()`
  として C++ に残す。JSON へ出したのは**対象種族の指定だけ**で、これにより
  `switch_special_death()` の `switch` 文が丸ごと不要になり、ハードコードされた
  `MonraceId` 参照が 3 つ減った (`UNICORN_ORD` / `MORGOTH` / `ONE_RING`)。
- `NINJA` 種族フラグ由来の爆発と同じ「振り分けはデータ、挙動は C++」の形。

### モンスターの死亡時メッセージ (`SPEAK_DEATH`)

死亡時に固有メッセージを出すだけの処理は、**既存の `SPEAK_DEATH` 機構**で
コードを増やさずに書ける。`MonsterMessageType::SPEAK_DEATH` は
`MonsterDamageProcessor::dying_scream()` に配線済みで、JSON の `message` キーから
使える。

```jsonc
"flags": [ ..., "SPEAK_DEATH" ],
"message": [
  {
    "action": "SPEAK_DEATH",
    "chance": 1,
    "use_name": false,
    "message": {
      "ja": "どこからか声が聞こえる…「ハロー！　そして…グッドバイ！」",
      "en": "Heard a voice from somewhere... 'Hello! And... good bye!'",
    },
  },
],
```

- **`chance` は百分率ではなく `1/chance`**。`MonsterMessage::get_message()` が
  `one_in_(chance)` で判定するので、**必ず出したいなら `chance: 1`** と書く。
  キー名と reader の `Range(1, 100)` に釣られて `100` と書くと 1% になる。
- `flags` に `SPEAK_DEATH` か **`SPEAK_ALL`** のいずれかが必要
  (`dying_scream()` が `has_none_of({SPEAK_ALL, SPEAK_DEATH})` で弾く)。
- 同じ `action` に複数書くと `rand_choice` で**どれか 1 つ**が選ばれる。
  2 行続けて出したい場合には使えない。
- `use_name` を true にするとメッセージ先頭にモンスター名が入る。
- **移行済み**: 『マニマニのあくま』(1369) の「どこからか声が聞こえる…」、
  地球はかいばくだん (1445) の「ワーオ！22世紀の文明の叡知が今炸裂した！」。
  いずれも `switch_special_death()` から `case` ごと削除した。
- **旧実装との差**: 旧 `on_dead_manimani()` は `is_seen()` を要求したが
  `dying_scream()` に視認判定は無いので、見えていなくても表示される
  (「どこからか声が聞こえる」という文面にはむしろ合う)。また発火位置が
  `switch_special_death()` より前 (撃破メッセージの直前) になる。
  旧 `on_dead_earth_destroyer()` の `is_player()` ガードは、
  `monster_death()` の全呼出元がプレイヤーを渡すため元から no-op だった。

### モンスターの攻撃種別「爆竹」(`RaceBlowMethodType::FIRECRACKER`) — Issue #1771

SEKIRO ネタの打撃方法。朦朧を主目的とする搦め手で、**ダメージが小さくても確実に朦朧させ、
ただし往年の変愚のような permanent-stun にならない程度に高め**の朦朧値を与える
(`src/monster-attack/monster-attack-table.h`、`RaceBlowMethodType::FIRECRACKER = 33`)。

- JSON の `blows` の `method` に `"FIRECRACKER"` と書く。`effect` は任意 (小ダメージの
  `HURT` 等)。トークンは `monrace_blow_method`
  (`src/definitions-reader/monrace-tokens-table.cpp`)。スキーマの `method` は enum 制約が
  無い自由文字列なので**スキーマ変更は不要** (reader がトークン表で検証)。
- 朦朧は打撃**方法**が決める (`PUNCH` / `KICK` / `BUTT` / `CRUSH` / `CHOKE` と同じく
  describer が `do_stun = true` を立てる)。爆竹は非接触の炸裂なので `touched = false`
  (オーラの反撃を受けない。音は `SoundKind::EXPLODE` を流すが `explode` 挙動は付けない)。
- **朦朧値の高さ**は `process_player_stun()` (`monster-attack-player.cpp`) で、爆竹のときだけ
  蓄積ランクを `calc_firecracker_stun_rank()` でクランプして実現する
  (`monster-attack-table.{h,cpp}`)。既定定数は下限 `FIRECRACKER_STUN_RANK_MIN = 3` /
  加算 `FIRECRACKER_STUN_RANK_BONUS = 2` / 上限 `FIRECRACKER_STUN_RANK_CAP = 5`。
  素のランク (ダメージ由来) が 0 でも下限 3 (= 朦朧 21〜30 ターン) を保証し、痛恨の一撃や
  偶発加算で rank 8 (= 朦朧 71〜80、往年の extreme) に達しないよう上限 5 で頭打ちにする。
  バランス調整はこの 3 定数で行う。境界は
  `src/test/monster-attack/test-monster-attack-table.cpp` で検証。
- **朦朧はプレイヤーが被害者のときの機構**。monster-vs-monster では従来どおり打撃方法由来の
  朦朧を被害モンスターへ付与しない (describe (`melee-switcher.cpp`) のみ対応)。
- メソッドを足したので `RaceBlowMethodType` を網羅する switch に case を追加した
  (describer / melee describe / `get_blow_method_name` / `get_blow_method_tag` /
  lore の `combat-types-setter.cpp`)。`default` を持つ switch
  (`display-lore-attacks.cpp` / `creature-entity.cpp` の `select_melee_weapon_slot`) は
  従来どおり (爆竹は武器スロットを使わない素手系なので -1)。
- **付与済み**: 「忍びの者」と自称するホビットの隠密 (id 1794, Lv14) の 2 本目の打撃を
  `SLASH 1d10` → `FIRECRACKER 1d5` に差し替え (忍具としての爆竹。小ダメージ + 朦朧)。

### モンスターのレベル別HPダイス指定 (`hit_point_per_level`)

`MonraceDefinition` に `Dice hit_dice_per_level`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で「1 レベルあたりのHPダイス」を任意指定できる。

```jsonc
"hit_point": "3d800",        // 旧来の全HP単発ロール用ダイス (必須)
"hit_point_per_level": "1d40" // レベル別HPテーブル用 1 レベルあたりダイス (任意)
```

- 敵モンスターの最大HPは `roll_monster_hp_table()` がこの per-level ダイスを
  実効レベル `L`(= `monrace.level/2`) 分累積して算出する (詳細は「最大HP算出の
  統一」節)。
- **未指定時の既定値**は `hit_point` (`XdY`) から自動算出する: 面数は旧 `Y` を
  維持し、ダイス数を `n = round(X/L)` (最低 `1dY`) と較正する。
- この既定式は面数 `Y` を維持する都合上、**高 `Y`・低 `X` の個体 (例: `3d800`)
  ではHPが膨張する** (約 152 体が 1.5 倍超)。バランス調整が必要な個体に
  `hit_point_per_level` を明示指定して上書きする。

### モンスターの進化 (`evolve`)

モンスターの進化は JSON `lib/edit/MonraceDefinitions.jsonc` の `evolve` で指定する
(`RaceReader::set_mon_evolve()`)。他のクリーチャーを倒して得た経験値が `need_exp` に達すると
`to` の種族へ進化する (`monster_gain_exp()`)。

```jsonc
"evolve": {
  "need_exp": 5000,
  "to": 2335,
},
```

- **キーは `evolve` だけ**。トップレベルの `next_exp` / `next_mon` はリーダーが読まない。
  以前は 442 体がこの形で書かれていて黙って無視され、**全モンスターが進化しなかった**
  (テキスト定義 `MonsterRaceDefinitions.txt` からの変換で生じた。スキーマの monster 項目が
  `additionalProperties: false` を持たないので CI の JSON 検証でも検出されない)。
  すべて `evolve` に書き換えて進化を復活させた。**これは意図的なバランス変更**で、
  ペットや同士討ちで敵を倒したモンスターが上位種になるようになる。
- 変換時に次の 10 体を個別に扱った:
  - ブラックマーケットのエージェント (14) は `need_exp: 5000` / `to: 2335`
    (中級エージェント)。JSON 化の再生成 (8ab0ba8167) で 10 / 44 (見習盗賊) に化けていた。
  - シルバー・イーク (2061) は `need_exp: 30000` / `to: 2218` (ゴールド・イーク)。
    テキスト定義で 2 つの値が入れ替わっていた。
  - `next_exp` か `next_mon` の一方が 0 だった 8 体 (どじょうくん 1295 / ゴンドール兵 1905 /
    白鹿 2312 / 象 2313 / カバ 2314 / 『アナルアサシン』2326 / ぬりかべ 2327 /
    ルーンベア 2328) は進化できないので `evolve` を書いていない。2312〜2314 の値は
    進化先を書き忘れた進化の閾値で、撃破時の経験値 (`exp`) は元から正しい。
- **撃破時の経験値も列ずれで失われていた 5 体を直した**。テキスト定義の `W:` は
  旧形式 `深さ:希少度:経験値:進化経験値:進化先` と新形式 `深さ:希少度:0:経験値:進化経験値:進化先`
  (`MonsterRaceDefinitions.txt` の 139 行・42399 行の説明) が混在しており、
  形式を取り違えた行の経験値が JSON 化で `exp: 0` になっていた。

  | id | 種族 | Lv | `W:` 行 | `exp` |
  |---|---|---|---|---|
  | 2240 | BT-91 マジュー第二形態 | 48 | `48:1:9000:0:15000:2338` (旧形式に 0 を挟んだ) | 0 → 9000 |
  | 2326 | 『アナルアサシン』 | 35 | `35:2:0:8000:0` (新形式で進化先を書き忘れ) | 0 → 8000 |
  | 2327 | ぬりかべ | 15 | `15:3:0:200:0` (同上) | 0 → 200 |
  | 2328 | ルーンベア | 48 | `48:2:0:12000:0` (同上) | 0 → 12000 |
  | 2325 | おしりかじり虫 | 3 | `3:5:0:25:40` (新形式の 0 を挟んだ旧形式。40 は進化先ではない) | 0 → 25 |

  - 経験値 0 で Lv5 以上の種族は他に 5 体 (手榴弾 1023 / カメレオン 1040 / カメレオンの王 1041 /
    爆弾男の爆弾 2057 / ダークスティールのマイア 2129) あるが、テキスト定義でも 0 なので意図どおり。
  - 撃破時の経験値はプレイヤーの経験値と、他のモンスターに倒されたときの経験値
    (`monster_gain_exp()`、進化・レベルアップに効く) の両方に効く。
- **進化先が別の種族を指していた 7 体を直した**。モンスター ID の付け直し (1281 → 1357 等) に
  進化先が追従しておらず、無関係なユニークや別種族へ進化するようになっていた。
  元の進化先は各行を書いたコミット時点の ID から辿った:

  | id | 種族 | 旧 | 新 |
  |---|---|---|---|
  | 922 | ピチャウ | → 1317 (ワームとぐろエンジンの部品) | → 1410 ピカチャウ |
  | 676 | 天上界ドラゴン | → 1281 (プルトニウムのクリーピングコイン) | → 1357 グレート・イクリプス・ドレイク |
  | 965 | ミミック(ミミック(箱)の像) | → 1482 (ミミック(糞便)。元は三重の箱のミミックだった番号) | → 1529 ミミック(ミミック(ミミック(箱)の像)の像) |
  | 1411 | ナマチャウ | → 1319 | → 1412 アルチャウ |
  | 1412 | アルチャウ | → 1331 | → 1451 ポンチャウ |
  | 1942 | ケツを浣腸する手 | `need_exp: 2108` / → 1000 (値が入れ替わり) | `need_exp: 1000` / → 2108 ケツにぶち込まれる腕 |
  | 2325 | おしりかじり虫 | → 40 (絶叫おばけキノコ) | 進化なし (`W:` の列ずれで、25 は撃破時の経験値) |

- **リス (2319) の進化 (`need_exp: 2` → 50 サラマンダー) も外した**。`W:0:1:1:2:50` のとおりに書かれた
  データだが、リスがサラマンダーになる理由が無く、経験値 2 で進化するのも不自然なため。

- **進化先がユニークでも進化は止まらない** (`monster_gain_exp()` にユニークの判定は無い)。
  進化先を書くときは、その ID が意図した種族か (付け直しで別物になっていないか) を確かめること。
- 進化するとプレイヤー種族も決め直す (`refresh_player_race_from_monrace()`、
  「モンスターの種族・職業指定」節を参照)。

### モンスターの生成上限階層 (`max_level`) — Issue #1019

`MonraceDefinition` に `tl::optional<DEPTH> max_level`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で「この階層より深い階では通常生成されない」
上限階層を任意指定できる。既存の `level` (出現最低階層) と対になる指定で、
**未指定 (キー省略 = `tl::nullopt`) なら上限なし＝従来通り**。

```jsonc
"level": 5,       // 出現最低階層 (必須・従来通り)
"max_level": 20   // 生成上限階層 (任意)。地下 21 階以深では通常生成されない
```

- **意味:** `max_level` は**生成可能な最深階 (inclusive)**。`level <= 現在階 <= max_level`
  の範囲で生成される。reader は `max_level < level` をエラー (`PARSE_ERROR_INVALID_FLAG`)
  として弾く。値域は `0..MAX_DEPTH-1`。
- **判定:** `MonraceDefinition::is_too_deep_to_generate(floor_level)`
  (`max_level && floor_level > *max_level`) を、一般生成フィルタ
  `MonraceAllocationEntry::is_permitted(threshold_level)`
  (`src/system/monrace/monrace-allocation.cpp`) に `FORCE_DEPTH` の最低階判定と同列で
  組み込んである。`is_permitted` は `get_mon_num_prep_enum` / `_escort` / `_summon` / `_bounty`
  等の一般生成テーブル構築 (通常フロア生成・召喚・polymorph・pit/nest 等の共通経路) が
  `floor.dun_level` を渡して呼ぶため、**「一般に生成されない」の範囲は FORCE_DEPTH と
  同じ**。闘技場 (phase-out) 中は `is_permitted` 自体が呼ばれないため対象外。
  カメレオンの擬態 (`get_mon_num_prep_chameleon`) も FORCE_DEPTH 同様 `is_permitted` を
  通らないため対象外。ウィザードコマンド等による直接指定生成・固定クエスト配置・
  `dead_spawns` 等の個別 ID 指定生成も制限しない。
- **表示:** 思い出 (`display-lore.cpp`) は上限指定時に「通常地下 X 階から Y 階の間で
  出現し」/ サマリ「出現:X-Y階」の範囲表記になる。スポイラー
  (`monster-info-spoiler.cpp`) には `MaxLev:` を追記。
- スキーマ `schema/MonraceDefinitions.schema.json` に `max_level` を登録済
  (`level` と同じ整数、`maximum` 127)。実データはこの機能追加時点では未指定
  (バランス不変)。

### モンスターの死体 (`MonsterCorpse` / `FloorType::corpses`) — Issue #9275

撃破のたびに所持品が床へ一斉放出され**床にアイテムが大量に散らばる**問題への対応として、
「モンスターは死亡時に即削除せず、死んだ状態でフロアに遺し、プレイヤーは死体を
漁って所持品を得る」形へ段階的に移行した (第 1〜6 段完了)。

#### `m_list` に残さず専用コンテナへ退避する理由

**「死んだモンスターを `m_list` に残す」案は採らない。** `m_list` は

- `m_max` ループ **75 箇所** / `is_valid()` 呼出 **337 箇所** / `has_monster()` **128 箇所**
- `pop_empty_index_monster()` が `!is_valid()` のスロットを**再利用する**

という規模で参照されており、1 箇所の漏れが「死体が生きたモンスターとして行動する」
「死体の添字が新規モンスターに再利用されて死体が消える」に直結する
(`is_valid()` を偽にする案はスロット再利用に食われるため成立しない)。

そこで**死亡した `CreatureEntity` を丸ごと複製して専用コンテナへ退避する**。

| 要素 | 内容 |
|---|---|
| `MonsterCorpse` (`src/system/floor/monster-corpse.{h,cpp}`) | `CreatureEntity body` (死亡時点の実体) + `next_corpse_idx` (同一グリッドの次の死体) + `remains_sval` (亡骸の形 = `SV_CORPSE` / `SV_SKELETON`) + `released` (取り除かれて添字が空いたか) |
| `FloorType::corpses` | `std::vector<std::shared_ptr<MonsterCorpse>>`。添字 0 はダミー。**取り除かれた死体 (`released`) の添字を優先して再利用**し、無ければ `push_back` で伸ばす |
| `Grid::corpse_idx` | そのグリッドの死体チェインの先頭 (0 でなし)。**新しい死体が先頭** |
| 上限 | `MAX_FLOOR_CORPSES` (= 1024、`src/system/gamevalue.h`)。満杯時は `pop_empty_index_corpse()` が 0 を返し**死体を諦める** (例外は投げない) |

- 既存のモンスター走査ループからは完全に不可視なので、**AI・ターゲット・感知・
  compaction・mproc への回帰リスクがない**。
- `shared_ptr` の可変長配列にしてあるのは、`push_back` で実体のアドレスが
  無効化されないようにするため (`o_list` と同じ理由)。
- 位置からの参照は `collect_corpses_at()` (`src/monster-floor/monster-corpse-leaver.{h,cpp}`)。

#### 死体を遺す経路

`monster_death()` の中で、**所持品を床へ放出した後**に死体を作り、遺物をその中へ納める。

```cpp
md.leaves_corpse = decide_leaving_corpse(creature, &md);

// 死体は「この時点の所持品」を複製して抱えるので、放出より先に作る
const auto corpse_idx = md.leaves_corpse ? leave_monster_corpse(creature, m_idx) : 0;
const auto keeps_inventory_in_corpse = corpse_idx > 0;

// 死体を遺せた個体は床へ撒かない
if (drop_item && !keeps_inventory_in_corpse) {
    md.m_ptr->drop_all_inventory(creature);
}

// drop_item が false の経路では従来どおり所持品は失われる
if (keeps_inventory_in_corpse && !drop_item) {
    floor.get_corpse(corpse_idx).body.discard_all_inventory();
}

if (md.leaves_corpse) {
    store_monster_remains(creature, &md, corpse_idx);
}
```

- **`leave_monster_corpse()` は呼出時点の所持品を複製する**。したがって
  **死体の生成は床への放出より先**でなければならず、逆順にすると死体が空になる
  (第 1〜2 段は逆順で、死体は空だった)。
- 遺すかどうかは `decide_leaving_corpse()` が判定して
  `MonsterDeath::leaves_corpse` に記録する。
- **`MonsterCorpse` のコンストラクタは所持品を深くコピーする**。
  `CreatureEntity` のコピーは `inventory` の `shared_ptr` を共有し、
  `drop_all_inventory()` は `held.wipe()` で `ItemEntity` を**直接潰す**ため、
  共有したままだとフォールバックで床へ放出した瞬間に死体の中身も消える。

#### 死体を遺す条件 (第 2 段で変更)

| 条件 | 扱い |
|---|---|
| `DROP_CORPSE` または `DROP_SKELETON` を持つ | **必ず遺す**。以前の `one_in_(ユニーク ? 1 : 4)` の抽選は撤去 |
| どちらも持たない (非実体・精霊・ボルテックス等) | 遺さない。所持品は従来どおり床へ放出される |
| 闘技場 / モンスター闘技場 / クローン体 / その日のペット | 従来どおり遺さない |

**これは意図的なバランス変更**。非ユニークの死体が 4 倍出るようになるため、
死体を食べる種族・死体を使う処理への供給が増える。実データでは全 2,609 種のうち
`DROP_CORPSE` 1,333 種 / `DROP_SKELETON` 739 種 (重複あり) が該当する。
抽選へ戻したい場合は `decide_leaving_corpse()` の 1 箇所で済む。

#### 所持品は床へ撒かず死体の中に残す (第 3 段・本件の主目的)

死体を遺せた個体は `drop_all_inventory()` を**呼ばない**。所持品は死体の中に残り、
プレイヤーは死体を漁って取り出す (第 4 段)。

| 条件 | 所持品の行き先 |
|---|---|
| 死体を遺せた (`corpse_idx > 0`) かつ `drop_item` が真 | **死体の中**。床には出ない |
| 死体を遺さない種族 / 死体を作れなかった (`MAX_FLOOR_CORPSES` 到達) | 従来どおり**床へ放出** |
| `drop_item` が偽 | **失われる** (死体は空のまま)。従来と同じ |

- **`drop_item` が偽になるのは 3 経路**: 量子消失 (`quantum-effect.cpp`)・
  魔法効果による死亡 (`effect-monster.cpp`)・モンスター同士の近接戦
  (`melee-postprocess.cpp`)。ここで所持品を死体に残すと**モンスター同士の
  同士討ちやクローンで装備を無限に収穫できてしまう**ため、
  `discard_all_inventory()` で死体の中身を空にする
  (遺物アイテムはその後で入れるので死体自体は残る)。
- `drop_near()` を通らなくなるので**床の `o_list` 消費も減る**
  (`MAX_FLOOR_ITEMS` = 4096 の圧迫が緩む)。
- 床を経由しないので床の自動拾いは効かないが、死体の中身用の自動拾いを別に持つ
  (後述「死体の中身の自動拾い」)。

#### 死体を漁る操作 (第 4 段)

実装は `src/inventory/corpse-rummage.{h,cpp}` の `rummage_corpses_here()`。
**専用キーは増やさず、床のアイテムを拾う経路 (`carry()`) に相乗りする**。

| 操作 | 挙動 |
|---|---|
| 死体の上へ移動 (`pickup` が偽) | 「Nつの戦利品を持っている〜の死体がある。」と伝えるだけ。中身が 1 つも無ければ「めぼしいもののない〜の死体がある。」。数は漁る一覧の行数 (スタック単位、「持ち去る」は含まない。金銭は先に自動で取るので残らない) |
| `g` / `,` (拾う、`pickup` が真) | 死体が 1 体なら「〜を漁りますか？」、複数なら `CandidateSelector` でどの死体かを選ぶ |
| 死体を選んだ後 | その死体の所持品を一覧表示し、`a)` `b)` … で 1 品ずつ取り出す。中身が尽きるか ESC で終了 |

- **`easy_floor` の分岐より前**に置いてあるので、床のアイテム表示の設定に
  依らず同じ操作で漁れる。
- **死体の装備品は開けた時点で重度の擬似鑑定が済む** (`sense_corpse_belongings()`、Issue #9594)。
  一覧に {並} {上質} {高級品} {特別製} {呪われている} 等の感触が出るので、欲しい品だけを選んで取り出せる。
  判定は `pseudo_value_check_heavy()` で、職業・運 (BAD_LUCK の取り違え) に依らず常に正しい感触。
  対象は `can_be_sensed()` の品 (装備品・人形) で、鑑定済み・感触付きの品はそのまま。
  取り出した品は感触 (SENSE) を保ったままパックへ入る。
- **パック・装備枠の区別をしない**。生前に装備していた品を剥ぎ取る操作なので、
  `inventory[0..INVEN_TOTAL)` の有効な品を全て一覧に並べる。
- ザックが満杯なら「ザックには〜を入れる隙間がない。」と出して漁るのを打ち切る。
- **死体を漁った手番では床のアイテムを拾わない** (`rummage_corpses_here()` が true を
  返すと `carry()` が抜ける)。持ち去った死体から足元へ散らばった品を同じ `g` のまま
  拾ってしまわないため。漁るのを断った場合は従来どおり床のアイテムを拾う。
- **取り出しは `record_looted_rightful_property()` を必ず呼ぶ**
  (`market/loot-notoriety.h`)。床を経由しなくなったぶん
  `process_player_pickup_item()` を通らないため、ここで呼ばないと
  **既存の略奪ペナルティ (評判低下・買い叩き・買取拒否・賞金首化・
  アライアンス敵対度) を素通りできてしまう**。クエストのアーティファクト判定
  (`check_find_art_quest_completion()`) も同じ理由で呼ぶ。
- 取り出しのメッセージは**品名だけを述べる** (「〜を取り出した。」)。品そのものが
  「〜の死体」になりうるため、「死体から」を足すと「洞窟オークの死体を死体から
  取り出した。」と二重になる。

#### 死体の中身の自動拾い (`autopick_rummage_corpses_here`) — #9866

**死体の中身にも自動拾いの設定を効かせ、自動で略奪する** (`src/inventory/corpse-rummage.cpp`)。
所持品が床を経由しなくなったぶん、自動拾いが効かなくなっていたのを補う。

- 発火は `carry()` の床の自動拾い (`autopick_pickup_items()`) の直後。床の自動拾いと同じく移動のたびに走る。
- **金銭 (`ItemKindType::GOLD`) は設定に依らず常に取り、所持金に加える** (`take_all_golds_from_corpse()`)。床の金銭と同じ扱い。
  乗るだけで必ず取るので、「死体を漁った」記録 (名誉の低下) も取り出した個数の記録も残さない。
- それ以外は**自動拾い (`AUTOPICK`) に当たる品だけ**を確認なしで取り出す。確認付きの自動拾い (`QUERY_AUTOPICK`) は
  対象外で、手で漁る。
- **拾わない品は床の品と同じく自動破壊の対象かを調べ、当たればその場で壊す** (`destroy_corpse_item_by_autopick()`)。
  判定は床と同じ `auto_destroy_item()` (破壊の規則・簡易自動破壊のオプション・破壊不能の品)。床・ザックの品は印を付けて
  後で `autopick_delayed_alter()` がまとめて壊すが、そこは死体の中を見ないので、印が付いたらすぐ消す。
  壊すだけでは「死体を漁った」記録 (名誉の低下) は残さない。
- 照合の前に `sense_corpse_belongings()` で死体の持ち物を簡易鑑定する (死体を開けたときと同じ)。
  `{高級品}` 等の感触を使う規則も効く。取り出す前に、床の自動拾いと同じく規則の銘を刻む (`auto_inscribe_item()`)。
- ザックに入らない品があっても後の品の照合は続ける (既存の束へまとめられる品もあるため)。
- 取り出しは手で漁るときと同じ `take_item_from_corpse()` を通すので、略奪の記録・正当な所有権の悪評・
  クエストのアーティファクト判定は同じ。品を 1 つでも取り出した死体は「死体を漁った」記録 (名誉の低下) を
  1 回残す。
- 第 1 段の単純な実装。ザック満杯の通知が移動のたびに出うる点、オプションでの切り替え等は Issue #9866 で後から調整する。

#### 漁る行為のインシデント記録と悪行化 (第 5 段)

**死体を漁る行為そのものを悪行として扱う**。記録と処罰は既存の
`src/market/loot-notoriety.{h,cpp}` に**系統 5** として相乗りさせてある。

| インシデント ID | 内容 |
|---|---|
| `LOOT_CORPSE` | 死体を漁った累計回数 |
| `LOOT_CORPSE/ITEM` | 死体から取り出した累計個数 |
| `LOOT_CORPSE/MONRACE/<id>` | 漁った死体の種族別回数 |

- **刻印 (`rightful_owner`) の有無に依らず記録する**。系統 1〜4 が「他者の正当な
  所有物を得たこと」への処罰なのに対し、系統 5 は「死者の持ち物を剥ぐ行為」
  そのものへの処罰なので別立てにしてある (無刻印の品しか無い死体を漁っても記録される)。
- **記録は死体を開けた時点で 1 回だけ**。品を 1 つも取れなかった場合も記録され、
  逆に 10 品取り出しても漁った回数は 1。品数で際限なく徳が下がるのを避けるため。
- 悪行の実体は **名誉 (`Virtue::HONOUR`) を 1 下げる**
  (`RUMMAGE_CORPSE_HONOUR_PENALTY`、`loot-notoriety.cpp` の匿名 namespace)。
  **`chg_virtue()` はその徳を持たないキャラクタでは何もしない**ので、
  名誉が八つの徳に入っていない職業・種族では徳のペナルティが発生しない
  (記録だけが残る)。これは既存の徳システム全体の仕様と同じ。
  また `chg_virtue()` は -50 / -80 / -100 の各境界で 1/2 の確率で頭打ちにするため、
  **漁った回数と名誉の下がり幅は一致しない**。
- 表示は `write_incident_report()` の 1 箇所。知識画面
  `(l) これまで行った行為` とキャラクタダンプ `[これまでの出来事]` の両方に出る。
  種族別の内訳は多い順に並べる (死因の一覧と同じ要領)。

#### 遺物アイテム (ソウル/がらくた/鱗) も床へ落とさない

`store_monster_remains()` がソウル・がらくた・鱗を**死体の所持品として納める**
(`corpse.body.store_item()`)。床へ落とすと死体 1 体につき遺物が 1〜3 個増え、
本件の目的 (床の散乱を減らす) と矛盾するため。**死体・骨はアイテムにせず
死体そのものの形 (`remains_sval`) にする** (次節)。

- 死体か骨かの判定 (HP 比による分岐)・ソウルの `one_in_(ユニーク ? 1 : 4)`・
  `DROP_JUNK` のがらくた・`ItemMagicApplier` の適用は**従来と同一**
  (死体・骨のアイテムも乱数列を変えないよう従来どおり作ってから捨てる)。
  変えたのは**届け先だけ**。
- **死体が作れなかったとき (`MAX_FLOOR_CORPSES` 到達、死体の所持枠溢れ) は
  従来どおり床へ落とす**。品が消えるのを避けるためのフォールバック。

#### 床の亡骸は `MonsterCorpse` だけが表す (死体アイテムとの統一)

以前は `store_monster_remains()` が死体・骨のアイテムを死体の所持品へ入れており、
「死体の中に死体がある」二重表現になっていた。**床に横たわる死体・骨は
`MonsterCorpse` だけが表し、死体・骨のアイテム (`MONSTER_REMAINS` の
`SV_CORPSE` / `SV_SKELETON`) は持ち運んでいる間だけの姿**とした。両者は次の
境界で変換する。

| 方向 | 経路 | 処理 |
|---|---|---|
| 死体 → アイテム | 漁る一覧の末尾「(〜そのものを持ち去る)」 | `MonsterCorpse::make_remains_item()` で種族を `pval` に入れたアイテムを作り、死体を `remove_corpse()` で外す |
| アイテム → 死体 | `drop_near()` / `place_object()` / 固定マップの `drop_here()` | `lay_remains_as_corpses()` が死体・骨のアイテムを 1 個ずつ死体へ戻す。**空き添字が個数ぶん無ければ 1 体も戻さず**、従来どおり床のアイテムになる |

- **持ち物が残ったまま持ち去ると、持ち物は周りへ散らばる** (「持ち物が辺りに散らばった。」。
  食べる・壊すと同じ扱い。下表)。持ち去った死体アイテムは種族しか覚えないので、
  中身を死体と一緒に運ぶことはできない。中身が尽きた後に漁ると
  「〜には何も残っていない。〜そのものを持ち去りますか？」と尋ねる。
- **置いた死体は生前の個体名や所持品を持たない**、その種族の亡骸に戻る
  (死体アイテムは種族しか覚えていないため)。
- 判定は `MonsterCorpse::is_remains_item()`。ソウル・がらくた・鱗は死体へ戻さない。
- 床へランダム生成される死体・骨 (ベースアイテムに `allocations` がある) も
  `place_object()` で死体になる。

**亡骸に効く処理** (いずれも床の死体・骨のアイテムと同じ規則):

| 処理 | 場所 | 挙動 |
|---|---|---|
| 食べる | `do_cmd_eat_food()` | 足元の死体を**床のアイテムと同じ選択肢 ('-' で床) に並べる** (`ScopedCorpseFloorItems`)。y/n の確認は無い。所持品の死体と同じ経路で食べるので、食べた死体の効果・`EAT/CORPSE` インシデントは共通。食べ尽くしたら死体を外し、**残っていた持ち物は周りへ散らばる**。バルログ・悪魔系 (食性 `MONSTER_REMAINS`) が人間の死体を食べると燃えて灰になり満腹になる (下記注) |
| 壊す (`k`) | `do_cmd_destroy()` | 食べると同じく足元の死体を床の選択肢に並べ、**確認無しで壊す** (`check_destory_item()` が床の死体・骨を素通しする)。壊したら死体を外し、残っていた持ち物は周りへ散らばる |
| 属性による破壊 | `affect_item()` の `affect_corpses()` | 壊れるかは床のアイテムと共通の `judge_item_destruction()` で判定する (死体・骨のアイテムに見立てる。現状 `MONSTER_REMAINS` が壊れるのは魔力・分解・カオス・虚無等のみ)。死体が消え、**残っていた持ち物は床へ出る** |
| 死者復活 (`ANIM_DEAD`) | 同上 | 死体 80% / 骨 60% で蘇る (従来の床アイテムと同じ確率)。**蘇ったモンスターは持ち物を取り戻す** (返しきれない品は床へ)。灰になった場合は持ち物が床へ出る。蘇った個体は通常の生成どおり新しい装備も持つ (従来も同じ。従来は古い持ち物が床に出ていたのが個体に戻るだけで、品の総数は変わらない) |
| モンスターの死者復活の可否 | `raise_possible()` (`mspell-checker.cpp`) | 床のアイテムに加えて死体も見る。以前は床の死体アイテムしか見ず、死体を遺す方式にしてから死者復活が撃てなくなっていた |

- 破壊・復活で出た持ち物は床のアイテムの処理より後に出すので、**同じ効果は受けない**。
- **食べた品の栄養は `calc_item_nutrition()` (`cmd-eat.cpp`) で決める**。食料 (`FOOD`) は `pval`、死体は
  `CORPSE_NUTRITION` (= 5000、食料 1 つ分)、それ以外の遺物 (骨・ソウル等) は 0。**死体などモンスターの遺物の
  `pval` はモンスター種族 ID なので栄養として読まないこと** (以前は食性が `RATION` 以外の種族で `pval / 20` を
  そのまま足しており、栄養が種族 ID の大小で決まっていた)。死体を食べる種族 (食性 `CORPSE`) が死体を食べると
  栄養をそのまま得て「ほとんど栄養にならない」は出ない。それ以外の食性は従来どおり 1/20 (血は 1/10)。
  **食料でも死体でもない品 (武器・薬等) はどの食性でも食べない** (「流石に食べるのを躊躇した。」)。以前は食性が
  `RATION` 以外の種族だと何でも食べて消費していた。ソウル・がらくた等、専用の処理で食べる品は従来どおり食べられる。
- **種族フラグ `ALL_EAT` (`MonsterMiscType`、JSON の `flags` に書く) を持つ種族は、全てのアイテムを捕食できる** (#10093。モンスタープレイ専用。
  敵として出る個体には影響しない)。判定は `can_eat_all_items_as_player()`、処理は `devour_item()` (`cmd-eat.cpp`)。食性・スケルトン等の分岐より優先する。
  - 栄養は `calc_devour_nutrition()`: 食料・死体は本来の栄養、ほかは重さ × 50 (100〜5000)。
    **食べ過ぎにはならない** (`set_food()` が `PY_FOOD_MAX - 1` で止める。薬などで摂った分も同じ)。
  - 経験値は `calc_devour_exp()`: 真の価値 (`object_value_real()`) ÷ プレイヤーレベル (価値があれば 1 以上、無価値・呪いの品は 0)。
    ソウルは従来の専用の経験値だけ。食料・死体を食べたときの効果 (毒等) は従来どおり起きる。
  - アーティファクトも捕食できる (失われる)。それと分かっている品は確認を出す。束は 1 つずつ。
  - 付与済み: ゼラチナス・キューブ 286 / 酸性細胞 541 / 『ウボ=サスラ』655 / ショゴス 685 / はぐれメタル 871。
- **食性 `PlayerRaceFoodType` の名前は上流と食い違う**。上流の `CORPSE` (= 5, 死体を捧げる) は本作では
  `MONSTER_REMAINS` に改名済みで、本作の `CORPSE` (= 6) は動物種族の「死体を食べる」。上流から
  `food_type == PlayerRaceFoodType::CORPSE` を取り込むと字面どおりでは意味が変わるので、**上流マージ時は
  `CORPSE` → `MONSTER_REMAINS` に置き換えること** (バルログの死体焼却がこれで壊れていた)。
- **`ScopedCorpseFloorItems`** (`monster-corpse-leaver.h`) は、コマンドの間だけ足元の死体を
  死体・骨のアイテムとして床に置き、抜ける時に「床に残っていれば黙って取り除く /
  無くなっていれば死体を外して持ち物を散らす」を行う。床に置くのは `drop_near()` を
  通さず直接なので、死体へ戻す変換は掛からない。**追跡は添字ではなくアイテムの実体
  (`shared_ptr`) で行う** (`delete_object_idx()` は末尾の品を空いた枠へ詰めるので、
  床のアイテムの添字は削除のたびに変わる)。
- 取り除いた死体は `released` にし、添字を次の死体に再利用する。死体の添字を保持するのは
  グリッドのチェインだけで、外す際にチェインから外すため古い参照は残らない。
- ボットの `state` の `corpses` に `remains` (`"corpse"` / `"skeleton"`) を追加した。

#### 破棄とライフサイクル

| 経路 | 対応 |
|---|---|
| `clear_cave()` | `corpses` をクリアし、全グリッドの `corpse_idx` を 0 にする |
| `wipe_monsters_list()` | `wipe_corpses()` を呼ぶ (フロア離脱・生成やり直し・キャラ作成) |
| 保存フロア | フロアのセーブ/ロードに含まれるのでモンスターと同じ寿命で復元される |

**死体の腐敗 (一定ターンで消える) は未実装**。現状はフロアのデータと同じ寿命で、
1 フロアあたり最大 `MAX_FLOOR_CORPSES` 体まで積む。

#### セーブデータ (v62 / v63 / v70)

- 書込: `wr_saved_floor()` のモンスターの直後に件数 (u16) + 各死体の実体を
  `MonsterWriter` で書く (モンスターと完全に同形式)。**v63 から各死体の直後に
  `remains_sval` (byte) を書き、取り除かれた死体 (`released`) は書かない**。
- 読込: `rd_dungeon_object()` で `older_than(62)` なら死体なしで読む。
  `older_than(63)` (= v62) なら死体の所持品に入っている同種族の死体・骨のアイテムを
  取り出して `remains_sval` へ移す (v62 は亡骸をアイテムとして中に入れていた)。
- **v70 から `remains_sval` の直後に `found` (bool) を書く**。`older_than(70)` なら、地形を覚えている
  マス (`CAVE_MARK`) の死体だけを見つけたことにする。
- **グリッドのチェイン (`Grid::corpse_idx` / `next_corpse_idx`) は保存しない。**
  死体の座標から組み直すので、添字の連続性に依存しない (`o_idx_list` / `m_idx` と同じ扱い)。
- **死体の実体は `MonsterCorpse` の既定コンストラクタで `init_monster_profile()` を
  必ず呼ぶこと。** `FloorType` のコンストラクタが `m_list` の各要素に対して
  行っているのと同じ初期化で、忘れると `rd_monster()` が
  `tl::bad_optional_access` で落ちる (実際に踏んだ)。
- 死体は `cur_num` に数えない (死亡時に `delete_monster_idx()` が
  `decrement_current_numbers()` 済み)。ロード時も `increment_current_numbers()` は
  **呼ばない**。

#### 表示

「見る」(`l`)・ターゲットの対象に死体も入り、「〜の死体(戦利品Nつ)」と説明する (`describe_corpses()`)。
全体マップ (`M`) の自動拾い表示では死体そのものを描かず、表示の対象になる持ち物があればその品のシンボルを描く (#9964)。

`display-map.cpp` のアイテム層とモンスター層の間に死体層を挟む
(`feat_priority` はアイテム 20 / **死体 25** / モンスター 30)。
シンボルは**種族に依らず共通の `~` を、元のモンスターの色で描く**
(タイル表示の種族は色がタイル番号を表すため `TERM_L_DARK` で代用する)。

- 当初は種族の文字を暗い灰色で描いていたが、生きている個体と色しか違わず
  紛らわしかったため共通シンボルに改め、色で種族の手掛かりを残すようにした。何が倒れているかは上に乗ったときの「〜の死体がある。」で分かる。
  幻覚中はアイテムの幻覚シンボル (`image_object()`) を出す。
- `display_autopick` 指定時は死体層を飛ばし、代わりに表示の対象になる持ち物を描く。

**見つけていない死体は描かない** (Issue #10050)。`MonsterCorpse::found` が床のアイテムの `OmType::FOUND` にあたり、
同じ規則で扱う。

- 付くとき: マスが見えた (`note_spot()`) / アイテム感知 (`detect_objects_normal()`) / 啓蒙 (`wiz_lite()`) /
  死体の上に乗った。消えるとき: 記憶を失った (`wiz_dark()`)。
- 地図・「見る」・自動拾い表示 (`M`)・3D 表示は `FloorType::find_found_corpse()` か `found` で判定する。
  **プレイヤーに死体を見せる処理を足すときは `Grid::has_corpse()` ではなくこちらを使うこと。**
- ボットの `state` の `corpses` は検証用なので見つけていない死体も並べ、`found` を添える。

#### 死体に関する既知の仕様

| 項目 | 現状 |
|---|---|
| 死体の寿命 (腐敗) | **未実装**。フロアのデータと同じ寿命で、1 フロアあたり `MAX_FLOOR_CORPSES` (= 1024) 体まで積む。入れるなら `MonsterCorpse` に生成ターンを持たせて `process_world()` で消す形になる |
| 中身を取り切った死体 | **残る**。空になっても勝手には消えない (そこに倒れている事実は残る)。持ち去る・食べる・破壊すると消える |
| モンスターは死体を漁らない | `TAKE_ITEM` は床の `o_idx_list` しか見ないので、**死体の中身がモンスターに盗まれることはない** |
| 死体の上にモンスターは立てる | `Grid::corpse_idx` と `m_idx` は独立。描画はモンスター (30) が死体 (25) より手前 |
| 添字の再利用 | する。持ち去り・食事・破壊・復活で取り除いた死体の添字 (`released`) を次の死体に使う |

#### 自動検証

ボットの `state` に `corpses` (死体の添字・種族 ID・座標・所持品数) を追加してある。
以降の段の検証もこれで行う。

実測で確認済み:

| 項目 | 結果 |
|---|---|
| 死体の生成 (第 1 段) | ブルー・イーク 8 体撃破 → 死体 1 体 (当時の抽選 1/4 どおり) |
| 死体の生成 (第 2 段) | ブルー・イーク 8 体撃破 → **死体 8 体**。各死体に遺物 1〜2 個 |
| 遺物の届け先 | 撃破後の床の `MONSTER_REMAINS` が **0 個**、死体の中に計 10 個 |
| 所持品の封入 (第 3 段) | 洞窟オーク 7 体撃破 → **床の装備品の増分 0 個**、死体 7 体の中に計 **63 個** (1 体あたり 8〜10 個)。従来はこの 63 個が全て床へ散らばっていた |
| セーブ往復 (中身あり) | 死体 7 体 / 計 63 個が往復後も一致 |
| 漁る操作 (第 4 段) | 死体の上で `g` → 「洞窟オークの死体を漁りますか？」→ 骨 / ソウル / ムチ / 金属製スモール・シールド / 紙甲 / クローク / ターバン / ガントレット / 鉄鋲底の靴 の 9 品が一覧に並ぶ |
| 取り出し | 「ムチ (1d6)を死体から取り出した。」が出てパックへ入り、死体の中身が 9 → 8 個になる |
| 死体の重なり | 同一グリッドに 2 体ある状態で `g` → 「どの死体を漁りますか？ a) ブルー・イークの死体 b) 洞窟オークの死体」 |
| 略奪ペナルティ | 取り出しを続けると「亡き者の持ち物を剥いで回っているという噂が広まっている…」が出る (既存の loot-notoriety が発火) |
| ザック満杯 | 「ザックには洞窟オークの骨を入れる隙間がない。」で打ち切る |
| インシデント記録 (第 5 段) | 14 回漁る → 知識画面に「あなたはこれまで死体を14体漁り、N個の品を剥ぎ取った。」「洞窟オークの死体を14体漁った。」 |
| 名誉の低下 | 同じ 14 回で `[誉]` が **-53 → -62**。14 回ぶん丸ごと下がらないのは `chg_virtue()` が -50 境界で 1/2 の確率で頭打ちにする既存仕様のため |
| `drop_item` 偽経路のガード | ペットの洞窟オークに敵対する洞窟オークを倒させると、死体の中身は **1〜2 個 (遺物のみ)**。プレイヤーが同じ種族を倒した場合の 8〜10 個と対比でき、`discard_all_inventory()` が効いていることが確認できる |

境界条件は `src/test/monster-floor/test-monster-corpse.cpp` で検証している
(ダミー添字 0 の規約・プロファイル初期化・添字の払い出し順・同一グリッドの
チェインが新しい順・グリッド間で混ざらないこと・フロア外座標で例外を投げない
こと・`wipe_corpses()` がコンテナとグリッドの両方を切ること・上限到達時に
0 を返すこと)。
| 表示 | プレイヤーの隣のグリッドに `y` が出る (死体アイテムの `~` とは別のマス) |
| セーブ往復 (v62) | 種族 ID・座標が保持される |
| 後方互換 | v61 のセーブが新バイナリで読め、死体 0 件で始まる |
| 階移動 | ワープで死体 1 → 0 件になり、例外も出ない |

#### 残りの段 (Issue #9275)

第 6 段 = 腐敗 (死体の寿命)・ガード確認・単体テスト。

### モンスターの鱗 (`DROP_SCALE`) — Issue #1828

当初 Issue #1828 は「各ドラゴンが低確率で該当のスケイルメイルを落とす」案だったが、
**素材加工システムを見据えて方針を変更**し、「各種ドラゴンを倒すと**その鱗を死体から
剥ぎ取れる**」形にした。剥いだ鱗はいずれ加工システムでスケイルメイルの材にする。

#### データモデル

| 要素 | 内容 |
|---|---|
| ベースアイテム | id 832 「の鱗」/ `Scale~` (`ItemKindType::MONSTER_REMAINS` = tval 10, **sval 8 = `SV_SCALE`**。当初 7 にしていたが糞便 (id 763) と重複し、糞便の生成時に `generate_corpse()` が鱗を持つ種族を探し続けてフリーズしていた (#9670)。**`MONSTER_REMAINS` の sval を足す時は既存の 0〜7 と重ならないこと**)。重量 10 (0.5kg)・価値 0・**`allocations` なし** |
| 個体識別 | `ItemEntity::pval` = monrace ID。死体/骨/ソウル/血/脳/生き肝/がらくたと同じ機構 |
| 種族への割当 | モンスタードロップフラグ **`DROP_SCALE`** (`MonsterDropType`、`flags` 配列に書く) |

- **`MONSTER_REMAINS` に入れたのが要点**。`describe_corpse()` の書式 `#%` が pval の
  monrace 名を頭に付けるため、**ベースアイテム 1 個で「レッド・ドラゴンの鱗」
  「グレート・バイル・ワイアームの鱗」…と種族ごとの鱗が自動的に生まれる**。
  13 色のスケイルメイルに合わせて 13 個のベースアイテムを作る必要はなく、
  加工システムは `pval` から種族を引いて成果物を決められる (色だけでなく
  ブレス属性等でも分岐できる)。
- **ウィザードの「素材」分類 (`ItemKindType::MATERIAL` = tval 109) は使わない**。
  当該 tval の describer は `#` 置換を行わないため種族ごとの命名ができず、
  既存データは sval が重複していて `lookup_baseitem_id()` が一意に引けない。
- **`allocations` を書かないので通常のアイテム生成には一切出てこない**
  (`INSTA_ART` のベースと同じ扱い)。鱗は死体から剥ぐ以外に入手経路が無い。
- 価値 0 は死体/骨と揃えたもの。**売って稼ぐ経路を作らない**ためで、
  加工システム導入時に見直す余地がある。
- `DROP_SCALE` は `wr_FlagGroup()` (バイト数前置) で保存される思い出フラグ側にも
  乗るため、**セーブデータバージョンの更新は不要**。

#### 剥ぎ取れる枚数 (`calc_scale_drop_number`)

`store_monster_remains()` (`src/monster-floor/monster-death.cpp`) が死体/骨/ソウル/
がらくたと同じ経路で**死体の所持品へ納める** (床へは落とさない)。枚数は 2 つの軸で決まる。

| 軸 | 式 |
|---|---|
| 種族の大きさ | `1 + monrace.level / 10` 枚。本データのドラゴンは体躯と種族レベルがよく相関する (ベビー Lv9〜 / ヤング Lv25〜 / 古代 Lv38〜 / ワイアーム Lv54〜) |
| 個体の体格 | 巨大 ×3 / 大型 ×1.5 / 小型 ÷2 (`one_monster_placer.cpp` が生成時に付けるフラグ)。**ユニークには体格フラグが付かない**ので種族レベルぶんのみ |

上限 99 枚・下限 1 枚。調整は `calc_scale_drop_number()` の 4 定数で行う。
実測値: ベビー・ブルー・ドラゴン (Lv9) 1 枚 / ヤング・ブルー・ドラゴン (Lv25) 3 枚 /
古代ブロンズ・ドラゴン (Lv38) 4 枚 (大型個体 6 枚・小型個体 2 枚) /
グレート・バイル・ワイアーム (Lv64) 7 枚。

- **死体を遺さない種族では鱗も得られない**。`store_monster_remains()` は
  `decide_leaving_corpse()` が真のときしか呼ばれないため、`DROP_CORPSE` /
  `DROP_SKELETON` を持たない個体に `DROP_SCALE` を書いても無効
  (闘技場・クローン体・その日のペットも同様)。
- 死体が作れなかったとき (`MAX_FLOOR_CORPSES` 到達等) は他の遺物と同じく床へ逃がす。
- `generate_corpse()` の種族抽選は**最大 10000 回で打ち切り**、条件を満たす種族が居なければ最後に引いた種族を使う (同種のデータ不整合でフリーズさせないため)。
- `OtherItemsEnchanter::generate_corpse()` の sval→フラグ対応表にも
  `SV_SCALE` → `DROP_SCALE` を登録済。通常生成はしないが、ウィザードの
  アイテム生成等でこの経路を通ったときに鱗を持たない種族が選ばれないようにするため。

#### 付与済み: ドラゴン 100 種

`DRAGON` 種族フラグを持ち、かつ `DROP_CORPSE` / `DROP_SKELETON` を持つ 107 種から、
**鱗を持たない 7 種を除いた 100 種**に `DROP_SCALE` を付与した。

| 除外した 7 種 | 理由 (解説文) |
|---|---|
| 941 骸骨ドラゴン | 「ドラゴンの**骸骨**だ」= 骨のみ (`DROP_SKELETON`) |
| 1048 石ドラゴン | 「全身が**石**でできた」 |
| 1049 鋼鉄ドラゴン | 「全身が**鋼鉄**でできた」 |
| 2202 ドラゴン・エンジン『レイモス』 | 「**機械**のドラゴン」(`NONLIVING`) |
| 576 炎の使者 | 「**短い毛皮**からあらゆる…」= 毛皮 |
| 1651 龍魂『サルカン・ヴォル』 | 人のプレインズウォーカー (`HUMAN` / `HUMANOID`) |
| 929 巨大サイバーワイアーム天使悪魔リッチ | 「何が何だか分からない」(`HUMANOID`) |

- **判定基準は「その個体の体表が鱗か」**。`DRAGON` フラグ一括ではない。
- `DRAGON` フラグを持つが死体を遺さない 14 種 (シャドウ・ドレイク / ドラコリッチ /
  幽体ワイアーム 等) には書いていない。上記のとおり書いても無効なため。
- **トカゲ (`R`) ・蛇 (`J`) ・魚 (`l`) 等の鱗を持つ非ドラゴンは今回対象外**。
  同じ `DROP_SCALE` を足すだけで鱗が取れるようになるので、拡げる余地がある。
- **バランスへの影響はほぼ無い**。鱗は価値 0・AC 0 の素材で、装備もできず
  (`wield_slot()` が `-1`)、重量 0.5kg/枚なので荷重も軽微。加工システムが入るまでは
  「集められるが使えない素材」として溜まる。

#### 検証 (実機)

| 項目 | 結果 |
|---|---|
| 死体の中に入ること | ベビー・ブルー・ドラゴンの死体を漁ると `d) ベビー・ブルー・ドラゴンの鱗` が一覧に並ぶ |
| 種族ごとの命名 | 「ヤング・ブルー・ドラゴンの鱗」「古代ブロンズ・ドラゴンの鱗」「グレート・バイル・ワイアームの鱗」と pval から自動生成される |
| 枚数のスケール | 上記実測値のとおり。体格フラグ付き個体で ×1.5 / ÷2 も確認 |
| 取り出し | 「3つの ヤング・ブルー・ドラゴンの鱗を取り出した。」でパックへ入り、重量 1.5 kg |
| 除外種族 | 骸骨ドラゴンの死体には骨のみで鱗は無い |
| 非ドラゴン | 洞窟オークの死体にも鱗は無い |
| 新トークンの読込 | `DROP_SCALE` と新ベースアイテムを含むデータでゲームが正常起動する (読込エラーなし) |

- **検証上の注意**: ヘッドレス検証用の `lib` を**リポジトリの `lib/edit` から
  コピーし直すこと**。スクラッチパッド側の `lib` は実体のコピーなので、
  JSON を編集してもそのままでは反映されず「鱗が出ない」と誤認する (実際に踏んだ)。
- **検証上の注意 2**: 死体選択プロンプト「どの死体を漁りますか？」は
  単体プロンプト「〜を漁りますか？」を**部分文字列として含む**。ボットで
  判定するときは「どの死体」を先に見ること (これを取り違えて中身の一覧ではなく
  死体の一覧を読んでいた)。

### 魔道具を砕く魔力暴発 (`shatter_magic_device`) — Issue #1770

クラシック D&D の「ファイナル・ストライク」を着想に、**自ら `k` コマンドで
魔道具 (杖 / 魔法棒 / ロッド) を壊すと、溜めていた魔力が暴走して
プレイヤーを中心に魔力 (MANA) のボールが生じ、術者自身も一部を被る**ようにした。
実装は `src/object/magic-device-shatter.{h,cpp}`、発火点は
`exe_destroy_item()` (`src/cmd-item/cmd-destroy.cpp`) の末尾 1 箇所。

```cpp
bool shatter_magic_device(CreatureEntity &creature, const ItemEntity &item, int amount);
```

- **対象は `BaseitemKey::can_recharge()` が真の 3 種** (`STAFF` / `WAND` / `ROD`)。
  それ以外のアイテムを壊しても何も起きない。
- **自動破壊 (autopick の「破壊」設定) では暴発しない**。本効果は
  `do_cmd_destroy()` 経路だけに入れてあり、`autopick-destroyer.cpp` は通らない。
  「自分からコマンドで壊した場合」という意味論を保つため。
- 魔力ボールは `PROJECT_GRID | PROJECT_ITEM | PROJECT_KILL | PROJECT_JUMP` で
  プレイヤーの足下に直に生じる (`PROJECT_PLAYER` は立てない)。**自傷は
  ボールの巻き込みではなく別途 `take_hit(DAMAGE_NOESCAPE)`** で与えるので、
  威力と自傷量を独立に調整できる。`spells-random.cpp` の
  「純粋な魔力の次元への扉」と同じ構えにしてある。
- 暴発は**アイテムを消した後**に起こす (自傷でプレイヤーが死ぬ場合があるため
  `exe_destroy_item()` の最後)。残り回数は `reduce_charges()` より**前**に
  控えた複製から読む。

#### 威力と自傷量

| 値 | 式 |
|---|---|
| 魔力ボールの威力 | `生成レベル × (5 + 残り回数) / 5`。下限 1・上限 500 |
| 自傷量 | 魔力ボールの威力 ÷ 3 (下限 1) |
| 半径 | `2 + 生成レベル / 50` (= 2〜4) |

- **「生成レベル」はそのベースアイテムの `level`** (`get_baseitem_level()`)。
  ダンジョン階層ではない (`ItemEntity` は生成階を保持しないため)。
- **魔力が尽きていても生成レベルぶんの土台 (係数 5) は暴発する**。深層の魔道具は
  空でも危険、という表現。
- 上限 500 は魔法棒を大量に重ねて壊した場合の暴走止め。調整は
  `magic-device-shatter.cpp` の匿名 namespace の 6 定数で行う。

#### 残り回数の数え方 (`count_device_remaining_charges`)

3 種で回数の持ち方が違うため個別に数える。

| 種別 | 残り回数 |
|---|---|
| 杖 (`STAFF`) | `pval` は **1 本あたり**の回数。壊す本数倍する |
| 魔法棒 (`WAND`) | `pval` は **スタック全体**の回数。`reduce_charges()` と同じ按分で壊すぶんを取る |
| ロッド (`ROD`) | 回数ではなく `timeout` の充填待ちで管理される。**充填済み (すぐ使える) 本数**を 1 回ぶんと数える |

- ロッドはどの個体が充填中かをゲーム側も区別しないので、壊す本数のうち
  **充填済みを優先して割り当てる** (プレイヤーに有利な読み)。
  充填中のロッドを壊すと残り回数 0 = 生成レベルぶんの土台だけになる。

#### 建物の中では魔道具を壊せない

`do_cmd_destroy()` は**店・我が家・博物館の画面からも呼ばれる**
(`store-key-processor.cpp`)。そこで暴発すると店の画面の上に魔力ボールを
撃ち込むことになり、巻き込まれて死ぬと店の画面を抱えたまま死亡処理へ入って
しまう。そのため `do_cmd_destroy(creature, in_building)` に**建物内フラグ**を
足し、建物の中で魔道具を選んだ場合は

```
建物の中で魔力の嵐の杖を砕くわけにはいかない。
```

と断って破壊自体を行わない (ターンも消費しない)。魔道具以外は従来どおり
建物の中でも壊せる。

#### 実測値

| 魔道具 | 生成レベル | 残り回数 | 威力 | 半径 | 自傷 |
|---|---|---|---|---|---|
| 賢者の杖 | 100 | 5 | 200 | 4 | 66 |
| 魔力の嵐の杖 | 85 | 5 | 170 | 3 | 56 |
| ロケットの魔法棒 | 75 | 3 | 120 | 3 | 40 |
| 壊滅のロッド (充填済) | 100 | 1 | 120 | 4 | 40 |
| 壊滅のロッド (充填中) | 100 | 0 | 100 | 4 | 33 |
| 財宝感知の杖 | 5 | 17 | 22 | 2 | 7 |
| 悪臭雲の魔法棒 | 5 | 9 | 14 | 2 | 4 |

深層の魔道具を砕けば周囲を薙ぎ払える代わりに自分も大きく削れ、浅い階の
魔道具はほぼ無害、という分布になる。巻物・光源・薬を壊しても暴発しないことも
確認済み。

- **検証上の注意**: 自傷量を HP の差分で測ると**同じターンの自然回復が混ざる**ため
  式どおりの値にならない (満タンなら差分 = 自傷量、そうでなければ小さく出る)。
  上表の自傷量は式から算出した値で、実測では `賢者の杖` (満タンから) と
  充填中ロッドのケースが式と一致することを確認した。
- **検証上の注意 2**: セーブデータの設定によっては**ローグ風キー配置**が
  有効で、破壊コマンドは `k` ではなく `^D` (`\x04`) になる
  (`lib/pref/pref-key.prf` の `A:k` → `C:1:^D`)。`k` を送ると北へ歩くだけなので
  「コマンドが効かない」と誤認する。

境界条件は `src/test/object/test-magic-device-shatter.cpp` で検証している
(残り回数・生成レベルについての単調性、下限 1 と上限 500 での飽和、
自傷量が常に威力より小さいこと、半径の段差)。

### 下北沢の出現条件 (`monster_flags`)

下北沢 (21) は `NASTY` (クッソ汚い) か `HOMO_SEXUAL` を持つ種族に絞る (`flags_mode: "OR"`、それ以外は重み 2%)。

- **`MALE` や `monster_symbols` を足さないこと**。OR なので 1 つでも広い条件があると、ほぼ半数の種族が合ってしまい偏りが消える
  (以前は `MALE` と `p` `h` `H` `g` があり、狙いの種族は実測で約 1 割だった。現在は 7〜8 割)。
- 女性で `HOMO_SEXUAL` の種族は全て `NASTY` も持つので、「男性かつ同性愛」の複合条件は要らない。
- 詰所 (pit) の種類 `GAY` / `LES` は `pit` に書ける。`LES` は現状、入る種族が無いので部屋は作られない。
- 百合天国☆ (22) は `FEMALE` だけに絞る (重みは同じ 2%)。`NASTY` / `HOMO_SEXUAL` は大半が男性の種族なので足さないこと
  (女性の同性愛者は 11 種族だけで、いずれも `FEMALE` で拾える)。

### 砂漠・雪原の出現条件 (`monster_flags`)

砂漠 (27) は火炎、雪原 (28) は冷気の耐性・免疫を持つ種族 (`IM_*` / `RES_*`) に寄せる (`flags_mode: "OR"`、それ以外は重み 5%)。
OR なので、`ANIMAL` 等の広い条件を足すと偏りが薄れる (以前は `ANIMAL` だけで、耐性持ちは 1 割前後だった)。
浅い階は耐性持ちの種族が少ないので、重みは下北沢 (2%) より緩めてある。

### 人工物のダンジョン (`ARTIFICIAL`) と整った水路 — Issue #1960

#### 「人工物」を表すダンジョンフラグ (`ARTIFICIAL`)

ダンジョンフラグ **`ARTIFICIAL`** (`src/dungeon/dungeon-flag-types.h`) は
**そのダンジョンが何者かの手で造られた構造物であること**を表す意味論的なフラグ。
城・塔・施設・迷宮・市街が該当し、自然の洞窟・森・火山とは区別する。
判定は `DungeonDefinition::is_artificial()`。

```jsonc
"flags": ["ARENA", "NO_CAVE", ..., "WATER_RIVER", "ARTIFICIAL"],
```

- **`NO_CAVE` とは別概念**。`NO_CAVE` は「洞窟・洞穴部屋を生成しない」という
  生成アルゴリズムの指定で、`ARTIFICIAL` は「その場所が人工物である」という
  設定そのもの。現状の実データでは `NO_CAVE` の 6 ダンジョンが全て
  `ARTIFICIAL` でもあるが、迷宮系 2 つは `NO_CAVE` を持たない。
- **現状の効果は下記「整った水路」のみ**。人工物であることから導ける挙動
  (苔・樹木を生やさない、常時照明、落石の有無等) を今後足す際はこのフラグを
  起点にする。

**付与済み: 8 ダンジョン。**

| id | ダンジョン | 根拠 |
|---|---|---|
| 4 | 迷宮 | 「恐るべき奇妙な迷宮」= 造られた迷路 |
| 12 | 城 | 城館 |
| 20 | ガラスの城 | 城館 |
| 21 | 下北沢 | 市街 |
| 22 | 百合天国☆ | 「43名くらいで集まって出来た…企画空間」= 人の手で出来た空間 |
| 24 | 聖杯の迷宮 | 聖杯が生み出した迷宮 |
| 29 | GOLAN本部 | 軍事施設 |
| 30 | ドルアーガの塔 | 塔 |

- **鉱山 (3 モリア / 15 金鉱 / 31 モリヤの鉱山) は対象外**にした。掘られた穴
  ではあるが構造物ではなく、水も湧水・浸水と解釈できるため。これらを
  `ARTIFICIAL` にすると川が整った水路に変わる (3 つとも `WATER_RIVER` 持ち)
  ので、入れるならバランス変更として扱うこと。
- **ソープロ農場 (25) も対象外**。「農場」なので用水路は似合うが、
  `CAVERN` / `NO_ROOM` の洞窟的生成であり `WATER_RIVER` も持つため、
  入れると川の形が変わる。候補として残してある。

#### 整った水路の生成

`add_river()` は再帰フラクタル (`recursive_river()`) で自然の川のように曲がりくねった
水地形を掘るが、**人工物のダンジョンでは「人工の堀・用水路のように整った」水地形**を
掘る。判定は `DungeonDefinition::has_artificial_river()`:

| フラグ | 意味 |
|---|---|
| `ARTIFICIAL` | ダンジョン自体が人工物。当然その水利も人工なので整った水路になる |
| `ARTIFICIAL_RIVER` | **ダンジョン自体は自然物だが水利だけ人工** (洞窟に通された水道等) の単独指定用。現状の実データに使用例は無い |

どちらか一方でも立っていれば整った水路になる。両方無いダンジョンは完全に従来どおり。

#### 生成アルゴリズム (`straight_river` / `carve_canal_segment`)

実装は `src/floor/floor-streams.cpp`。`add_river()` が起点 (外周上の 1 点) と
終点 (フロア中央寄りの 1 点) を決めるところまでは従来と共通で、その 2 点を
結ぶ掘り方だけを差し替える。

| | 自然の川 (`recursive_river`) | 人工の水路 (`straight_river`) |
|---|---|---|
| 形 | 再帰的に中点を乱数でずらす蛇行。50 分の 1 で分岐もする | **直角に 1 回だけ折れる L 字**。縦横どちらを先に通すかだけ無作為 |
| 幅 | `rand_spread(width, 1)` でマスごとに揺れる | **一定**。深い部分が `2 * width + 1` マス、その外側 1 マスが浅い縁 |
| 乱数 | 多用する | **L 字の向き (`one_in_(2)`) 以外は一切使わない** |

- 幅の抽選 (`wid = randint1(2)`) は両者共通なので、**違いは形だけ**。
- **起点が外周、終点が内部なので L 字は行き止まりの水路**になり、1 本では
  フロアを分断しない。複数本が交差すると格子状の水路網になり、城の水利らしく見える。
- 1 マス分の加工 (PERMANENT 回避 / `mimic` クリア / 溶岩の `CAVE_GLOW` /
  `CAVE_NO_TELEPORT_DEST`) は共通ヘルパ `carve_water_grid()` に切り出した。
  **`recursive_river()` 側の乱数消費順は変えていない** (範囲判定・既設判定・
  `rand_spread()` は呼出側に残し、ヘルパは乱数を使わない) ため、
  フラグの無いダンジョンの生成結果は 1 マスも変わらない。
- 既に深い/浅い水になっているマスは従来同様スキップするので、**水路が交差した
  箇所には前の水路の浅い縁が 1 マス残る** (水門のような継ぎ目に見える)。

#### 水地形を与えたのは 3 ダンジョンだけ

`ARTIFICIAL` を付けただけでは水路は生じない。`add_river()` は
`decide_river_terrains()` が川の地形を返さないと何もしないため、
**川フラグ (`WATER_RIVER` 等) を併せて持つ必要がある**。

そこで `ARTIFICIAL` の 8 つのうち**城館・施設らしい 3 つ** (12 城 /
20 ガラスの城 / 29 GOLAN本部) に `WATER_RIVER` を追加した。

- **これは意図的なバランス変更**。3 ダンジョンに**今まで無かった水地形が生まれる**
  (深い水は泳げる/浮遊できないと渡れない)。元に戻すには当該ダンジョンの
  `WATER_RIVER` を外せばよい (`ARTIFICIAL` だけ残っても
  `decide_river_terrains()` が `tl::nullopt` を返すので何も起きない)。
- 残り 5 つ (迷宮 / 下北沢 / 百合天国☆ / 聖杯の迷宮 / ドルアーガの塔) は
  川フラグを持たないので**水地形は生じない**。迷宮とドルアーガの塔は `MAZE` で
  `switch_making_floor()` が迷路生成の経路へ分岐するため、そもそも
  `add_river()` を通らない。
- **`WATERWAY` の環状水路 (`generate_circular_waterway()`) とは別機構**。
  あちらは外周に沿った環状の堀を 1/8 で作るもので、本件は `add_river()` の
  経路を差し替える。併用しても構わない。

#### 実測 (城 Lv40 / 鉄獄 Lv40、ウィザードの `m` で魔法の地図を撃って計測)

城では**水路が外周から中央へ直角に伸び、幅が一定で縁が揃う**。下図は実測の
一例 (`#` = 深い水、`.` = 浅い水)。

```
                                                   ############.
                                                   ############.
                                                   ..........##.
                                                         .#####.
 .........................................................#####.
 ########################################################.#####.
 ########################################################.#####.
 .........................................................#####.
```

同じレベル帯の鉄獄 (フラグなし) は従来どおり蛇行する。

```
                                  #...
                                 #.#....
                               ...####.....#..#.
                              ..##.#.#.###.###.#
     ...###..#### .   ... .###.##..#. . ####.###..
 ##.#.########.##.#.#.#.###.#...               .
```

- 発生頻度は `place_cave_contents()` の既存条件のまま
  (`has_river_flag() && one_in_(3) && randint1(dun_level) > 5` と、
  その後の追加ループ)。城 Lv40 の実測では 14 フロア中 7 フロアに水路が出た。
- **検証上の注意**: 水地形は**既知のマスしか `grid_map` に出ない**ので、
  計測前にウィザードの `m` (`map_area`) で魔法の地図を撃つこと。`d` (全感知) では
  地形が判明しない。

### 対向配置階段 (`POLARIZED_STAIRS`) — 雪原・砂漠の縦断型マップ

ダンジョンフラグ **`POLARIZED_STAIRS`** を立てると、そのダンジョンのフロアは
**下り階段を 4 辺のうち 1 辺へ、上り階段をその正反対の辺へ寄せて**生成される。
雪原・砂漠のような開けたマップを「端から端まで縦断する」前提の地形にするための指定。
**既存の通路配置処理には一切手を付けていない**ので、両端の階段は従来の通路網で結ばれる。

```jsonc
"flags": ["NO_ROOM", "NO_DOORS", "WATER_RIVER", "ALWAY_MAX_SIZE", "ALWAYS_LIGHT", "POLARIZED_STAIRS"],
```

#### 実装

| 要素 | 内容 |
|---|---|
| 辺の表現 | `FloorEdge` (`NORTH` / `SOUTH` / `WEST` / `EAST`、`src/floor/object-allocator.h`) |
| 辺の抽選 | `decide_polarized_stair_edge()` (`src/floor/cave-generator.cpp`)。フラグが無ければ `tl::nullopt` |
| 配置 | `alloc_stairs(..., tl::optional<FloorEdge> edge)` の第 5 引数 |

- **辺はフロアごとに `choose_random_floor_edge()` で抽選する**ので、同じダンジョンでも
  毎回向きが変わる (北→南 / 南→北 / 西→東 / 東→西 の 4 通り)。上り階段の辺は
  `get_opposite_edge()` で機械的に決まる。
- **帯の厚みは辺の長さの 1/4** (`calc_edge_band_depth()`、定数
  `STAIR_EDGE_BAND_DIVISOR = 4`)。132×132 なら外周から 33 グリッドぶん。
  「集中」の度合いはこの定数で調整する (大きくするほど狭くなる)。
- **帯は「寄せる」だけの指定で、置けなければフロア全体へ逃がす**。
  `alloc_stairs()` の候補探索は従来どおり `walls` (隣接外壁数の要求) を
  0 まで下げながら繰り返すが、それでも帯の中に候補が無い場合は
  **帯の制限を外して `walls` を初期値へ戻して再探索する**。ここで諦めると
  `make_one_floor()` が「下り階段生成に失敗」でフロアごと作り直しになるため、
  **生成失敗率を上げないことを優先した**。
- **`edge` を渡さない呼出 (フラグの無いダンジョン) のコードパスは完全に従来どおり**。
  `restricts_to_band` が最初から false なので、フィルタも分岐も通らない。
- **ポータル (`TerrainTag::PORTAL`) は寄せない**。上り / 下りの対ではないので
  「正反対の辺」という意味を持たないため、従来どおりフロア全体へ置く。
- 迷宮経路 (`switch_making_floor()` の `MAZE` 分岐) にも同じ指定を通してある
  (現在 `MAZE` と `POLARIZED_STAIRS` を併せ持つダンジョンは無い)。

#### 付与済み: 砂漠 (27) / 雪原 (28)

どちらも `NO_ROOM` + `ALWAY_MAX_SIZE` の開けた大型フロアで、部屋が無く通路だけで
構成される。従来は階段がフロア全体に散っていたため、下り階段が偶然すぐ隣にあることも
あった。

#### 実測 (砂漠 / 雪原 Lv20-30、ウィザードの `j` でワープ → `m` で魔法の地図)

階段群の**中央値の隔たり**を辺の長さで割った値:

| ダンジョン | 試行 | 隔たり |
|---|---|---|
| 砂漠 | 10 | 辺の長さの 64〜80% |
| 雪原 | 8 | 辺の長さの 64〜89% |
| 鉄獄 (フラグなし) | 4 | 13〜52% |

実例 (砂漠 132×132): 下り 8 個が `y 99-128`、上り 10 個が `y 4-31` と
南北の帯へ完全に分かれる。横向きに出た回では下り `x 2-26` / 上り `x 99-118`。
**標本の全てで階段は指定した帯の中に収まり、帯を外すフォールバックは発火しなかった**。

- フロアの再生成メッセージ (`生成やり直し`) は 8 フロアで 1 件のみ。帯の制限で
  生成失敗が増えてはいない。
- 境界条件は `src/test/floor/test-object-allocator.cpp` で検証している
  (対辺の対称性・帯の厚みの下限・各辺の境界座標・対向する帯が重ならないこと・
  極小フロアでは重なりうること)。

#### 既知の仕様: 到着時の階段は帯の外に出ることがある

**新規生成したフロアでは、プレイヤーの到着地点は `new_player_spot()` の
無作為抽選で決まり、`set_stairs()` がそのマスを戻り階段 (下りて来たなら上り階段) に
変える。** 抽選範囲はフロア全体で帯の指定を受けないため、**この 1 個は帯の外に
生まれることもあれば、偶然帯の中に入ることもある** (帯の厚みは辺の 1/4 なので
多くは外に出る)。既存の連結階段の仕組みそのままなので手を付けていないが、

- 「上り階段は必ず 1 辺に集まる」は**到着した 1 個を除く**、
- 下りて来た直後の位置は帯の中とは限らず**フロアのどこか**になる

という 2 点は仕様として残る。到着地点も上り階段側の帯へ寄せたい場合は
`new_player_spot()` に同じ辺の指定を通す必要があるが、同関数は全ダンジョン共通の
共有コードなので本対応の範囲外とした。

### ダンジョンフロアの最大サイズ (`MAX_DUNGEON_HGT` / `MAX_DUNGEON_WID`)

ダンジョンフロアの縦横の上限は、街・荒野の上限 (`MAX_HGT` / `MAX_WID` = 242) とは
**別の定数** `MAX_DUNGEON_HGT` / `MAX_DUNGEON_WID` (既定 **132**、
`src/floor/floor-base-definitions.h`) が決める。参照するのは `level_gen()`
(`src/floor/floor-generator.cpp`) のサイズ決定部と、後述の広さ評価の 2 箇所だけ。

- **`MAX_HGT` / `MAX_WID` 自体は下げられない。** `lib/edit/towns/` の街マップ 7 件
  (01_Outpost_Full / 02_Telmora / 03_Morivant / 04_Angwil / 05_Zul /
  07_NorthOkayama / 08_GOLAN) が**ちょうど 242×242 の `D:` 行**で書かれており、
  `wild.cpp` が `floor.height = MAX_HGT` / `floor.width = MAX_WID` を直接代入する。
  下げると街が切り落とされるため、ダンジョン専用の上限を別に持つ形にしてある。
- **`SCREEN_HGT` / `SCREEN_WID` (= 3) の倍数にすること。** サイズはブロック数
  (`randint1(MAX_DUNGEON_HGT / SCREEN_HGT)` 等) で抽選してから `SCREEN_*` を掛ける。
  132 なら 44 ブロックで、1 ブロック = 3 グリッド。
- **`ALWAY_MAX_SIZE` フラグ (ア ナ ル 鉄獄 / 砂漠 / 雪原 の 3 ダンジョン) と
  ゲームオプション `always_large_floor` も同じ上限に従う**ので、これらも 132×132 に
  なる。`SMALLEST` 系の下限 (`MIN_HGT_MULTIPLE` / `MIN_WID_MULTIPLE` = 15 →
  45×45) と `BEGINNER` (30 ブロック = 90×90) は据え置きで、いずれも 132 以下なので
  矛盾しない。

#### 広さ評価の分母も合わせること

`do_cmd_feeling()` (`src/cmd-io/cmd-dump.cpp`) の
`grids_rate = w * h * 100 / (MAX_DUNGEON_WID * MAX_DUNGEON_HGT)` は
**必ずダンジョン側の上限を分母にする**。`MAX_WID * MAX_HGT` のままにすると
`grids_rate` の取り得る上限がダンジョン上限の二乗比だけ下がり、
8 段階のうち**上位 4 段が永久に出なくなる**。試算:

| | 途方に暮れる | 極めて広い | 非常に広い | そこそこ広い | 少し広い | 普通 | 少し狭い | 狭い |
|---|---|---|---|---|---|---|---|---|
| 上限 240 / 分母 MAX (縮小前相当) | 0.3% | 1.0% | 0.9% | 3.0% | 5.9% | 36.9% | 42.1% | 9.9% |
| 上限 132 / 分母 MAX | **0%** | **0%** | **0%** | **0%** | 1.2% | 6.3% | 47.3% | 45.3% |
| 上限 132 / 分母 MAX_DUNGEON (現行) | 0.5% | 1.6% | 1.3% | 8.4% | 37.0% | 51.2% | 0% | 0% |

(3 行とも後述の段階分布 + 下限クランプの厳密な数え上げで、**`allow_smallest_floor`
(既定 ON) の 1/10 最小フロア分岐は除き**、`allow_largest_floor` は OFF (既定) とした。
上位 3 段が稀なのは段階分布がクソデカフロアを 1/10 に絞っているためで、分母の問題とは別。
**下限クランプで最小面積が 45×45 = 2,025 グリッドに上がるため、下 2 段
(「少し狭そうな」「狭そうな」) は現行では出ない** — 最小フロア分岐を含めても
45×45 は `grids_rate` 11 で「普通」に入るので変わらない。)

分母を合わせれば上位の段が出なくなる事故は防げる。**今後 `MAX_DUNGEON_*` を
変える際はこの分母も一緒に見ること。**

#### 部屋数・モンスター数・アイテム数の分母は `MAX_*` のまま

`room-generator.cpp` の `area_size = 100 * (h*w) / (MAX_HGT * MAX_WID)`、
`cave-generator.cpp` の `alloc_monster_num` の面積比スケール、
`object-allocator.cpp` の個数スケールは**意図的に `MAX_HGT` / `MAX_WID` 基準で
据え置いてある**。フロアが狭くなった分だけ部屋・モンスター・アイテムが比例して
減るので、**密度は不変で歩く距離だけが減る** (1 歩あたりの手応えは変わらない)。
絶対数を維持したい場合はこれらの分母を `MAX_DUNGEON_*` に変える。

#### 132 を選んだ理由 (240 → 132)

1. ランダムクエストの対象やダンジョンの主を探すのに歩く量が多すぎた。どちらも
   `floor.quest_number` の設定が**フロア生成より後** (`process_dungeon()` の
   `floor.quest_number = random_quest_id`) なので固定クエスト経路ではなく
   通常の `level_gen()` で生成され、本上限が効く。
2. 平均面積が上流 hengband に近付く。上流は `MAX_HGT` 66 × `MAX_WID` 198 /
   `SCREEN` 22×66 の 3×3 ブロックで平均 4,900 / 最大 8,712 グリッド。
   **ただしこの比較は段階分布がデッドコード (= 一様分布) だった頃のもの**で、
   段階分布を復活させた現行の理論平均は 4,072 グリッドと**上流より狭い**
   (上限 162 なら 5,094 で上流の 4,900 をやや上回る)。いずれも最小フロア分岐を
   除いた値で、既定の `allow_smallest_floor` ON では 1/10 が 45×45 になるため
   実効平均は 3,867 / 4,788 とさらに狭い。歩く量を減らすのが目的なので
   狭い側に振れたままにしてある。上限を広げたい場合は `MAX_DUNGEON_*` を
   `SCREEN_*` (= 3) の倍数で上げるだけでよく、下記の段階分布の式は
   「下限からの幅」を割る形なのでそのまま成立する。
3. **最大 vault (61×99) が置ける下限**でもある。132 なら片辺最大 129 グリッドで
   幅 99 が入るが、120 以下にすると幅 80〜99 の vault 7 件が原理的に出現しなく
   なる (`VaultDefinitions.jsonc` 全 988 件中の最大は height 61 / width 99)。

#### サイズの段階分布と抽選の下限

`level_gen()` の通常経路は**サイズの段階を 3 つ**持ち、クソデカフロアを稀にする。

| 段階 | 確率 | ブロック数の範囲 (上限 132 = 44 ブロック時) | グリッド |
|---|---|---|---|
| クソデカ (`HUGE_DUNGEON_RATE` = 1/10) | 10.0% | 15〜44 | 45〜132 |
| 大型 (`LARGE_DUNGEON_RATE` = 1/4、`LARGEST` フラグでも) | 22.5% | 15〜29 | 45〜87 |
| 通常 | 67.5% | 15〜24 | 45〜72 |

- **抽選の下限は `MIN_HGT_MULTIPLE` / `MIN_WID_MULTIPLE` (= 15 ブロック = 45 グリッド)**。
  `SMALLEST` 系・`ironman_smallest_floor` が使う値と同じで、これがこのエンジンで
  成立する最小フロアにあたる。**これを下回るフロアを抽選すると
  `generate_rooms()` が「部屋群の生成に失敗」で弾き、`generate_floor()` の
  リトライループがサイズごと振り直す**ため、プレイヤーに見える
  `生成やり直し(部屋群の生成に失敗)` が `-more-` 付きで大量に出る
  (実測で 5.30 回/フロア)。**下限は抽選の段階で入れること。**
- **再生成の頻度は上限ではなく下限で決まる**。下限クランプを入れた後は
  どの `MAX_DUNGEON_*` でも片辺 45 グリッド未満のフロアは原理的に出ないので、
  上限を上下させても再生成の嵐は再発しない (上限を上げれば部屋はより置きやすく
  なるだけ)。上限の値はあくまで「平均面積をどこに置くか」の調整項目。
- **段階ごとの上限は「下限からの幅」を 2 / 3 で割って作る**
  (`min + (limit - min) / 2` 等)。上限そのものを割ると下限を下回りうる
  (上限 132 = 44 ブロックのとき 44 / 3 = 14 < 15)。`MAX_DUNGEON_*` を
  変えたときもこの形なら壊れない。
- **ただし `MAX_DUNGEON_*` は 48 (16 ブロック) 以上を保つこと。** 45〜47 では
  `MAX_DUNGEON_* / SCREEN_*` が下限と同じ 15 ブロックになり、全段階で
  `rand_range(15, 15)` = 最大面積しか引けなくなるため、`allow_largest_floor` が
  OFF (既定) だと下記の最大面積除外ループが**無限ループになる**。44 以下では
  `rand_range` が `a >= b` で下限をそのまま返すのでループは抜けるが、
  上限を超えた 45×45 のフロアが黙って生成される。
- 最大面積 (両辺とも上限ブロック数) のフロアは `allow_largest_floor` が OFF なら
  除外し、**同じ段階の範囲で**振り直す (上流 #5423 相当)。最大面積になり得るのは
  クソデカの段階だけ。

**旧実装のデッドコード (修正済)**: 以前は段階を抽選した直後に

```cpp
bool is_first_level_area = true;
...
while (is_first_level_area || is_max_area) {   // ← true 初期化なので必ず 1 回走る
    level_height = randint1(MAX_HGT / SCREEN_HGT);   // ← 段階の結果を破棄
    ...
}
```

となっており、**`is_first_level_area` の `true` 初期化でループ本体が必ず 1 回実行され、
段階選択の結果を全範囲の一様抽選で上書きしていた**。つまり `HUGE_DUNGEON_RATE` も
`LARGE_DUNGEON_RATE` も効かず、実効分布は 1〜上限ブロックの一様分布だった
(実測で片辺が通常段階の上限を超えたフロアが 82% あり、これが証拠になった)。

#### 実測

ウィザード `j` で鉄獄のフロアを繰り返し生成し、ボットの `state` から
`floor.width` / `floor.height` を収集した。

| | 試行 | 縦 中央/平均/最大 | 横 中央/平均/最大 | 面積 中央/平均/最大 |
|---|---|---|---|---|
| 変更前 (240) | 100 | 124 / 127.1 / 240 | 112 / 117.8 / 240 | 9,517 / 15,156 / 57,600 |
| 変更後 (132) | 109 | 84 / 80.0 / 132 | 78 / 80.7 / 132 | 5,616 / 6,468 / 17,424 |
| 段階分布の復活後 | 149 | 63 / 69.7 / 132 | 60 / 69.1 / 132 | 3,600 / 4,535 / 17,424 |

**上限引き下げだけで平均面積 0.43 倍 / 最大面積 0.30 倍**、さらに段階分布を
復活させた現行で**平均 0.30 倍 (15,156 → 4,535) / 最大 0.30 倍**。
片辺が 132 を超えたフロアは 0 件。

- **実測の平均 (6,468) は理論値 (4,297) より大きい。** 理論分布は 1 ブロック
  (3 グリッド) の極小フロアも含むが、実機ではそれらが `generate_rooms()` の
  「部屋群の生成に失敗」で弾かれて**サイズごと再抽選される**ため、極小フロアが
  分布から落ちる (実測の片辺最小は 15 で、3 や 6 は 1 件も出ない)。
- **フロア生成の再試行は抽選の下限で大きく変わる**。同一上限 (132) での実測:

  | | 面積 最小/中央/最大 | 再生成/フロア | 1 回も無し | 片辺 45 未満 |
  |---|---|---|---|---|
  | 段階デッドコードあり (下限なし) | 1,683 / 4,617 / 17,424 | 1.29 | 0% | 36% |
  | 段階分布を復活・下限なし | 135 / 2,025 / 17,424 | **5.30** | 24% | 28% |
  | 段階分布を復活・下限あり (現行) | 2,025 / 3,600 / 17,424 | **0.39** | 75% | **0%** |

  下限を入れると**デッドコード時代より再試行が減る** (1.29 → 0.39)。
  上限 240 のビルドでの同一計測は取っていないため、上限引き下げ単体の増減は断定しない。
- **検証上の注意**: セーブデータには保存済みフロアの縦横がそのまま載るため、
  **ロード直後の 1 フロア目は旧バイナリ生成のサイズのまま**になる (実測で
  225×141 が 1 件混ざった)。上限の検証では 2 件目以降を数えること。

### Vault の回転・反転の禁止 (`NO_ROTATION` / `NO_REFLECTION`) — Issue #6879

Vault は生成時に `coord_trans()` で 8 通り (transno 0-7) に向きを変えて配置される。
**transno の下位 2bit が回転 (0/90/180/270 度)、上位 bit が反転 (鏡映)** を表す
(`coord_trans()` 冒頭のコメントどおり)。野獣先輩 Vault のように「元の向きのまま
出したい」個体のために、JSON `lib/edit/VaultDefinitions.jsonc` の `flags` で
変換を禁止できる (`VaultFeatureType`、`src/room/vault-flag-types.h`)。

```jsonc
"flags": ["NO_ROTATION", "NO_REFLECTION"],
```

| フラグ | 打ち消す変換 | transno への作用 |
|---|---|---|
| `NO_ROTATION` | 回転 (90/180/270 度) | 下位 2bit をクリア (`transno &= ~3`) |
| `NO_REFLECTION` | 反転 (鏡映) | 上位 bit をクリア (`transno &= ~4`) |

- **2 軸は独立**。`NO_REFLECTION` だけなら回転 (格納に合わせた 90/270 度回転を含む)
  は許し鏡映のみ禁止、両方指定すれば transno 0 固定で**作者が描いた向きのまま**出る。
- 適用は `build_fixed_room()` のランダム変換選定の 1 箇所に集約した共通ヘルパ
  `restrict_vault_transformation(flags, transno)` (`src/room/rooms-vault.{h,cpp}`)。
  町定義マップで transno を明示する荒野の町 vault (`wild.cpp`) や、ウィザードの
  Vault 生成 (transno 0 固定) は元からランダム変換しないので対象外。
- **`NO_ROTATION` の意味を「回転のみ禁止」に正した** (従来は transno=0 で反転も
  巻き込んで禁止していた)。唯一の使用個体 `BigYajue` (id 212, 野獣先輩) は従来の
  完全ロックを保つため `["NO_ROTATION", "NO_REFLECTION"]` の両指定へ移行済み。
- トークン登録は `src/definitions-reader/vault-info-tokens-table.h`、スキーマは
  `schema/VaultDefinitions.schema.json` の `flags` enum。境界は
  `src/test/room/test-vault-transformation.cpp` で検証している (フラグ無しは全 transno
  不変 / `NO_ROTATION` は下位 2bit のみ / `NO_REFLECTION` は上位 bit のみ /
  両方で常に 0)。

### 階の雰囲気での宿敵の方角表示 (`report_nemesis_direction`)

`Ctrl-F` の「階の雰囲気」(`do_cmd_feeling()`、`src/cmd-io/cmd-dump.cpp`) の末尾で、
この階に**宿敵**がいるとき **16 方位**でその方角を伝える。

```
そこそこに広そうなフロアだ。
悪い予感がする...
宿敵の気配を南東の方角に感じる！
```

- **「宿敵」の定義は 2 種だけ** (`collect_nemesis_monrace_ids()`):

  | 対象 | 判定 |
  |---|---|
  | ランダムクエストの討伐対象 | `floor.get_random_quest_id()` → `quest.r_idx` |
  | ダンジョンの主 | `dungeon.final_guardian` (`has_guardian()` が真のとき) |

  **`MonsterMiscType::QUESTOR` フラグでは判定しない。** 同フラグは
  丘オークの隊長『ゴルフィンブール』/ アンバーの王『オベロン』/
  『混沌のサーペント』/ アナル地獄賞受賞者『リッキー』の 4 種族が**データ側で
  常時持っており**、クエストと無関係な文脈でも真になるため。
  2 つの対象が同一種族になる場合は `std::find` で重複を除く。
- **表示条件は「階の雰囲気が判明していること」** (`DungeonFeeling::get_feeling() != 0`)。
  雰囲気 0 は「この階の雰囲気を感じとれなかった...」= 未判明なので、そのときは出さない。
  雰囲気は `update_dungeon_feeling()` が探索ターンの蓄積で確定させる
  (`cheat_xtra` 有効時は待ち時間なしで即確定するので検証に使える)。
- **視認・感知していない個体も対象**。広いフロアでランダムクエストの対象や
  ダンジョンの主を探し回る手間を減らすのが狙いなので、
  `find_nearest_creature()` を `require_projectable = false` (既定) で呼ぶ。
  ペットに付いた個体は宿敵ではないので `is_pet()` で除く。
- 同じ種族が複数いる場合 (討伐数が求められるランダムクエスト等) は**最寄りの 1 体だけ**を
  伝える。2 種とも居る場合は種族ごとに 1 行ずつ出る。
- **深度は条件にしていない。** ダンジョンの主は本来 `dun_level == dungeon.maxdepth` に
  しか湧かないが、判定は `r_idx` の一致だけで行うので、何らかの経路でそれ以外の階に
  居る場合も正しく方角を伝える。

#### 16 方位のユーティリティ (`src/util/compass-direction.{h,cpp}`)

方角名は再利用可能な形で切り出してある。

| API | 内容 |
|---|---|
| `calc_compass_direction_index(const Pos2DVec &)` | 北を 0 とした時計回りの添字 (0〜15) |
| `describe_compass_direction(const Pos2DVec &)` | 対応する方位名 (`北` / `北北東` / …) |

- **フロア座標系は y が南へ正、x が東へ正**なので、北成分は `-vec.y`。
  `atan2(東成分, 北成分)` で北を 0 とした時計回りの角度になる。
- 円周率は `<numbers>` が CI の 4 コンパイラで揃っている保証が無いため**リテラルで置く**。
  表示文字列を決めるだけでゲーム状態や乱数列には影響しないので、整数演算に落とさず
  `std::atan2` + `std::lround` をそのまま使っている。
- 呼出側は `vec` が原点のケースを弾くこと (添字 0 = 北を返すが方角として意味を持たない)。
- 境界条件は `src/test/util/test-compass-direction.cpp` で検証している
  (8 方向 / 隣接 1 マスの 8 方向 / 中間方位 8 種 / 41×41 の全探索で添字が 0〜15 に
  収まること / 8 方向の名称が互いに異なること)。**名称そのものは言語ビルドで変わるため
  アサートせず、添字で検証する。**

#### 実測

| 確認項目 | 結果 |
|---|---|
| 雰囲気が未判明 (0) のとき | 表示されない (鉄獄 Lv60 / feeling 0) |
| 主がいて雰囲気が判明済みのとき | 「宿敵の気配を南東の方角に感じる！」が出る |
| **視認・感知していない個体** | 出る (`visible_monsters` に居ないのに方角が出た) |
| 方角と実座標の一致 | `dy=+1 dx=+1` → 南東 / `dy=-1 dx=-1` → 北西 (両軸の符号を確認) |

- **検証上の注意 1**: ウィザードの `j` (指定ダンジョン階ワープ) の階層入力は
  **ダンジョンごとの階層範囲に拘束される** (火山なら「50から60の間で指定して下さい。」)。
  範囲外を入れると warp 自体が失敗して前のフロアに留まるため、ループで回す検証では
  毎回ダンジョンの範囲を確認すること。
- **検証上の注意 2**: `msg_print` は `-more-` 待ちになるとメッセージ履歴へ未反映のまま
  止まる。ボットで確認する場合は `^F` の後に Enter を数回送って `-more-` を消化してから
  履歴を読むこと (これを忘れて「表示されない」と誤認した)。
- **検証上の注意 3**: 主はいずれも UNIQUE なので、**一度倒すと同じセーブでは二度と
  召喚できない**。モンスター同士の戦闘で死ぬこともあるため、検証中に突然召喚できなく
  なったら討伐済みを疑うこと。

### モンスターのパーティ編成 (`lib/edit/CreatureParty.jsonc`)

「決まった顔ぶれの一団をまとめてフロアへ配置する」データ駆動の機構。
`escorts` (特定種族の護衛) や `FRIENDS` (同種の群れ) と違い、**種族の異なる
複数の monrace を 1 つの集団として定義**できる。

```jsonc
{
  "id": 4,
  "name": { "ja": "オークの斥候隊", "en": "Orc Scouts" },
  "tag": "ORC_SCOUTS",
  "min_level": 7,
  "max_level": 30,
  "rarity": 2,
  "allow_unique": false,
  "members": [
    { "monrace_id": 126, "count_dice": "1d3", "probability": 100 },
    { "monrace_id": 149, "count_dice": "1d3", "probability": 100 },
    { "monrace_id": 162, "count_dice": "1d1", "probability": 60  },
  ],
},
```

| キー | 意味 |
|---|---|
| `min_level` / `max_level` | 出現階層の範囲 (inclusive)。`Range(0, 999)` |
| `rarity` | 希少度。**小さいほど出やすい**。`Range(1, 255)` |
| `allow_unique` | false なら UNIQUE メンバーを生成しない。**任意キー**で既定 false (実データの 15 件は全て明示 false) |
| `alliance` | パーティが属するアライアンスのタグ。**任意キー**で既定は無所属 (`AllianceType::NONE`)。指定するとメンバー全員がそのアライアンスへ同化する (後述) |
| `members[].monrace_id` | メンバーの monrace ID |
| `members[].count_dice` | 生成数のダイス (`"1d3"` 等)。メンバーごとに毎回振る |
| `members[].probability` | そのメンバーを生成する確率 [%] (`randint1(100) <= probability`)。範囲 `0〜100` |

- スキーマは `schema/CreatureParty.schema.json`。読込は
  `src/definitions-reader/party-reader.cpp` で、`id` は**非減少順**でなければ
  読込時エラー (`NON_SEQUENTIAL_RECORDS`)。
- 実装は `src/system/creature-party/creature-party-{definition,list}.{h,cpp}` と
  `src/monster-floor/party-generator.cpp`。初期化は
  `src/main/info-initializer.cpp` の `init_json("CreatureParty.jsonc", "parties", ...)`。
- **`max_level < min_level` は読込時に弾かれない** (`max_level` も `Range(0, 999)`
  としか検査しない)。逆転させると `can_generate()` が常に false になり、
  そのパーティは**黙って出なくなる**ので注意。

#### 発火条件と抽選

発火点は `allocate_dungeon_data()` (`src/floor/cave-generator.cpp`) の
モンスター配置ループ 1 枠ごとに **`one_in_(30)`**。当たったら
`alloc_creature_party()` を試み、**成功すれば通常のモンスター生成を飛ばし、
失敗すれば `alloc_monster()` へフォールバック**する (枠が無駄にならない)。

抽選は `ProbabilityTable<int>` で行い、**重みは `rarity` の逆数に比例**する:

```cpp
party_table.entry_item(party_id, std::max(1, PARTY_RARITY_WEIGHT_BASE / party.rarity));
```

- `PARTY_RARITY_WEIGHT_BASE = 100` は **monrace の出現テーブルと同じ換算式**
  (`monrace-allocation.cpp` の `100 / rarity`) に揃えたもの。
- **`std::max(1, ...)` の下限は必須**。`ProbabilityTable::entry_item()` は
  `prob <= 0` のエントリを**黙って登録しない**ため、下限が無いと
  schema 上限の `rarity 101` 以上が候補から消える。
- **「パーティを出さない」仮想候補 (`NO_PARTY_ID = -1`, 重み
  `PARTY_NO_SELECTION_WEIGHT = 100`) を抽選に混ぜている**。これが無いと
  `rarity` は**候補同士の相対確率にしか効かず**、その階層の候補が希少な
  パーティ 1 件だけの場合に rarity を無視して必ず出てしまう。この仮想候補
  (rarity 1 のパーティ 1 件と同じ重み) のおかげで rarity が**絶対的な
  出現率**にも効く。パーティ全体の頻度を上げ下げしたい場合はこの値を
  調整する (小さくするほど出やすい)。
- 仮想候補が当たったら `false` を返すので、呼出側は通常のモンスター生成へ
  フォールバックする。
- 1 体も配置できなかった場合 (`mon_scatter()` が全滅等) も `false`。

配置は `mon_scatter(creature, monrace_id, pos_center, 5)` で**中心から半径 5 の
範囲へ散開**し、`place_specific_monster(..., PM_ALLOW_SLEEP)` で置く
(通常のフロア配置と同じく眠っている個体も出る)。

**中心座標は `Pos2D(randint0(floor.height), randint0(floor.width))` の完全な
無作為点**で、床グリッドである保証は無い。岩盤の中が引かれると
`mon_scatter()` が空き地を見つけられず 1 体も置けないため、抽選に当たっても
パーティが出ないことがある (その場合は通常のモンスター生成へ落ちる)。
上表の出現率はこの取りこぼしを含まない上限値。

**実測値** (鉄獄 20 階を 12 フロア生成、`cheat_hear` で計測): **6 件 /
12 フロア = 0.50 件/フロア**。葦名の足軽衆 (1 体) / GOLAN小隊 (2) /
初期パーティ (7) / 狼の群れ (5) / 忍群 (3) / ナーガの巣 (3) が出現した。
下表の計算値 (枠あたり 2.6%、フロアあたり約 1 件) より低いのは、
抽選に当たっても `mon_scatter()` がメンバーを置けず取りこぼす分があるため。

**実データでの出現率** (全パーティ合算):

| 階層 | 候補数 | 重み合計 | 当該枠で出る確率 | 枠あたり (1/30 込み) |
|---|---|---|---|---|
| 1 | 2 | 83 | 45% | 1.5% |
| 10 | 6 | 211 | 68% | 2.3% |
| 20 | 11 | 324 | 76% | 2.6% |
| 40 | 7 | 135 | 57% | 1.9% |
| 60 | 3 | 33 | 25% | 0.8% |
| 100 | 2 | 19 | 16% | 0.5% |
| 127 | 1 | 8 | 7% | 0.3% |

#### ダンジョンの生成モンスターバイアスへの追従 (#9598)

パーティ抽選は、**ダンジョンの生成モンスターバイアス (`DungeonMode` / `r_chars` /
各種モンスターフラグ) に従う**。以前はレベルと `rarity` だけで選んでおり、例えば
不死系にバイアスのかかったダンジョンでもオークのパーティが素で湧いていた。

- 通常の個体生成 (`prepare_monrace_allocation`) は、バイアスに合わない種族の重みを
  `dungeon.normal_monster_rate`% に減らす (`restrict_monster_to_dungeon()` →
  `update_prob2()`)。パーティにも**同じ扱い**を適用する。
- 判定は `is_monrace_on_dungeon_bias(dungeon, floor_level, monrace_id)`
  (`restrict_monster_to_dungeon()` の公開ラッパ、`monster-util.{h,cpp}`)。
  **パーティは一団なので、メンバーが 1 体でもバイアス外なら
  パーティ全体をバイアス外**とみなす (`does_party_fit_dungeon_bias()`、全メンバー適合判定)。
- 重み補正は `calc_party_dungeon_bias_weight(rarity_weight, fits, normal_monster_rate)`
  (`party-generator.h`、純粋関数)。合致なら不変、非合致なら `normal_monster_rate`% に
  減らし、0 なら候補から除外する。
- **既定の `normal_monster_rate` は 0** なので、バイアスを持つダンジョン
  (`DungeonMode` が `NONE` 以外) では**バイアス外のパーティは生成されなくなる**。
  バイアスの無いダンジョン (`DungeonMode::NONE`、大半) では
  `is_monrace_on_dungeon_bias()` が常に真なので**全パーティがそのまま候補になり挙動は不変**。
- ガードは個体生成と同じく **地下かつランダムクエスト中でない**とき
  (`floor.is_underground() && !in_random_quest`) のみ。生成処理中なので
  ダンジョン定義は `floor.get_generated_dungeon_definition()` を使う。
- 純粋関数 `calc_party_dungeon_bias_weight()` の境界 (合致で不変・レート 0 で除外・
  比例・単調性) は `src/test/monster-floor/test-party-generator.cpp` で検証。

#### レベル帯別のパーティデータ (15 件)

当初は `NOVICE_PARTY` 1 件のみ (しかも `max_level: 127` で全階層に出て、
`rarity: 6` が実質効かない状態) だった。レベル帯を分けて 15 件に拡張し、
`max_level` も帯に合わせて絞ってある。

| id | パーティ | Lv | rarity | メンバー (Lv) |
|---|---|---|---|---|
| 1 | 初期パーティ | 1-20 | 3 | 見習戦士 / 見習プリースト / 見習盗賊 / 見習メイジ (各 2) |
| 2 | コボルドの群れ | 1-22 | 2 | スモール・コボルド (1) / コボルド (3) / ラージ・コボルド (5) |
| 3 | ナーガの巣 | 3-26 | 5 | ブラック (3) / グリーン (5) / レッド (7) / ダーク・ナーガ (15) |
| 4 | オークの斥候隊 | 7-30 | 2 | 洞窟オーク (7) / 丘オーク (8) / オーク・シャーマン (9) |
| 5 | 葦名の足軽衆 | 8-32 | 4 | 葦名の足軽 (8) / 葦名流門弟 (17) |
| 6 | 狼の群れ | 10-32 | 3 | 狼 (10) / 白狼 (12) |
| 7 | オーガの徒党 | 13-40 | 4 | オーガ (13) / ブラック・オーガ (15) / オーガ戦士 (21) / オーガ・メイジ (27) |
| 8 | オークの精鋭部隊 | 14-42 | 3 | ブラック・オーク (13) / オークの弩弓隊 (14) / ハーフオーク (15) / オーク・キャプテン (16) |
| 9 | GOLAN小隊 | 16-45 | 6 | GOLAN兵 (16) / GOLAN将校 (22) / GOLANのレッドベレー (25) |
| 10 | トロルの群れ | 17-48 | 4 | 森トロル (17) / 岩トロル (25) / トロル・プリースト (25) / 洞窟トロル (33) |
| 11 | 忍群 | 20-55 | 7 | ノービス・ニンジャ (20) / ニンジャ (30) / ニンジャマスター (45) |
| 12 | 虎眼流道場 | 26-60 | 8 | 虎眼流門弟 (26) / 虎眼流皆伝者 (35) |
| 13 | 竜の一党 | 33-75 | 10 | ホワイト / ブルー / グリーン / ブラック (各 33) / レッド・ドラゴン (34) |
| 14 | デーモン軍団 | 42-100 | 9 | シャドウ・デーモン (42) / ニカデーモン (50) / デーモン・クイルスルグ (51) |
| 15 | 古竜の群れ | 64-127 | 12 | グレート・バイル / ストーム / アイス / ヴェノム・ワイアーム (各 64) |

- **全パーティが `allow_unique: false`**。メンバーに UNIQUE は 1 体も
  含まれていないので、このフラグは将来 UNIQUE を混ぜる場合の保険。
- **GOLAN小隊 / 忍群 / 虎眼流道場は既存の独自仕様と噛み合う**。GOLAN の 3 体は
  いずれも制服 (軍服・軍帽・赤いベレー帽) を `equip_kind` で持ち、忍群の 3 体は
  全て `NINJA`、虎眼流の 2 体は全て `SAMURAI` フラグを持つため、役割装備
  (忍者刀・脇差し / カタナ・薙刀・鉄棒) で一団としての見た目が揃う。
- **`min_level` は概ねメンバー最低レベルに合わせてある** (15 件のうち 13 件は
  一致。id 1 は旧データの `min_level: 1` を踏襲、id 8 は 14 でメンバー最低 13 より
  1 深い)。**`max_level` は帯が重なるよう手で置いた値**で、どの階層にも
  2 件以上の候補が残るようにしてある (上表の出現率を参照)。
- **`max_level` を切るのはそのパーティが深層で出続けないようにするため**。
  旧 `NOVICE_PARTY` は `max_level: 127` だったので、見習冒険者の一団が
  Lv127 にも湧いていた。
- バランス調整はこの表の `rarity` と `min_level` / `max_level` で行う。
  特定のパーティだけ止めたい場合は `rarity` を大きく (最大 255) すればよい。

#### ウィザードのぞき見での確認

パーティ生成はフロア生成中に走るため通常のプレイでは観測しづらい。
`cheat_hear` (詐欺オプション「モンスターの生成をのぞき見る」) を有効にすると
生成成功時に

```
WIZ-MONS:パーティ「オークの斥候隊」を生成しました (6体)
```

が出る (`msg_print_wizard(creature, CHEAT_MONSTER, ...)`)。ウィザードの
`j` (指定ダンジョン階にワープ) で同じ階へ繰り返し飛べば頻度を実測できる。

**実測時の注意**: `cheat_hear` は候補数のログも吐くため **1 フロアあたり
約 5,000 件**のメッセージが積まれる。履歴は `MESSAGE_MAX` (= 81920) で
打ち切られるので十数フロアより前の記録は消え、さらに**端末 UI が
`-more-` の山で事実上操作不能になる** (ヘッドレスのボットでフロアを
回す用途には使えない)。**多数のフロアを回して統計を取るなら
`cheat_hear` は使わないこと。**

**多数フロアを回す場合の実測手段**: ウィザードの `j` でフロアを生成し、
`d` (全感知) を撃ってから**全感知したモンスターの座標から密集を検出する**。
ボットの `state` が返す `detected_monsters` は `race_id` と `x` / `y` を
持つので、同一パーティのメンバー 2 種以上が近接していればパーティ由来と
判定できる (配置は中心から半径 5 の散開なのでメンバー間は 10 以内)。
15 件のうち**GOLAN小隊だけは GOLAN将校 が GOLAN兵 を `escorts` に持つ**
ため自然発生と区別できない。残り 14 件はメンバー間に `escorts` 関係が
無いので、異種 2 種以上の密集はパーティの証拠になる。
**ただしこの検出はメンバーが 1 種しか湧かなかったパーティを数え落とし、
近接した同一パーティの複数インスタンスを 1 件に融合するため、
得られる値は生成数の下限**である点に注意。

#### 同時に修正した 2 件の潜在バグ

レベル帯別データを入れて実測した際、**パーティが一度も出現しない**ことが判明し、
原因として以下 2 件を修正した。いずれもパーティ機構の導入時から存在していたもので、
**データが 1 件しか無く名前も表示されなかったため露見していなかった**。

1. **中心座標が岩盤でも振り直していなかった** (`src/floor/cave-generator.cpp`)。
   呼出側は `Pos2D(randint0(floor.height), randint0(floor.width))` の一様乱数を
   そのまま中心に渡していた。フロアの大半は岩盤で、`mon_scatter()` は
   **中心からの `projectable()` を要求する**ため、岩盤の中を引くと候補が全滅し
   1 体も置けないまま失敗する。実測では選ばれたパーティがほぼ毎回
   「選択されたが 0 体配置」で終わっていた。`alloc_monster()` が使う
   `decide_monster_allocation_position()` と同じ要領で、配置可能な床を引くまで
   振り直す `decide_creature_party_center()` を追加して解消した。
2. **パーティ名を UTF-8 のまま保持していた** (`src/definitions-reader/party-reader.cpp`)。
   `set_party_name()` が JSON の文字列をそのまま `LocalizedString` に入れており、
   日本語版 (内部エンコーディング EUC-JP) では表示が `<encoding-error>` に化けた。
   `RaceReader::set_mon_name()` と同じく `utf8_to_sys()` を通すようにした。
   **JSON から日本語文字列を読む reader を新設する際は必ずこの変換を入れること。**

#### パーティ所属フィールドと集団AI

**`MonsterProfile` にパーティ所属を持たせ、集団としての振舞いを実装済み**
(本節より前の記述にあった「生成時の概念しかない」という限界は解消済み)。

| フィールド | 意味 |
|---|---|
| `party_id` (`short`) | 所属するパーティ定義の ID (`CreatureParty.jsonc` の `id`)。0 は非所属 |
| `party_leader_m_idx` (`MONSTER_IDX`) | **リーダーの m_idx。同値を持つ個体が 1 つの集団**。リーダー自身は自分の m_idx を持つ。0 は非所属 |

**グループ識別子を別途持たせていないのが要点**。`m_idx` はフロア内で一意なので、
`party_leader_m_idx` がそのまま集団の識別子になり、**同一パーティ定義の複数実体も
区別できる** (インスタンス番号用のカウンタをフロアに持たせる必要がない)。

アクセスは `CreatureEntity` の virtual API 経由:

| API | 用途 |
|---|---|
| `get_party_id()` / `get_party_leader_m_idx()` | 読取 |
| `join_party(party_id, leader_m_idx)` | 所属設定 (生成時・savefile ロード) |
| `set_party_leader_m_idx(leader_m_idx)` | リーダー差し替え (継承・添字再マップ) |
| `leave_party()` | 離脱 (所属とリーダーを両方クリア) |
| `belongs_to_party()` | 所属しているか |
| `is_party_leader(self_m_idx)` | **引数に自分の m_idx を渡す**。`get_self_m_idx()` は座標が古い等で 0 を返しうるため、呼出側が m_idx を持つなら必ず渡すこと |
| `is_same_party(other)` | 同一集団か |

**リーダーの選定基準は「種族レベルが最も高い個体」** (同値なら先に配置された方)。
生成時 (`assign_party_membership()` in `party-generator.cpp`) と継承時
(`succeed_party_leader()`) で同じ基準を使う。

#### 集団AI の実装 (`src/monster/monster-party.{h,cpp}`)

集団の走査・リーダー継承・AI 発火はこのモジュールに集約してある。

##### (a) 覚醒伝播 (`alert_party_members`)

1 体が気付けば一団として動き出す。**2 つの経路から発火する**:

| 経路 | 位置 |
|---|---|
| 時間経過での自然覚醒 | `process_monsters_timed_effect()` (`monster/monster-status.cpp`) |
| **被弾による覚醒** | `MonsterDamageProcessor::genocide_patron()` (`monster/monster-damage.cpp`) |

- 起こすのは `PARTY_ALERT_RADIUS` (= 12) 内の同一パーティの個体のみ。
  **見通しは要求しない** (仲間の悲鳴が壁越しに届く表現)。生成時の散開半径 5
  (= 散開直径 10) を包含しつつ遠方へ広がらない値。
- 眠りを削るのではなく**即座に起こす**ため、隠密の意味は「最初の 1 体に
  気付かれないこと」へ移る。
- 被弾経路は `set_monster_csleep()` が **true (睡眠→覚醒の遷移) を返したときだけ**
  走らせる。既に起きている個体への攻撃ではパーティ走査が走らないので、
  戦闘中の性能劣化が無い。
- **重要な実装上の制約 — 自然覚醒の経路ではループ中に他個体を起こしてはいけない。**
  `FloorType::remove_mproc()` は空いた枠へ**末尾要素を詰める**実装なので、
  `process_monsters_timed_effect()` の後退ループが安全なのは
  「いま処理している個体自身の除去」に限られる (その場合だけ詰め替えが
  自己代入になる)。そのため `process_monsters_timed_effect_aux()` は
  **覚醒したことを戻り値で報告するだけ**にし、呼出側がループを抜けてから
  まとめて `alert_party_members()` を呼ぶ。ここを直呼びに戻すと
  mproc_list が組み替わり、**要素の取りこぼしや二重処理**が起きる。

##### (b) 士気崩壊 (`collapse_party_morale`)

リーダーが倒れると生存メンバーが怯える。発火は `monster_death()`
(`monster-floor/monster-death.cpp`) で、**`on_dead_explosion()` より前**
(この時点で `md.m_ptr` はまだ有効なので、パーティ走査の除外対象に使える)。

- 恐怖量は `PARTY_MORALE_FEAR_BASE` (10) + `randint1(PARTY_MORALE_FEAR_DICE)` (20)。
  一時的に逃げ散るが立て直す程度。
- **恐怖耐性を持つ個体は動じない**。`set_monster_monfear()` は狂乱しか見ないので
  `monster.has_resist_fear()` を自前で確認する (`NO_FEAR` / 種族恐怖耐性 /
  `FEARLESS` 変異をまとめて拾う。C5 の COWARDICE と同じ判定)。
- 併せて `succeed_party_leader()` で**次のリーダーを立てる**ので集団は壊滅せず
  立て直す。リーダー以外が倒れた場合は何もしない (O(1) で早期 return するため、
  非パーティのモンスターの死亡処理に負荷を掛けない)。

##### (c) リーダー追従 (`PartyCohesionMoveGridDecider`)

隊列から離れたメンバーをリーダーの元へ戻す。`monster-sweep-grid.cpp` の
**decider パターン**に 1 つ足す形で、ノイズ/匂い追跡より前・射撃判定より後に評価する。

発火条件 (すべて満たすとき):

- 逃走中でない / 敵対している / パーティ所属かつ**リーダー自身でない**
- **プレイヤーが差し迫った脅威でない** (`!can_see_player` かつ
  プレイヤーまで `MAX_PLAYER_SIGHT / 2` = 10 より遠い)。視認できる / 近いうちは
  従来どおりプレイヤーへ向かうので**戦闘には干渉しない**
- リーダーが生存していて**眠っていない**。眠っているリーダーに集まると、
  起きたメンバーが寝ているリーダーの周りに留まりプレイヤーを追わなくなる
- リーダーまでの距離が `PARTY_COHESION_RADIUS` (= 5、生成時の散開半径と同値) より遠い

**実測ではゲート条件自体は通常プレイで成立する**が (プレイヤー距離 15〜19・
視認なしの状態を確認)、**メンバーはリーダーから 0〜5 の範囲に自然に留まる**ため
最後の距離条件で止まり、発火はまれ。これは設計どおりで、実際に効くのは
**士気崩壊で逃げ散った後の再集合**や地形で分断された場合。

#### m_idx 参照の整合性維持

`party_leader_m_idx` は `parent_m_idx` (召喚主) と同じく m_idx を保持するので、
同じ 3 箇所で整合性を保つ。**パーティ機構を触る際はこの 3 つを忘れないこと。**

| 経路 | 対応 |
|---|---|
| モンスター配列の圧縮 (`monster/monster-compaction.cpp`) | リーダー参照を新しい添字へ張り替える。リーダー自身も自分の m_idx を持つので**1 ループで双方が追従する**。`parent_m_idx` の fixup は `is_pet()` 配下にあるが、パーティは敵対モンスターの機構なので**独立したループで必ず再マップする** |
| 個体の消滅 (`monster-floor/monster-remover.cpp`) | `succeed_party_leader()` で生存メンバーへリーダーを継承。放置すると**空いた添字を新しいモンスターが再利用した際に無関係な個体をリーダーと見なす** |
| ペット化 (`set_pet()` in `monster/monster-status-setter.cpp`) | `leave_party_and_succeed_leader()` でパーティを離脱。集団AI は敵対する一団の振舞いなので、味方に付いた個体を残すと敵の集団がプレイヤーのペットを起こしに来る。**フロア間で連れ歩ける (`party_mon[]`) ため、別フロアで m_idx が衝突する懸念も併せて解消される** |

- **`party_id` は存在確認してから使うこと**。パーティ定義は JSON 由来で増減しうるため、
  旧セーブに残った ID をそのまま `get_party()` へ渡すと `std::map::at()` の例外を踏む。
  `CreaturePartyList::is_valid()` は `> 0` しか見ないので、
  `CreaturePartyList::contains()` も確認する (`ItemEntity::has_rightful_owner()` と同方針)。
  `monster-party.cpp` の `describe_party()` に集約してある。

#### セーブデータ (v59)

- 書込: `MonsterWriter::write_to_savedata()` の `parent_m_idx` の直後に
  `wr_s16b(party_id)` / `wr_s16b(party_leader_m_idx)` を追記。
- 読込: `MonsterLoader50::rd_monster_v50()` の同位置で `older_than(59)` ガード。
  **旧セーブでは非所属 (0) のままとなり、既存モンスターは集団AIの対象外になる**。
- `party_leader_m_idx` は**フロア内でのみ一意**。保存フロアが複数あると別フロアの
  集団が同じ値を持ちうるが、集団の走査は常に単一フロア (`floor.m_max`) 内で
  行うため問題にならない。

#### ウィザードコマンド `J` (クリーチャーパーティ生成)

パーティは通常フロア生成中にしか湧かないため、集団AIの確認用に
プレイヤー近傍へ生成するデバッグコマンドを追加した (`wiz_summon_creature_party()`、
既存の `H` モンスターの群れ生成と同系統)。現在の階層に候補が無い / レアリティ抽選で
「出さない」を引いた場合は「パーティは生成されなかった。」と出る。

`cheat_hear` の生成メッセージには**リーダーと座標**も出る:

```
WIZ-MONS:パーティ「オークの精鋭部隊」を生成しました (6体, リーダー: オーク・キャプテン @121,108)
```

#### 実測による確認

| 項目 | 確認内容 |
|---|---|
| 所属とリーダー選定 | ウィザード `J` を多数回実行し、オークの精鋭部隊→オーク・キャプテン (Lv16) / GOLAN小隊→レッドベレー (Lv25) など**常に最高レベルの個体**がリーダーになることを確認 |
| 覚醒伝播 | 「狼の群れが気付いて動き出した！」を観測 |
| 士気崩壊 | 「頭を失った初期パーティは怯えて散り散りになった！」を観測 |
| リーダー追従 | 一時計測で decider が 27 回発火し、メンバー 256 が リーダー 258 の座標を移動先に返すことを確認 (閾値を一時的に 1 へ下げて経路を通した。既定の 5 では隊列を保っているため発火しない) |
| セーブ往復 (v59) | パーティ生成 → セーブ → 再起動ロードで `party_id=8` / `leader=121` が 12 体分復元されることを確認 |
| 後方互換 | v57 のセーブが新バイナリでそのまま読めることを確認 |

#### パーティのアライアンス所属 (`alliance`)

パーティ定義は**自身が属するアライアンスを宣言できる** (`CreaturePartyDefinition::alliance_idx`、
JSON キー `alliance`)。宣言があるパーティは、生成したメンバー全員の個体アライアンスを
そのアライアンスへ**同化**させる (`unify_party_alliance()` in
`src/monster-floor/party-generator.cpp`)。

```jsonc
"tag": "GOLAN_SQUAD",
"alliance": "GOLAN",
```

- タグは monrace の `alliance` と同じ文字列 (`alliance_list` の `tag`)。照合は
  `set_party_alliance()` (`src/definitions-reader/party-reader.cpp`) が
  `RaceReader::set_mon_alliance()` と同じく `alliance_list` の走査で行い、
  **未知のタグは読込時エラー** (`INVALID_FLAG`)。
- 未指定 (キー省略) なら無所属のままで、同化処理は走らない (`belongs_to_alliance()` が false)。
- **同化が要る理由**: `CreatureEntity::is_hostile_to_melee()` は**個体の**アライアンスが
  異なるだけで敵対と判定する。よって種族の `alliance` がばらばらなメンバーで一団を
  組むと、集団AI で集まったところで内輪で殺し合う。パーティ側で 1 つに揃えることで
  「一団が 1 つの勢力として振舞う」ことを保証する。
- **波及先**: 個体アライアンスは `is_hostile_to_melee()` (モンスター同士の敵対) と
  `set_hostile()` (同アライアンスの一括敵対化) が読む。アライアンスの印象値・勢力指数は
  **monrace 単位**で集計される (`Alliance::isAnnihilated()` / 知識画面 /
  `monster-damage.cpp` の `KILL/ALLIANCE/<TAG>` インシデント) ため、同化しても
  勢力指標には影響しない。
- **生成時の友好/敵対判定より後に適用される点に注意**。`one_monster_placer.cpp` の
  `isFriendly()` は各メンバーの配置中、つまり同化より**前**に種族定義のアライアンスで
  行われる。そのため「種族が持たないアライアンス」を宣言すると態度と所属が食い違いうる。

**実データでの指定 (3 件)**。いずれも**メンバー全員が既にそのアライアンスを種族定義で
持っている**ため、`one_monster_placer.cpp:368` の `set_alliance_idx(monrace.alliance_idx)`
と同じ値を入れ直すだけで、**実挙動は一切変わらない** (宣言の明示化)。

| id | パーティ | alliance | メンバーの種族定義 |
|---|---|---|---|
| 5 | 葦名の足軽衆 | `ASHINA-CLAN` (32) | 葦名の足軽 / 葦名流門弟 とも `ASHINA-CLAN` |
| 9 | GOLAN小隊 | `GOLAN` (30) | GOLAN兵 / 将校 / レッドベレー とも `GOLAN` |
| 12 | 虎眼流道場 | `KOGAN-RYU` (10) | 虎眼流門弟 / 皆伝者 とも `KOGAN-RYU` |

- **残り 12 パーティはメンバー全員が無所属**なので指定していない。これらに
  アライアンスを宣言すると「無所属の群れ」が**一つの勢力になり、他の無所属
  モンスターと近接で敵対するようになる** (`is_hostile_to_melee()` の第 1 条件が
  成立する) ため、**明確なバランス変更**になる。種族側に `alliance` を足すのと
  どちらが適切かを検討したうえで入れること。
- 既存のアライアンスを使う場合、**種族定義にも同じ `alliance` を入れておくのが
  最も整合的**。パーティ側だけで宣言すると上記の「生成時判定との食い違い」が残る。
- ウィザードの `cheat_hear` メッセージは宣言されたアライアンスも出す:
  `WIZ-MONS:パーティ「GOLAN小隊」を生成しました (4体, リーダー: GOLAN将校 @ ..., アライアンス: GOLAN)`。

**実測による確認** (ウィザード `J` + 一時計測メッセージ):

| パーティ | 確認内容 |
|---|---|
| 葦名の足軽衆 | 6 回生成、メンバー全員 `ally=32` (= `party_ally`) |
| GOLAN小隊 | 4 回生成、メンバー全員 `ally=30` |
| 虎眼流道場 | 6 回生成、メンバー全員 `ally=10` |
| 無所属の 12 件 | `アライアンス: 無所属` と表示され、同化処理が走らないことを確認 |

#### 残課題

- **パーティ単位の経験値・ドロップは実装しない方針** (明示的にスコープ外)。
  撃破報酬は個体単位のまま。集団で倒したときのボーナス等は設けない。
- **隊列・連携 (役割分担した陣形、リーダーの指示による集中攻撃) は無い**。
  リーダー追従は「離れたら戻る」だけの位置バイアス。
- `party_id` を活かした演出 (パーティ名での思い出表示・固有メッセージ) は未実装。
- パーティのアライアンス宣言は実装済みだが、**無所属パーティへの勢力付与
  (バランス変更を伴う) は未着手**。

### 思い出の種族分類の写し (`set_known_kind_flags`)

モンスターの思い出 (lore) は**種族定義のフラグを直接読まず、`lore_type` 側の写しを
読む**。種族分類 `MonsterKindType` の写しは `set_known_kind_flags()`
(`src/lore/lore-calculator.cpp`) が
`lore_ptr->kind_flags.set(lore_ptr->monrace->kind_flags)` の**一括コピー 1 行**で行い、
表示側 (`display_monster_kind()` / `display_monster_kind_tags()`、
`src/view/display-lore.cpp`) はこの写しを `lore_ptr->kind_flags.has(...)` で参照する。

**フラグを 1 つずつ列挙して写してはいけない。** 以前は

```cpp
if (lore_ptr->monrace->kind_flags.has(MonsterKindType::ORC)) {
    lore_ptr->kind_flags.set(MonsterKindType::ORC);
}
```

を `set_race_flags()` (`src/lore/monster-lore.cpp`) 内に約 70 個並べる形だったため、
**表示側が参照する 147 種のうち 71 種しか写されず、差分の 76 種は
`lore_ptr->kind_flags` に立つ経路が存在せず表示コードがデッドコードになっていた**
(`盗賊の` / `戦士の` / `兵士の` / `プリーストの` / `メイジの` / `ニンジャの` 等)。
`ROGUE` を持つ `盗賊の頭領` の思い出に「盗賊の」が出ず、スポイラー `mon-info.txt`
全種を検索しても種族名としての 1 件しか現れない状態だった。`MonsterKindType` を
追加するたびに写しの追記を忘れると同じ穴が開くため、**一括コピーにして構造的に
配線漏れが起きないようにしてある**。

- **開示判定 (撃破数ゲート) は呼出側が持つ。** `set_race_flags()` 冒頭の
  `if (!monrace->r_tkills && !know_everything) return;` がそれで、**その種族を
  1 体も倒していなければ種族分類は一切表示されない**。写し自体は種族定義を
  そのまま複製するので、フラグ単位の「覚えた分」の選別は行わない
  (一括化の前後で変わらない従来どおりの仕様)。
- **`r_kind_flags` (思い出フラグ) は思い出表示には使われない。** スレイや射撃
  (`src/combat/slaying.cpp` / `shoot.cpp`) が記録する側のフィールドで、思い出が
  見るのは種族定義 `kind_flags` の方。`MonsterLoreSnapshot` も `r_kind_flags` を
  比較対象に含めない (`src/test/lore/test-monster-lore-snapshot.cpp` の該当
  サブケース参照)。
- **`UNIQUE` は別経路でも写される。** `set_flags1()` が撃破数ゲートの**外**で
  `UNIQUE` を写すため、未撃破でも `[ユニーク]` タグは出る。ゲート通過時は
  一括コピーでも重複して立つが同値なので挙動は変わらない。
- 全 157 種の内訳は「元から写され表示されていた 71 + 本修正で表示されるように
  なった 76 + 表示処理を持たない 10」。後者 (`MALE` / `FEMALE` / `NONLIVING` /
  `SKELETON` / `ZOMBIE` / `CANCER` / `HOMO_SEXUAL` / `SQUIRREL` / `BARD` /
  `MAGICAL_GIRL`) は `display-lore.cpp` に参照が無いため一括コピーしても
  **何も表示されない** (性別は `lore_type::msex` 経由で別に表示される)。
- **これは意図的な表示の変更**で、`ROGUE` / `WARRIOR` 等を持つ既存モンスターの
  思い出に分類の語が増える。ゲームバランスへの影響は無い (表示のみ)。

**配線漏れの検知は `src/test/lore/test-lore-calculator.cpp`** が
`EnumRange<MonsterKindType>` の全 157 種について「種族がそのフラグを持てば思い出へ
写る」ことを確かめる。**一括コピーになった後はソースを grep して差集合を取る方法では
検証できない** (写しの記述がフラグ名を持たないため) ので、網羅性はこのテストで
担保する。旧実装を再現すると 159 アサーションのうち 157 が落ちることを確認済み。

**実測 (ヘッドレス)**:

| 確認項目 | 結果 |
|---|---|
| スポイラー `mon-info.txt` の `盗賊の` | 65 件。`ROGUE` を持つ monrace 65 種と**一致** |
| 同 `戦士の` | 110 件。`WARRIOR` を持つ 110 種と**一致** |
| `盗賊の頭領` (1024) の思い出 | 「この**邪悪なる盗賊の**人間を倒すことは…」が出る |
| 撃破ゲート (未撃破) | `盗賊の頭領` を召喚して `l` → `r` で思い出を見ると「このモンスターを倒したことはない。」で**分類の語は一切出ない** |
| 撃破ゲート (1 体撃破後) | `汚いイタズラ小僧` (1) を 1 体倒すと「この**邪悪なる盗賊の人間賤民**を倒すことは…」に変わる (`ROGUE` = 本修正分、`RABBLE` = 元から出ていた分の両方) |

- **検証上の注意**: `--output-spoilers` は `spoil_categorized_mon_desc()` で
  **segfault する** (`mon-info.txt` に到達しない)。本件とは無関係の既存の不具合で、
  修正前のコードでも同様に落ちる。スポイラーの検証はヘッドレス起動 +
  ウィザードコマンド `^A` → `"` → `5` (`spoil_mon_info()` を直接呼ぶ) で行うこと。
  ウィザードコマンドの利用には先に `=` → `(4)` で `allow_debug_opts` を
  「はい」にする必要がある。
- **検証上の注意 2**: デバッグコマンドへ番号を渡す書式は `0N^aX`
  (例: `01024^An` で monrace 1024 を召喚)。`^A` の後に番号を打っても効かない。

### 闘技場の広さ (`ARENA_*` / `MELEE_ARENA_*`) — #9711

`SCREEN_HGT` / `SCREEN_WID` はフロアサイズの抽選単位で、bakabakaband では **3** に縮めてある
(上流 hengband は 22 / 66)。上流の闘技場はこの値を広さとして使っているため、そのままでは壊れる。
**闘技場の広さは専用の定数で決めること** (`src/floor/floor-base-definitions.h`):

| 闘技場 | 定数 | フロア | 作り |
|---|---|---|---|
| アリーナ (挑戦時、`generate_challenge_arena()`) | `ARENA_HGT` / `ARENA_WID` = 33 / 33 | 33×33 | 中央から縦横 15 マス。上下 6 段・左右 6 列の壁 |
| モンスター闘技場 (カジノ、`generate_gambling_arena()`) | `MELEE_ARENA_HGT` / `MELEE_ARENA_WID` = 33 / 69 | 33×69 | 中央から上下 15・左右 32 マス。左右 18 列の観客席の壁の間に幅 29 マスの試合場 |

- どちらも生成時にフロアの縦横を上の値に設定する (以前のモンスター闘技場は直前のフロアの縦横を引き継いでいた)。
  `SCREEN_*` の倍数にすること。
- 以前はアリーナが `SCREEN_* / 2` を中心にしていたため負の座標へ書き込み、**入場した時点でゲームが落ちていた**。
  モンスター闘技場は幅 33 のフロアに左右 18 列の壁を置いていたため**全面が壁になり**、闘士を 1 体も置けずに
  毎回「相打ちに終わりました。」になっていた (#9711)。
- 上流から闘技場まわりを取り込むときは、`SCREEN_HGT` / `SCREEN_WID` を広さとして使っている箇所を
  これらの定数へ置き換えること。

### モンスタープレイの初期所持金への性格・種族補正 — #9712

モンスターとしてゲームを始めた場合 (`player_birth_as_monster()`) も、初期所持金
(`get_money_for_creature()`、最低 100) の後で**通常のプレイヤーと同じ性格・種族の補正**を掛ける
(`apply_personality_and_race_money_modifiers()`、`src/birth/birth-body-spec.cpp`)。
なまけもの 1/2、**いかさま 10000000**、アンドロイド 1/5。以前はモンスター側の経路がこれを通らず、
いかさまでも 100 で始まっていた。

### 初期所持の食料は種族の食性で決める (`decide_initial_items`)

ゲーム開始時の食料は**種族の食性 (`CreatureRace::food()`)** で決める (`src/birth/inventory-initializer.cpp`)。

| 食性 | 初期所持 |
|---|---|
| 食料 (`RATION`) | 食料 3〜7 個 |
| 水 (`WATER`) | 水の薬 15〜23 個 |
| 油 (`OIL`) | 油つぼ 7〜12 個 |
| 血 (`BLOOD`) | なし |
| 魔力 (`MANA`) | *無力*の杖 1 本 |
| 死体を捧げる (`MONSTER_REMAINS`) | 人間の死体 3〜4 体 |
| 死体を食べる (`CORPSE`) | 動物の死体 3〜4 体 (`MonraceHook::ANIMAL`) |

- 以前は種族ごとの分岐で、NPC 専用の種族 (モンスターとして始めた場合の蛇・エレメンタル・アヴァター等) は
  食性に依らず食料を持って始め、栄養をほとんど得られなかった。
- 通常のプレイヤー種族は食性と種族が 1 対 1 に対応するので従来と同じ。
- 実測: 大白ヘビ (蛇) で開始 → 動物の死体 3 体、凍った球体 (エレメンタル) → 杖、汚いイタズラ小僧 (人間) → 食料。

### プレイ中のモンスター種族記録の MonraceRecord 分離 (hengband#6344 その1 / #6345 その2)

種族定義 `MonraceDefinition` に混在していた「プレイ中に増える記録 (思い出)」を、
専用クラス `MonraceRecord` (`src/system/monrace/monrace-record.{h,cpp}`、
知ったフラグの実装は `monrace-record-knowledge.cpp`) へ分離した。記録は
`MonraceRecords` シングルトン (`get_record(MonraceId)` が `shared_ptr` を返す) が
種族 ID で引く。**その2 (#6345) で以下の記録フィールドを MonraceDefinition から
削除し MonraceRecord へ移した:**

| 旧 MonraceDefinition フィールド | MonraceRecord | 意味 |
|---|---|---|
| `r_deaths` | `killed_player_count` | このモンスターに殺されたプレイヤー数 |
| `r_pkills` | `witnessed_kills_this_game` | このゲームで倒すのを見た数 |
| `r_akills` | `kills_this_game` | このゲームで倒した数 (見ていない分含む) |
| `r_tkills` | `kills_all_games` | 全ゲームで倒した数 |
| `r_wake` | `woken_count` | @に気づいて起きた回数 |
| `r_ignore` | `unnoticed_count` | @に気づかなかった回数 |
| `r_can_evolve` | `evolution_known` | 進化を知っているか |
| `r_drop_gold` / `r_drop_item` | `most_gold_dropped` / `most_items_dropped` | 一度に落とした財宝/アイテムの最大数 |
| `r_cast_spell` | `seen_spell_kinds_count` | 見た魔法/ブレスの種類数 |
| `r_blows` | `seen_blows_count` (`std::vector<uint8_t>`) | 打撃ごとに見た回数 (可変長) |
| `r_ability_flags` 他 10 群 | `known_abilities` 他 | 知った能力/オーラ/習性/種族/文明/耐性/ドロップ/地形/特殊/その他フラグ |
| `defeat_level` / `defeat_time` | `defeat_level` / `defeat_time` | 倒したプレイヤーレベル/実時刻 |

**bakaba 適応の要 — facade 方式:** 呼び出し箇所 (約 90 ファイル、alliance 勢力指数・
思い出表示・知識画面・セーブ/ロード等) の改変量とリスクを抑えるため、
**`MonraceDefinition` に `this->idx` で `MonraceRecord` へ委譲する薄い facade メソッド**
(`get_kills_this_game()` / `get_known_creature_kinds()` 等) を置いた。call site は
`monrace.r_akills` → `monrace.get_kills_this_game()`、`monrace.r_kind_flags` →
`monrace.get_known_creature_kinds()` のような単純リネームで済み、フラグ群の facade は
const/可変参照を返すので `.has()/.set()/= /&= /.clear()` がそのまま動く。
ストレージは MonraceRecord へ単一化されており、リファクタの核 (種族定義とプレイ中記録の
分離) は達成している。facade の mutator/reader は `idx == PLAYER` をガードする
(ロード時の dummy monrace 対策。フラグ群・blows は static の空/スクラッチを返す)。

- **`CreatureEntity::get_record()` / `get_apparent_record()`** でモンスター個体から
  実/外見種族の記録を直接引ける (上流 `MonsterEntity::get_record()` 相当)。消滅しうる
  個体の記録を使う処理は、**実行前に `get_record()` の参照を捕まえてから**使う
  (`monster-attack-player.cpp` の postprocess。消滅後に `get_r_idx()` から引き直すと
  PLAYER にフォールして記録が失われるため。hengband#6345 の fix 相当)。
- **`MAX_NUM_BLOWS` は `system/gamevalue.h`** へ移動 (`inline constexpr`)。
- **セーブデータのバイト列レイアウトは不変**。`lore-writer` / `lore-loader` は facade
  経由で従来と同じ順序・幅・FlagGroup で読み書きするため、**セーブデータバージョンの
  更新は不要**。古いセーブの移行 (`migrate_old_*`) も facade の可変参照へ書き込む。
- **上流 #6345 の "get_record を参照返却にする" (ec976377b4) は bakaba では適応スキップ**。
  bakaba の `get_record` は意図的に `shared_ptr` 返却で、call site は
  `get_record(id)->method()` で統一されており、ストレージを値+参照へ変える必要が無い。
- **`r_blows` は bakaba では可変長 vector** (打撃が 4 を超えうる) のため、
  MonraceRecord の `seen_blows_count` も `std::vector<uint8_t>` とし、facade
  `get_seen_blows()` が vector 参照を返す (`resize`/`size`/`[]` がそのまま動く)。
- **上流マージ時の対応表** (`PlayerType *` 系とは別に、本移行で生じた置換):

  | 上流 (hengband) | bakabakaband |
  |---|---|
  | `monrace.r_akills` / `r_pkills` / `r_tkills` / `r_deaths` 読取り | `monrace.get_kills_this_game()` / `get_witnessed_kills_this_game()` / `get_kills_all_games()` / `get_killed_player_count()` |
  | `monrace.increment_akills()` 等 | `monrace.increment_kills_this_game()` 等 (facade) |
  | `monrace.r_wake` / `r_ignore` / `r_cast_spell` 読取り | `monrace.get_woken_count()` / `get_unnoticed_count()` / `get_seen_spell_kinds_count()` |
  | `monrace.r_can_evolve` | `monrace.knows_evolution()` (書込は `notice_evolution()` / `set_knows_evolution()`) |
  | `monrace.r_drop_gold` / `r_drop_item` | `monrace.get_most_gold_dropped()` / `get_most_items_dropped()` (書込は `set_` / `raise_`) |
  | `monrace.r_blows` | `monrace.get_seen_blows()` (vector 参照) |
  | `monrace.r_kind_flags` 等 10 群 | `monrace.get_known_creature_kinds()` 等 (const/可変参照) |
  | `monrace.defeat_level` / `defeat_time` | `monrace.get_defeat_level()` / `get_defeat_time()` (書込は `set_`) |
  | `monster.get_record()` (MonsterEntity) | `creature.get_record()` (CreatureEntity) |
  | `MonraceRecord::get_known_X()` の可変参照 | bakaba では facade 都合で const/非 const の 2 オーバーロードを持つ |

  上流がフィールド直読み/直書きしている差分は、対応する facade メソッドへ読み替える。
  上流が `get_record(id)->method()` 形で書いていればそのまま取り込める (bakaba も同形)。

### プレイヤーが変えた表示シンボルの MonraceConfigs 分離 (hengband#6346 その3)

モンスター種族の「プレイヤーが変えた表示シンボル」(旧 `MonraceDefinition::symbol_config`)
を定義から切り出し、種族 ID をキーにした別オブジェクト `MonraceConfigs` に移した。
JSON 由来の定義シンボル `symbol_definition` は定義側に残り、プレイヤーの表示変更だけが
`MonraceConfigs` に入る (定義と設定の混在を解消)。

- データモデル: `MonraceConfig` (`src/system/monrace/monrace-config.{h,cpp}`、
  1 種族ぶんの `DisplaySymbol`) と、それを種族 ID で持つシングルトン `MonraceConfigs`
  (`monrace-configs.{h,cpp}`)。アイテムの表示シンボルを `bi_id` で持つ既存の
  `BaseitemConfigs` と対になる構成。
- アクセス: 読取は `MonraceConfigs::get_instance().get_symbol(monrace.idx)`
  (`DisplaySymbol` を**値で返す**)、書込は
  `MonraceConfigs::get_instance().get_config(monrace.idx).update_color()` /
  `update_character()` / `set_symbol()`。`symbol_config` フィールドは廃止したので、
  旧 `monrace.symbol_config` の読み書きは全てこの API 経由に移行済 (11 ファイル)。
- ライフサイクル: 起動時に `initialize()` が定義シンボルを全種族ぶん写し
  (`angband-initializer.cpp`、monrace 定義ロード後)、種族の追加 (`MonraceList::emplace`)
  で `ensure()`、表示の初期化 (`MonraceList::reset_all_visuals`) で
  `reset_from_definitions()`。
- **flat_map ではなく `util::AbstractMapWrapper` (std::map) を使う**。上流は
  `std::flat_map` をラップする新規抽象クラス (`abstract-flat-map-wrapper.h`) を足すが、
  **`std::flat_map` は bakaba の CI コンパイラ全 4 種 (g++-14 / clang++-18 libc++ /
  clang++-18 libstdc++ / MSVC) で未提供** (libstdc++ は GCC 15、libc++ はそれ以降で収録)。
  bakaba には既に `std::map` ベースの `util::AbstractMapWrapper` があり
  (`MonraceList` 自身がこれを継承)、`MonraceConfigs` もこれを継承する。bakaba の wrapper は
  `get_inner_container()` が private なので、`BaseitemConfigs` と同じく `using` 宣言はせず
  (上流は protected 前提で `using` + const トリックを書くが、それは使わない)、メソッド内では
  メンバ `this->configs` を直接触る。`MonraceConfig` の move 代入は std::map が要素を
  動かさないので `= delete` (上流は flat_map の都合で defaulted)。
- セーブデータへの影響なし (表示シンボルは savefile 非保存。monrace 定義由来)。
- **この PR の savefile 系 2 コミット (`ffb59c8090` 旧セーブの思い出フラグ読込のビット番号化・
  `2c46c1be0b` バージョン21 分離) は適用しない**。bakaba の lore-loader はセーブバージョン
  管理が上流と乖離しており (bakaba 独自の version 20 ガード・`SavedataLoreOlderThan20FlagType`
  を保持。上流は savedata-old-flag-types.h を撤去)、上流の「バージョン21」分割に対応物が
  無いため。std::flat_map 抽象クラス追加コミット (`4e2199e4ef`) も bakaba に同等の
  `AbstractMapWrapper` が既にあるため不要。
- **上流マージ時**: `monrace.symbol_config` (読取) →
  `MonraceConfigs::get_instance().get_symbol(monrace.idx)`、(書込) →
  `MonraceConfigs::get_instance().get_config(monrace.idx).update_color()` 等。上流の
  `util::AbstractFlatMapWrapper` / `std::flat_map` 参照は `util::AbstractMapWrapper` /
  `std::map` に読み替える (flat_map 固有 API は使っていないのでそのまま置換できる)。

### プレイ中の存在数の MonracePopulations 分離 (hengband#6374 相当)

モンスター種族定義 `MonraceDefinition` に混在していた「プレイ中に増減する存在数・所在階」を、
種族 ID をキーにした別オブジェクト `MonracePopulations` へ切り出した。定義側に残していた
`max_num` (残せる数)・`cur_num` (今の階にいる数)・`floor_id` (ユニークのいる保存階) の 3 フィールドと、
`has_entity()` / `should_display()` / `kill_unique()` / `is_dead_unique()` /
`reset_current_numbers()` / `increment_current_numbers()` / `decrement_current_numbers()` /
`reset_max_number()` / `can_generate()` のメソッドを定義から撤去済み。MonraceConfigs 分離
(hengband#6346) と対になる構成。

- データモデル: `MonracePopulation` (`src/system/monrace/monrace-population.{h,cpp}`、1 種族ぶんの
  max_num / cur_num / floor_id) と、それを種族 ID で持つシングルトン `MonracePopulations`
  (`monrace-populations.{h,cpp}`)。**`std::flat_map` は bakaba の CI コンパイラ全 4 種で未提供**の
  ため、MonraceConfigs と同じく `util::AbstractMapWrapper` (std::map) を継承する。`MonracePopulation`
  の move 代入は **= default** (値型。upstream 準拠)、`MonracePopulations` の move 代入は **= delete**
  (シングルトン)。
- アクセス: 存在数は `MonracePopulations::get_instance().get_population(monrace_id)` (const / 非 const)
  経由で `get_max_number()` / `set_max_number()` / `get_current_number()` / `has_entity()` /
  `get_floor_id()` / `set_floor_id()` 等を呼ぶ。全フロアの存在数リセットは
  `MonracePopulations::get_instance().reset_current_numbers()`。
- 派生判定は `MonraceService` の静的関数へ集約: `reset_max_number(id)` / `is_dead_unique(id)` /
  `should_display(id, is_alive)` / `can_generate(id)`。
- **馬鹿馬鹿独自仕様 (mob_num との結合)**: bakaba は動員可能数 `mob_num` を `MonraceDefinition` に
  **残す** (アライアンスの勢力指数等が参照)。よって bakaba 版 `MonraceService::reset_max_number()` は
  population の max_num と monrace.mob_num の両方を初期化し、通常種族は `max_num = mob_num`
  (upstream は 100 固定だが bakaba は mob_num)。`is_dead_unique()` は `UNIQUE && mob_num == 0`、
  `can_generate()` は `(not UNIQUE && not NAZGUL) || cur < mob_num || cur < max` と、いずれも
  mob_num を併用する。
- **savefile**: bakaba は `max_num` を保存しない (mob_num と floor_id のみ)。max_num は
  `MonracePopulations::initialize()` が種族定義ロード直後に `mob_num` から復元する
  (旧 reader の `max_num = mob_num` 相当)。`floor_id` は lore-writer/loader で population 経由に移行。
  **セーブデータバージョンの更新は不要** (保存するフィールドと順序は不変)。
- ライフサイクル: `MonraceList::emplace()` が `MonracePopulations::ensure()` を、
  `angband-initializer` が monrace ロード後に `MonracePopulations::initialize()` を呼ぶ。
  テスト退避は `test::MonraceListTestAccess` が populations も swap する。
- **上流マージ時**: `monrace.max_num` / `cur_num` (読書) →
  `MonracePopulations::get_instance().get_population(id).get_max_number()` 等、
  `monrace.floor_id` → 同 `get_floor_id()` / `set_floor_id()`、
  `monrace.is_dead_unique()` / `should_display(b)` / `can_generate()` / `reset_max_number()` →
  `MonraceService::is_dead_unique(id)` 等、`monrace.has_entity()` /
  `increment_current_numbers()` 等 → `...get_population(id).has_entity()` 等。上流の
  `util::AbstractFlatMapWrapper` / `std::flat_map` は `util::AbstractMapWrapper` / `std::map` に
  読み替える。**上流が `max_num` を使う箇所で bakaba が `mob_num` を使っている分岐**
  (reset_max_number / is_dead_unique / can_generate / 各種 reader) は mob_num を維持すること。

### セーブ/ロードの統合 (CreatureEntity 共通シリアライズ) — フェーズ 1〜4

旧 PlayerType / 旧 MonsterEntity に分かれていたセーブ/ロード処理を、
`CreatureEntity` 基底フィールド単位で 1 箇所に統合していく方針。
**本統合のフェーズは v54 まで** (フェーズ1=50 / 2=51 / 3=52 / 4=53 /
E3=54)。**現在の `SAVEFILE_VERSION` は 70** で、v54 以降は本統合とは別件の
拡張が占める (v57 = `ItemEntity::rightful_owner`、v58 = ターゲット/ペット攻撃対象の
保存 (hengband#6069 相当)、v59 = モンスターのパーティ所属、v60 = 時限効果ダンプの
件数前置、v66 = 種族変化の履歴の全種族対応、v69 = 保存内容は
68 と同じで、メル子くんを倒しても勝利者にならない不具合のあった版のデータを 1 回だけ救済するための版上げ。いずれも本書の該当節を参照。
一覧は `src/system/angband-version.h`)。v54 で `prace` / `pclass` を共通ブロック
(`wr_creature_common`) へ集約
(従来プレイヤー writer=byte / モンスター writer=s16b の二重記述を s16b に統一。
旧バージョンは各固有経路の `older_than(54)` ガードで読む)。

- **フェーズ4 で全時限効果 (`timed_effects_map`) を共通化済み**:
  `wr_creature_common()` は `CreatureTimedEffect` を列挙順に全 (約 56) ダンプし、
  `rd_creature_common()` は v53 以降この全ダンプを読む (v52 以前は共通 7 種のみ)。
  これにより旧フォーマットに存在した時限効果の順序不整合
  (writer/reader で TIM_RES_* 等の順序が食い違い、バイト数だけ整合して値が
  ずれていたバグ) を v53 で解消。プレイヤー固有経路 (`wr_player` /
  `rd_bad_status` / `rd_status` / `set_timed_effects` / `rd_player_status` の
  インライン / `rd_special_attack` / `rd_special_defense`) の約 49 個の個別
  時限効果書込/読込を削除・`older_than(53)` ガード化し、時限効果と交互配置
  されていた非時限フィールド (food / recall_dungeon / infravision / mimic_form
  / special_attack / special_defense 等) のみ残置。
  **v60 でダンプ件数 (u16) を先頭に前置した**。これにより `CreatureTimedEffect`
  enum へ値を追加してもセーブデータバージョンの更新は不要になった
  (列挙順依存なので中間挿入は避け、末尾 `MAX` 直前へ追加すること)。

  **v59 以前はここが旧バージョン読込の穴だった**: 件数を保存せず、読込側が
  「当時の MAX」ではなく**ビルド時点の `CreatureTimedEffect::MAX`** でループして
  いたため、enum に値を 1 つ足すと **セーブデータバージョンを上げても v53〜v59 の
  セーブが全て読めなくなる** (読込側が余分に s16b を読み、以降のストリームが
  丸ごとずれる)。バージョンを上げるだけでは「古い件数で読む」実装は得られない。
  v53〜v59 の読込は凍結定数
  `TIMED_EFFECT_COUNT_UNTIL_V59 = 56` (`creature-common-loader.cpp` の匿名
  namespace) で読む。**この定数は歴史的値なので変更してはいけない。**

  同じ落とし穴は**件数をビルド時定数から決めている読込箇所すべて**にある。
  現状の該当箇所と対処:

  | 箇所 | 件数の決め方 | 対処 |
  |---|---|---|
  | `rd_creature_common()` の時限効果 | v60 以降はファイル内の u16、v53〜v59 は凍結定数 | 対処済 |
  | `load_quick_start()` の `hp_table[]` | v49 以降は `PY_MAX_LEVEL`、v48 以前は凍結定数 `OLD_PY_MAX_LEVEL = 50` | 既に凍結定数方式。**`PY_MAX_LEVEL` を再度変える場合は同じ要領で凍結定数を足すこと** |
  | `A_MAX` の能力値配列 | ビルド時定数 | `A_MAX` は不変の前提 |

  **種族変化の履歴 (`CreatureEntity::old_races`) は v66 から `EnumClassFlagGroup<PlayerRaceType>` を
  `wr_FlagGroup()` で保存する** (先頭にバイト数があるので種族を増やしてもバージョン更新は不要)。
  v65 以前は `old_race1` / `old_race2` の 32 ビット 2 つで、種族 64 以上 (ニーベルング系の NPC 種族・
  ビーブル・航空機等) に変化していても記録されず、キャラクタダンプの「あなたはかつて〜だった。」に
  出なかった。読込は `older_than(66)` なら旧 2 ワードを種族 0〜63 に写す。アクセスは
  `has_old_race()` / `add_old_race()` (種族表の外の値は無視) / `has_any_old_race()` /
  `get_old_races()` / `set_old_races()`。

  **逆に、件数やサイズをファイル側に持つ読込は安全**なので、新規フィールドは
  なるべくこの形にすること: `rd_FlagGroup()` (先頭 2 バイトにバイト数)・
  `materials` (先頭 u16 に件数)・`wr_dungeons()` / `rd_hengband_dungeons()`
  (先頭 byte に件数)・モンスターのインベントリ (`0xFFFF` 終端) が実例。
  この形なら enum やテーブルが増減してもバージョン更新は要らない。

- 共通基底シリアライザ:
  - 書込: `wr_creature_common(const CreatureEntity &)` (`src/save/creature-common-writer.{h,cpp}`)
  - 読込: `rd_creature_common(CreatureEntity &)` (`src/load/creature-common-loader.{h,cpp}`)
  - 対象フィールド (v50/v51 基本): `name` / 座標 (`y`,`x`) / `hp`/`maxhp`/`max_maxhp` /
    `dealt_damage` / `speed` / `energy_need` / `ac` / `exp` / `au` /
    `ht`/`wt` / `target` / 共通時限効果 7 種 (SLEEP_OR_PARALYSIS /
    ACCELERATION / DECELERATION / STUN / CONFUSION / FEAR /
    INVULNERABILITY) / `materials` (材質)。プレイヤー様式の明示フォーマット。
  - 対象フィールド (v52 拡張): `level` / `age` / `hp_frac` / `msp` / `csp` /
    `csp_frac` / `max_exp` / `max_max_exp` / `exp_frac` / 能力値配列
    (`stat_max`/`stat_max_max`/`stat_cur` 各 6)。
  - 対象フィールド (v54 拡張): `prace` / `pclass` (符号付き `s16b`。C1 で
    モンスターにも付与可能になった共通フィールド。従来プレイヤー=byte /
    モンスター=s16b の二重記述を共通ブロックへ集約)。
  - **`rd_creature_common()` は内部でバージョン分岐する**: v52 拡張分は
    `loading_savefile_version_is_older_than(52)`、v54 拡張分 (`prace`/`pclass`) は
    `older_than(54)` で囲み、旧セーブでは読み飛ばす。これにより**呼び出し側
    (モンスター reader 等) は変更不要**で v50〜v54 を自動的に正しく読める
    (拡張時はこの 1 箇所だけ直せばよい)。
- **モンスター経路は統合済み**: `MonsterWriter::write_to_savedata()` は
  `wr_creature_common()` + モンスター固有フィールド (r_idx / ap_r_idx /
  alliance / sub_align / smart / mflag2 / parent / transform /
  インベントリ) を書く (prace / pclass は v54 で `wr_creature_common()`
  へ集約済み)。旧ビットマスク方式
  (`SaveDataMonsterFlagType` / `write_monster_flags` / `write_monster_info`)
  は廃止。
- **プレイヤー経路も統合済み (フェーズ2)**: `wr_player()` は先頭で
  `wr_creature_common()` を呼び、共通基底フィールドを集約する。以降の
  プレイヤー固有フィールドは共通フィールドを除いて従来の相対順序を保つ。
  ロード側 (`player-info-loader.cpp`) は v51 以降で `rd_base_info()` 先頭の
  `rd_creature_common()` で共通基底を読み、各共通フィールドの旧読込箇所
  (name / ht / wt / au / exp / maxhp / hp / dealt_damage / energy_need /
  CONFUSION / ACCELERATION / DECELERATION / FEAR / STUN / INVULNERABILITY の
  15 箇所) を `loading_savefile_version_is_older_than(51)` でガードして
  v50 以前のみ読む。プレイヤー固有フィールドの相対順序は不変。
  ロード側の v52 拡張フィールドの旧個別読込箇所 (age / stats / max_exp /
  max_max_exp / exp_frac / level / hp_frac / msp / csp / csp_frac) は
  `loading_savefile_version_is_older_than(52)` でガードして v51 以前のみ読む。
- **モンスターフォーマットは v50/v51/v52 を `rd_monster_v50()` 1 本で読む**。
  共通ブロックの拡張は `rd_creature_common()` 内部のバージョン分岐で吸収される
  ため、`rd_monster()` の分岐は `older_than(50)` のままでよい。モンスターも
  v52 から能力値配列・MP 等を保存・復元するようになった (従来は未保存)。
- **後方互換**: v49 以前のモンスターは `rd_monster_legacy()`、v50 以降は
  `rd_monster_v50()`。プレイヤーは v50 以前が旧個別読込、v51 以降が
  `rd_creature_common()` + ガード済み個別読込。
- **`SAVEFILE_VERSION` を上げる前に develop の最新を取り込むこと。**
  作業ブランチごとに独立して番号を進めると、**同じ番号で別フォーマットの
  セーブデータが 2 種類生まれ、どちらのビルドでも読めなくなる**。
  実際に develop の `58` (ターゲット/ペット攻撃対象の保存、hengband#6069 相当) と
  パーティ所属の `58` が衝突し、develop で保存したセーブを本ブランチのビルドで
  読むと `wr_player()` 末尾の 3 フィールド分だけストリームがずれ、
  `rd_item()` が `Invalid Baseitem ID is specified! -7935` で落ちた。
  **版番号は `angband-version.h` の一覧の末尾に追記する**ので、
  一覧に自分の番号が既にあるかどうかが衝突検知になる。
- **`SAVEFILE_VERSION` の繰り上げはフォーマット変更と同じコミット・同じビルドで
  行うこと。** フォーマットを変えたまま版番号を据え置いたビルドで一度セーブすると、
  「旧版を名乗るのに新形式の中身を持つ」セーブデータができ、**旧ビルドでも新ビルドでも
  読めない**(版番号での切り分けが原理的に効かない)。実際に開発途中の
  `rightful_owner` 実装 (版番号を 56 のまま新フィールドを書くビルド) で作った
  セーブデータが「SAVE56 形式」を名乗りながら v57 形式のアイテムを含み、
  `持ち物情報を読み込むことができません` で落ちる状態になった。この種の
  セーブデータは救済できないので、検証用のセーブは**版番号を上げた後**に取り直すこと。
- 書込/読込は完全対称が前提。共通ブロックのフィールド追加・順序変更時は
  writer/loader 双方 (および利用する全経路) を同時更新し、必要なら
  バージョンを再度更新すること。`prace`/`pclass` は `NONE` (-1) を取り得る
  ため符号付き `s16b` で保存する (byte 保存は -1 が 255 になり復元不能)。
  共通ブロック拡張時は `wr_creature_common()` に末尾追加し、
  `rd_creature_common()` に対応するバージョンガード付き読込を追加するだけで
  全経路 (プレイヤー・モンスター) に反映される。
- **Godot 版のロード一覧はローダとは別にセーブデータを読む** (`src/main-godot/save-file-scanner.cpp`)。
  ゲームを始めずにタイトル画面でレベル・種族・職業・性格を出すため、ローダの読む順序を
  `rd_base_info()` の性格までなぞっている。**セーブデータの形式を変えたら (特に
  `rd_base_info()` より前と `rd_creature_common()`)、このスキャナも合わせて直すこと**
  (直さないと一覧の表示がずれる。#9320 はスキャナが変愚蛮怒 2.x の版番号で分岐していて
  全項目を読み違えていた)。プレイ時間はヘッダの予約領域 (旧 `sf_system` 等の 12 バイト、
  `src/save/save-header-reserved.h`) に置いており、ローダが読み飛ばすのでセーブデータの
  バージョンは変えていない。この領域に情報を足すときも旗 (`SaveHeaderReservedFlag`) で
  有無を示せばバージョンの更新は不要。
- **残タスク (後続フェーズ)**: 共通化の対象はほぼ完了。残るプレイヤー固有
  シリアライズ (スキル経験値・職業固有データ・徳・インシデント・領域・
  突然変異/特性のフラグ群等) は本質的にプレイヤー専用であり、共通基底には
  含めない方針。今後モンスターにも持たせたいフィールドが出てきた場合に
  個別に `wr_creature_common()` へ移行する。

### アライアンス討伐クエスト (`QuestKindType::KILL_ANY_LEVEL`) — Issue #1139

変愚リファクタリング以来「未使用でかつ機能していない」まま残っていた
`KILL_ANY_LEVEL` を、bakaba のアライアンスシステムに接続した
**「標的アライアンスの構成員をどの階でも規定数倒し、そのアライアンスの戦力指数を削る」**
クエストとして機能させた。

- **標的の保持**: `QuestType::target_alliance` (`AllianceType`、既定 `NONE`)。
  実行中クエストブロックの `r_idx` の直後に `s32b` で保存 (savefile v67)。
  読込は `older_than(67)` なら `NONE`。
- **達成判定** (`quest-completion-checker.cpp`): `check_quest_completion()` は
  `KILL_ANY_LEVEL` かつ `target_alliance != NONE` かつ倒したモンスターの
  `get_alliance_idx() == target_alliance` のとき、**どの階でも**撃破を数える
  (フロア階一致ガードは元から `KILL_ANY_LEVEL` を通す)。
- **戦力削り** (`complete_kill_any_level()`): **撃破のとき** (`is_death == true`) だけ、
  標的アライアンスの `base_power` (基本勢力指数) を**倒した種族の `calc_power()` ぶん削る**
  (下限 0)。`QuestCompletionChecker` の `complete()` は撃破
  (`monster-death.cpp`、`is_death = true`) 以外に **charm (`set_pet`)・テレポートレベル
  (`spells-world.cpp`)・逃走 (`monster-runaway.cpp`)** からも呼ばれるため、これらの
  撃破でない完了契機では**カウント (`cur_num++`) だけ進め戦力は削らない**
  (カウントを進める点は `KILL_NUMBER` / `KILL_ALL` の従来挙動に合わせる)。
  `cur_num` が `max_num` に達したら `complete_quest()` で完了 (威信加算・日記記録・
  達成演出)。階段・報酬は現在フロアに生成しない (`switch_completion()` が
  `{false, false}` を返す) ので「どこでも討伐」の性格に合う。
- **判定・削りの純ロジックは自由関数に抽出**: `quest_counts_alliance_kill(type,
  target, killed)` と `reduce_alliance_power(base_power, subtracted)`
  (`quest-completion-checker.{h,cpp}`)。境界は
  `src/test/dungeon/test-quest-alliance-subjugation.cpp` で検証。
- **到達経路 (第 1 段)**: wizard デバッグコマンド `A`
  (`wiz_create_alliance_subjugation_quest`、`wizard-game-modifier.cpp`) で標的
  アライアンスと撃破数を指定し、空きのランダムクエスト枠 (`RANDOM_QUEST1..10`) に
  `KILL_ANY_LEVEL` クエストを `TAKEN` で割り当てる。`castle_quest()` の
  `KILL_ANY_LEVEL` 受託フローも `target_alliance` ベースのアライアンス名表示に
  改めた (標的は受託前に設定済みが前提)。
- **既定バランスは不変**: クエストデータ (`lib/edit/quests/`) にも動的生成経路にも
  `KILL_ANY_LEVEL` を割り当てる所は無く、現状は上記 wizard コマンドでのみ到達する。
  **ランダムクエスト枠への自動生成 (出現頻度・対象アライアンスの選定) はバランス判断を
  要する後続段**とし、本段では配線しない (モンスターのレベルアップが wizard `L`
  のみで始まり通常バランスを変えなかったのと同じ方針)。
- **保存・表示**: クエスト名は保存されないため、ロード時に `KILL_ANY_LEVEL` なら
  `target_alliance` からアライアンス名を復元する (`quest-loader.cpp`。スロットの JSON 名
  「ランダムクエスト」のままだとクエスト一覧・達成日記に出てしまう)。知識画面の現在の
  クエスト表示 (`knowledge-quests.cpp`) にも `KILL_NUMBER` と同様の進捗 (残り撃破数) を出す。
  Godot のロード一覧スキャナ (`main-godot/save-file-scanner.cpp`) も v67 の 4 バイトを
  読み飛ばすよう合わせてある (合わせないと全ランダムクエスト枠で 4 バイトずれ、以降の
  荒野サイズ等を誤読する)。
- **既知の制限**: クエストフロア内 (`floor.quest_number` が設定済み) では
  `set_quest_idx()` がそのフロアのクエストを優先するため、アライアンス討伐の撃破は
  数えない。通常のダンジョン・荒野では数える。また `set_quest_idx()` は逆順 `find_if` で
  **1 つのクエストしか選ばない**ため、**同じアライアンスを標的とする KILL_ANY_LEVEL を
  2 つ同時に受けると**、ID の大きい方だけがその撃破を数える (他方はそれが完了してから
  数え始める)。これは全クエスト型共通の単一ディスパッチの性質で、現状この重複は wizard
  コマンドでしか作れないため許容する (複数同時討伐を正しく扱うにはディスパッチ自体の
  改修が要り、別提案とする)。
- 旧 `enum` コメント (「ランダムで選ばれた特定のユニークモンスターを倒す」) は実コードと
  矛盾していたので是正した。

---

### チュートリアル (`QuestId::TUTORIAL`)

ゲーム開始時、キャラクターの作成 (クイック・スタート・モンスターとしての開始を含む) の直後に
「チュートリアルから始めますか？」と尋ね、`y` ならクエスト 38 (冒険者の訓練場) に突入した状態で始める
(`ask_tutorial()`、`src/birth/character-builder.cpp`)。突入は `play_game()` の `initial_quest_id` と同じ経路。

- マップと文章は `lib/edit/quests/038_Tutorial.jsonc` だけで調整できる。
- **クエストの凡例 (`legend`) に `message` を書くと、そのマスの床に文章が刻まれ、踏むと表示される** (全クエスト共通)。
  `letter[]` は街の生成と共有のため、そこには載せず `generate_quest_floor_from_json()` が凡例から直接刻む。
  画面の幅で折り返さないよう、半角 70 桁程度までにすること。
- 出口 (`QUEST_EXIT`) を踏むと達成になる。報酬の建物が無いので、その場で `FINISHED` にする。
- **街の条件式 `$LEAVING_QUEST` はチュートリアルからの退出を 0 (通常の開始) として返す**。街のファイルに 38 の開始位置が
  無いと、位置が (0, 0) のまま街に出て落ちるため。
- 開始位置の左隣は必ず床にすること (騎兵・魔獣使いの馬を `init_riding_pet()` がそこに置く)。

---

## 開発フロー

### PR の粒度

1 PR = 1 つの論理的な変更。例：
- `「do_cmd_xxx 系関数の引数を CreatureEntity & に変更」`
- `「is_confused() を CreatureEntity の仮想メソッド化」`

### ブランチ命名

`refactor/` プレフィックスを使用：
- `refactor/creature-entity-status-check`
- `refactor/creature-entity-timed-effects`
- `refactor/creature-entity-damage-unified`

### ビルド確認

ローグライクの性質上、自動テストは困難なため変更後はゲームを起動して基本動作を確認すること。

CI と同等のチェックをローカルで実行するためのスクリプトを `.github/scripts/` に用意している。
スクリプトは Linux 系シェル（`sh`）で実行すること。

#### clang-format 整形チェック

GitHub Actions の `check_format` ジョブと同等の確認を行う。

```bash
sh .github/scripts/check-cpp-format.sh
```

- `clang-format-18` が必要。未インストールの場合は `sudo apt-get install clang-format-18`
  （上流 PR #4215 で clang-format-15 から 18 へ移行。スタイル定義はリポジトリ
  ルートの `.clang-format` を参照する）
- 整形が必要なファイルがある場合は差分を表示して終了コード 1 を返す

#### autotools ビルドテスト

GitHub Actions の `build_test_japanese` ジョブと同等のビルドを行う。

```bash
# デフォルト（g++、-Werror -Wall -Wextra、--disable-pch）
sh .github/scripts/ci-build-test.sh

# コンパイラ・フラグを変更する場合
sh .github/scripts/ci-build-test.sh --cxx clang++-18 --cxxflags "-pipe -O3 -Werror -Wall -Wextra -stdlib=libc++"

# 英語版ビルド
sh .github/scripts/ci-build-test.sh --configure-opts "--disable-pch --disable-japanese"
```

- 依存パッケージ: `sudo apt-get install libncursesw5-dev libcurl4-openssl-dev libc++-18-dev libc++abi-18-dev`
- 内部で `./bootstrap` → `./configure` → `make -j$(nproc)` を順に実行する

#### Windows (MSVC) ビルド確認

MSVC ビルドは `.github/workflows/build-test-with-msvc.yml` を参照。
ローカルでは VisualStudio ソリューションから Debug ビルドを実行して確認する：

```powershell
MSBuild -warnAsError .\VisualStudio\Bakabakaband.sln /t:Rebuild /p:Configuration=Debug
```

#### Godot (GDExtension / SCons) ビルド確認

Godot 4.x 版 (`src/main-godot/` の GDExtension バックエンド) はゲームコア
(`src/`) を共有 DLL/共有ライブラリとしてビルドし、`godot_project/` から
ロードする。autotools / MSVC の端末版ビルドとは**独立**したビルドで、
ビルドシステムはリポジトリルートの `SConstruct` (SCons)。

**CI (`.github/workflows/build-godot-gdextension.yml`) は Linux 向けの
GDExtension ビルドと、Godot headless での拡張の読込確認を行う** (`src/**` /
`SConstruct` / `godot-cpp` / `godot_project/**` を変更する PR のみ)。
SConstruct は `src/` を glob で集めるため、`src/Makefile.am` に載らない孤立
ソースや Godot 版でだけ欠けるシンボルはここで落ちる。Linux ビルドは既定で英語版
(`JP` 未定義) で、日本語版 (`scons japanese=yes`) も `build-japanese` ジョブでビルドと
読込確認を行う。Windows の Godot ビルドは CI 対象外。

```bash
# 依存ツール: SCons 4.x / Python 3.8+ / C++20 対応コンパイラ
#   (Ubuntu 例) sudo apt-get install scons python3
#   (pip 経由)  pip install scons

# 1. godot-cpp サブモジュール (branch 4.3) を取得
git submodule update --init godot-cpp

# 2. GDExtension ライブラリをビルド
scons platform=linux target=template_debug      # Linux デバッグ
scons platform=windows target=template_debug    # Windows デバッグ (既定)
scons platform=linux target=template_release     # リリース
# 並列ビルドは -j$(nproc) を付与

# 3. Godot から起動
godot --path godot_project
```

- ビルド成果物は `bin/bakabakaband.<platform>.<target>.x86_64.<so|dll>` に
  出力され、`godot_project/bakabakaband.gdextension` の `libraries` パスと
  一致する (`.gitignore` 対象)。
- `SConstruct` はゲームコアを glob 収集し、端末版バックエンド
  (`main-win` / `main-unix` / `main-x11` / `main-gcu` 等)・`src/net/`
  (libcurl 依存)・`src/test/` を除外する。GCC では godot-cpp 既定の
  `-fno-exceptions` を除去し `-fexceptions` を付与する等の差異があるため、
  ソース追加・除外時は `SConstruct` の `exclude_*` 集合を更新すること。
- `USE_GODOT` マクロで Godot 版を識別する (`GODOT_RICH_UI` は現在 SConstruct で定義しておらず、
  端末の左側の欄・下段は端末版と同じに描く)。`GODOT_RICH_UI` を定義すると端末ステータス描画を抑制し
  Godot 側の StatusPanel に委ねる分岐が有効になる (コードには残してある)。
- 詳細な設計・移植改変点・既知の制限は
  [`docs/godot-interface.md`](docs/godot-interface.md) を参照。
- **3D インターフェースの基盤 (Epic #9290)**: ゲームコアには表示非依存の観測点だけを足し
  (`src/view/observable-world` / `view-observer` / `screen-state` / `view-event`、
  `src/io/input-intent`)、いずれも未使用時は何もせず乱数・ゲーム状態に触れない。
  **プレイヤーが知り得る情報だけを渡す** (地形は `is_map_terrain_visible()`、クリーチャーは
  `is_visible_on_map()`)。`lite_spot()` / `print_map()` / `apply_raw_damage()` /
  `project()` / 近接の打撃 / `point_target()` / `target_set()` に 1 行の通知・取り出しがあるので、
  **上流マージでこれらを触るときは残すこと**。Godot 側の 3D ビューは
  `godot_project/scripts/dungeon_view_3d.gd` (下のバーの「3D」ボタン / Ctrl+Shift+D)。
  持ち物・装備の一覧など `screen_save()` で地図の上に重ねた画面 (`OVERLAY_MENU`) は 3D のまま
  半透明の窓に写す。範囲は `calc_main_screen_overlay_region()` (`src/term/screen-processor.cpp`) が
  最初の `screen_save()` 時点の画面との差から求めるので、**上流マージで `screen_save()` /
  `screen_load()` を触るときは基準画面の取得・破棄を残すこと**。
  ターゲットの選択・場所の指定 (`TARGETING`) の間は 3D 上に照準の輪と射線を描く。射線は
  `observe_target_path()` (`src/view/observable-world.cpp`) が**プレイヤーの記憶している地形だけで**
  止まる位置を決める (知らない壁では止めない)。
  下のバーの「FPS」ボタン / Ctrl+Shift+F で一人称の視点 (FPS モード、#8805) にもできる。←→ で 45 度回り、
  ↑↓・テンキーは向きに合わせたゲームの方向に直して送る (main.gd の `_handle_first_person_key()`)。
  クリーチャー・プレイヤーは文字を押し出した立体 (`TextMesh`、黒の縁取り付き) と足元のグラデーションの円で描き、
  平行光とプレイヤーの光源で影を落とす (地形は影を落とさない)。床アイテムは同じ立体の文字を床に寝かせて描く。
  タイルを Original32 にしている間は、地形にタイルを貼り、クリーチャー・プレイヤーはタイルの立像、
  床アイテムは寝かせたタイルで描く (スナップショットの `tiles` / `tile` / `player_tile`。
  詳細は `docs/godot-interface.md` の「3D ビューでのタイル」)。
  地形の見た目は `godot_project/data/visuals.jsonc` で、ダンジョンのタグ (`by_dungeon`)・フロアの種類 (`by_floor_kind`)・
  地形フラグ (`by_flag`) ごとに変えられる (#10051。解決の順番は `docs/godot-interface.md` の「ダンジョン・地形フラグごとの見た目」)。
  Godot に届く地形フラグ・ダンジョンのフラグの一覧は `src/view/observable-world.cpp` の `visual_terrain_traits()` /
  `atmosphere_dungeon_traits()` で、**同じ一覧を `tools/godot/terrain-inventory.py` も持つ**ので、足すときは両方を直し、
  `python3 tools/godot/terrain-inventory.py` で `docs/godot-terrain-inventory.md` を作り直すこと (CI が `--check` で確かめる)。
  地形の形 (壁のオートタイル・液体・植物・扉・階段・瓦礫) は `godot_project/scripts/terrain_forms.gd` が手続きで作るローポリのメッシュで、
  定義の `"form"` で選ぶ (#10051 段階 3。詳細は `docs/godot-interface.md` の「地形の形」)。見た目の変化は座標のハッシュで決め、
  ゲームの乱数は使わない。全体を作り直すときはプレイヤーの近くだけを形で描き、残りはフレームごとに描き直すので、
  3D の確認で数を比べる前には `flush_pending_forms()` を呼ぶこと。
  地形の材質は `godot_project/scripts/terrain_materials.gd` (#10051 段階 4。詳細は `docs/godot-interface.md` の「地形のテクスチャと材質」)。
  `texture` の名前は `assets/textures/terrain/<名前>/albedo.*` (CC0 の PBR の組) → `<名前>.png` (生成テクスチャ) →
  `materials[名前].fallback` の順に探す。**`godot_project/assets/` に素材を足したら `godot_project/assets/CREDITS.md` に出典を書くこと**
  (載っていないと CI の `tools/godot/check-asset-credits.py` が落ちる。CC0 と生成したもの以外は入れない)。
  ダンジョンの雰囲気 (霧・環境光・空・パーティクル) は `godot_project/scripts/atmosphere.gd` と `visuals.jsonc` の `"atmosphere"` 節
  (#10051 段階 5)。見え方の判定はゲームの値のまま変えず、色合いと見通しだけを変える。昼夜はスナップショットの `is_daytime`。
  3D の地形は地図を 16 グリッド四方の範囲に分けて `MultiMesh` を持つ (#10051 段階 6。範囲の節は範囲の中心に置き、
  インスタンスの位置は相対。`MultiMesh.custom_aabb` で範囲の外は描かない)。範囲のインスタンスを読むときは
  `_chunk_of()` / `_slot_in_chunk()` を使い、形の部品の層は `layer_id(キー, 範囲)` で引く。性能は `tools/godot/perf-check.gd` で測る。
  `main.gd` はシグナルをつなぎ終えてから `start_game()` でゲームのスレッドを動かす。`_ready()` の途中で動かすと、
  つなぐ前の処理が遅いとき (材質の読込など) に画面の更新を取りこぼし、空の画面のまま止まる。

### 新職業「踊り子」(DANCER) — 変愚 #6314 マージ

上流 hengband PR #6314 の新職業「踊り子」を bakaba へ移植した。MP を持たず、移動で
「拍 (beat)」を溜め、その拍を消費して回避・各種技を発動する CHR 依存・盗賊系スキルの
近接職。`m` の精神コマンド枠 (mindcrafter と同じ枠組み) で技を使う。

**bakaba 固有の enum / id ずれ (重要):**

| 項目 | 上流 | bakaba | 理由 |
|---|---|---|---|
| `PlayerClassType::DANCER` | 29 | **42** (`MAX=43`) | bakaba は 29〜41 に独自職業 (SOLDIER〜CLASSLESS) を既に持つため末尾に追加 |
| 固定アーティファクト `AME_NO_UZUME` (踊り子の城報酬・ローブ) | 272 | **295** | bakaba の既存最大アーティファクト id が 294 のため |
| `SAVEFILE_VERSION` | — | **68** | `dancer_data_type` 保存のため +1 |

- **クラス番号で索引する全テーブルは enum 位置 (末尾) に踊り子を置く**こと。上流の 29 に
  入れると SOLDIER と衝突する。`class-info.cpp` / `birth-explanations-table.cpp` /
  `initial-equipments-table.cpp` / `avatar.cpp` (DANCER→HARMONY+COMPASSION) /
  `random-art-generator.cpp` (DANCER→ROGUE バイアス) 等はいずれも末尾に追加済み。
- `$CLASS` 条件 (`pref-file-expressor.cpp`) は `class_info.title.en_string()` = `"Dancer"`。
  街報酬の `?:[AND [EQU $QUEST1 3] [EQU $CLASS Dancer] ]` はこれで一致する。

**新規ファイル:** `src/player-base/player-dancer.{cpp,h}` (PlayerDancer クラス、メンバ
`CreatureEntity &creature`)、`src/mind/mind-dancer.{cpp,h}` (`cast_dancer_spell` /
`choose_dance`)、`src/player-info/dancer-beat-calculator.{cpp,h}` (純静的計算 `DancerBeat`)、
`src/player-info/dancer-data-type.h` (`dancer_data_type` / `DancerDanceType`)、
`src/test/player-info/test-dancer-beat-calculator.cpp`。`ClassSpecificData` variant に
`std::shared_ptr<dancer_data_type>` を追加し writer/loader に dancer operator を足した。

**ClassSkill のデータ分岐 (gameplay 相違点):** `skill-reader.cpp` はクラス `id` が 0 から
**厳密連続**であることを要求し、`class_skills_info` は `enum2i(pclass)` で索引・未定義クラスは
全ゼロで既定動作する (`info-initializer.cpp` のコメント参照。bakaba は id 0〜28 =
ELEMENTALIST までしか定義せず、29〜41 の独自職業は意図的にスキル定義を持たない)。
踊り子を 42 に置くと 29〜41 が欠番となり reader が「不連続レコード」で落ちるため、
**上流が追加した踊り子の ClassSkill ブロックは削除**し、踊り子も bakaba の他の独自職業と
同じく既定 (ゼロ) 武器スキルで動かす。結果として**踊り子の近接武器熟練度は UNSKILLED 固定**に
なる (上流の盗賊ベース熟練度は再現していない)。忠実に再現するには bakaba の職業 29〜42 の
スキルテーブルを定義する別作業が要る。なお `ClassMagic` は名前ベース (`"name": "DANCER"`,
spell_type NONE) なのでそのまま読める。

**街報酬の配線:** 上流は `.jsonc` 街ファイルだったが bakaba は `.txt` (`lib/edit/towns/`)。
`01_Outpost_Full.txt` / `01_Outpost_Lite.txt` の両方に踊り子報酬を追加した
(盗賊団クエスト 1 = シミター (baseitem 32)、古城クエスト 27 = AME_NO_UZUME (artifact 295))。
Full/Lite で `F:` 書式が違う (Full は `F:a:BUILDING_0:3` + `F:@:FLOOR:3:0:0:0:<art>`、
Lite は `F:b:BUILDING_1:...NONE:15` + `F:!:FLOOR:3:0:0:0:<art>`) ので各ファイルの既存書式に
合わせること。

**上流マージ時の適応 (この移植で踏んだ対応):**

| 上流 | bakaba |
|---|---|
| `PlayerRace(creature)` | `CreatureRace(&creature)` (**ポインタ**を取る。`PlayerRace` は存在しない) |
| `PlayerClass(creature)` | `CreatureClass(creature)` (参照を取る) |
| `try_cmd_attack` 戻り値 `tl::optional` | `do_cmd_attack` 戻り値 `bool` (`return tl::nullopt;` → `return false;`) |
| `#include "system/item/item-entity.h"` | `system/item-entity.h` |
| `#include "system/monster-entity.h"` / `timed-effect/timed-effects.h` | 削除 (`MonsterEntity` 廃止・時限効果は virtual 化) |
| `monster.ml` | `is_visible_on_map()` / `set_visible_on_map()` |
| `monster.cdis` | `Grid::calc_distance(pos, monster.get_position())` |
| `floor.set_monster_timed_effect(m, SLEEP/FAST, v)` | `set_monster_csleep()` / `set_monster_fast()` |

ほかプレイヤーフィールドの getter/setter 化は本書「変愚蛮怒（上流）からのマージ指針」の
変換表に従う。

**CI コンパイラ固有で踏んだ 2 件 (g++ では出ず clang / MSVC でだけ落ちた):**

- **clang-18 `-Wunused-const-variable`**: `cmd-attack.cpp` に移植された
  file-scope の `constexpr std::array MUTATION_ATTACK_METHODS` が未使用
  (`cannot_attack_in_melee` / `do_cmd_attack` が各自ローカルの初期化リストを持つ) で、
  clang (libc++ / libstdc++ 両方) が `-Werror` で落ちた。g++ は名前空間スコープの
  未使用 const を既定で警告しない。**不要な定数は残さず削除**した。
- **MSVC `C4626` / `C5027` / `C4625` (`/Wall` + `-warnAsError`)**: `PlayerDancer` は
  参照メンバ (`CreatureEntity &creature`) を持つため copy/move 代入演算子が暗黙 delete
  され (`C4626` / `C5027`)、MSVC がそれを警告として昇格させて落ちた。さらに代入を
  `= delete` と明示すると今度は copy コンストラクタが暗黙 delete され `C4625` が出る。
  兄弟クラス `CreatureClass` (`player-class.h`) と同じく **rule-of-five を全て明示**して
  解消: `PlayerDancer(const&) = default;` / `PlayerDancer(&&) = default;` /
  `operator=(const&) = delete;` / `operator=(&&) = delete;`。**参照メンバを持つ
  新規クラスは必ずこの 4 行を書くこと** (g++ / clang は出さないので CI でだけ露見し、
  1 行ずつ足すと別の `C46xx` が芋づる式に出る)。

**検証:** g++-14 フルビルド成功、`hengband-test` 957 ケース / 91089 アサーション 0 失敗、
`--output-spoilers` の JSON ロードにエラーなし (以降の mon-info spoiler の segfault は
本変更と無関係の既知問題)。clang-18 (libc++ / libstdc++) と MSVC は上記 2 件の修正で
CI を通した。

---

## 変愚蛮怒（上流）からのマージ指針

### 背景

bakabakaband は変愚蛮怒（Hengband, https://github.com/hengband/hengband ）をベースにした派生作品であり、
歴史的に上流の修正・機能追加を手動チェリーピックで取り込んできた。しかし近年の
CreatureEntity 統合リファクタリング（`PlayerType *` → `CreatureEntity &`、`p_ptr` 廃止、
`MonsterEntity` 吸収、時限効果の enum 統一等）により **直接のチェリーピックは衝突が
多発し不可能** となっている。

本節では、変愚蛮怒の更新を継続的に取り込むための標準手順を定義する。

### セットアップ：上流リモートの追加

変愚蛮怒を `hengband` という名前のリモートとして追加する（初回のみ）。

```bash
git remote add hengband https://github.com/hengband/hengband.git
git remote set-url --push hengband DISABLED  # 誤 push 防止
git fetch hengband
```

確認:

```bash
git remote -v
# origin   https://github.com/deskull-m/bakabakaband.git (fetch)
# origin   https://github.com/deskull-m/bakabakaband.git (push)
# hengband https://github.com/hengband/hengband.git (fetch)
# hengband DISABLED (push)
```

### 定期取得

```bash
git fetch hengband
```

主要ブランチは `hengband/develop`。リリース済みバージョンは `hengband/master` を参照。

### マージ対象の特定

マージ対象となる ISSUE は、タイトルに「変愚「...」のマージ」を含むものが中心。
GitHub 検索で列挙できる：

```
is:issue is:open 変愚 マージ in:title
```

各 ISSUE 本文に上流 PR 番号（例: `#5323`）が記載されているので、それを基に
対応する上流コミットを特定する。

```bash
# 上流 PR に含まれるコミット範囲を取得
git log hengband/develop --grep="#5323" --oneline
# または上流 PR のマージコミットから辿る
git log hengband/develop --oneline --first-parent | grep 'Merge pull request #5323'
```

### マージ手順

#### Step 1: 上流コミット範囲の特定

上流 PR のマージコミットを見つけ、そのマージコミットに含まれる実コミット群を確認する。

```bash
# マージコミットを特定
MERGE_SHA=$(git log hengband/develop --first-parent --grep="pull request #5323" --format=%H | head -1)
# マージに含まれるコミット一覧
git log $MERGE_SHA^..$MERGE_SHA^2 --oneline
```

#### Step 2: 作業ブランチの作成

マージ対象ごとに専用ブランチを切る。命名規則は `merge/hengband-<PR番号>-<要約>`。

```bash
git checkout -b merge/hengband-5323-terrain-flag-rename
```

#### Step 3: チェリーピック試行（競合前提）

コミットを 1 つずつチェリーピックする。衝突は前提なので `--no-commit` で停止させて
差分を精査する方針が望ましい。

```bash
git cherry-pick --no-commit <commit-sha>
# 衝突発生 → 手動で差分吸収（下記 Step 4）
```

競合なくピックできる低リスクな変更（jsonc データファイル、リソース、ドキュメント等）は
そのまま通常のチェリーピックでよい：

```bash
git cherry-pick <commit-sha>
```

#### Step 4: 差分吸収（リファクタリング由来の衝突解決）

bakabakaband 側と上流側でよくある構造的差異を以下のルールで機械的に置換する。
この作業は Claude Code に以下を指示して代行させられる：

**指示例:**
> 以下のパッチを bakabakaband の構造に合わせて適応してください。
> `PlayerType *player_ptr` → `CreatureEntity &creature`、`p_ptr` → `PlayerType::get_instance()`、
> `player_ptr->hero` → `creature.get_timed_effect(CreatureTimedEffect::HERO)` 等の置換を
> 実施し、最終的にコンパイル可能な形にしてください。

**主要な変換マッピング**:

| 上流（変愚蛮怒） | bakabakaband |
|---|---|
| `PlayerType *player_ptr` 引数 | `CreatureEntity &creature` |
| `player_ptr->field` | `creature.field` |
| `p_ptr->field` | `PlayerType::get_instance().field` |
| `p_ptr` / `*p_ptr` 引数 | `PlayerType::get_instance()` |
| `MonsterEntity *m_ptr = &floor.m_list[idx]` | `auto &monster = floor.m_list[idx]`（`CreatureEntity &`） |
| `m_ptr->field` | `monster.field` |
| `MonsterEntity` の直接使用 | `CreatureEntity`（大抵の場面で互換） |
| `player_ptr->current_floor_ptr` | `creature.get_floor()` |
| `player_ptr->hero`, `player_ptr->blessed`, `player_ptr->invuln` 等の直接 TIME_EFFECT フィールド | `creature.get_timed_effect(CreatureTimedEffect::HERO)` 等 |
| `player_ptr->hero = v` 等の代入 | `creature.set_timed_effect(CreatureTimedEffect::HERO, v)` |
| `MonsterTimedEffect::SLEEP` | `CreatureTimedEffect::SLEEP_OR_PARALYSIS` |
| `MonsterTimedEffect::FAST` | `CreatureTimedEffect::ACCELERATION` |
| `MonsterTimedEffect::SLOW` | `CreatureTimedEffect::DECELERATION` |
| `MonsterTimedEffect::STUN/CONFUSION/FEAR/INVULNERABILITY` | 同名 `CreatureTimedEffect::XXX`（`MonsterTimedEffect` 自体は削除済み） |
| `MONSTER_TIMED_EFFECT_RANGE` | `MONSTER_TIMED_EFFECT_LIST` |
| `player_ptr->mimic_form` | `creature.get_mimic_form()` / `set_mimic_form()` |
| `is_hero(player_ptr)` 等の古い自由関数 | `creature.is_hero()` 等の仮想メソッド |
| `take_hit(player_ptr, ...)` | `take_hit(creature, ...)` |
| `mon_take_hit_mon(...)` | `MonsterDamageProcessor(creature, ...).mon_take_hit(...)` |
| `has_resist_fire(creature)` 等の自由関数呼出 | `creature.has_resist_fire()` 等の virtual メンバ |
| `has_immune_fire(creature)` / `has_vuln_fire(creature)` | `creature.has_immune_fire()` / `creature.has_vuln_fire()` |
| `has_pass_wall(creature)` / `has_two_handed_weapons(creature)` 等の装備集計 | `creature.has_pass_wall()` / `creature.has_two_handed_weapons()` 等 |
| `has_reflect(creature)` / `has_sh_fire(creature)` / `has_down_saving(creature)` 等 | `creature.has_reflect()` / `creature.has_sh_fire()` / `creature.has_down_saving()` 等 |
| `creature.muta.has(X)` / `creature.cursed.has(X)` 等の構造体メンバ直接 | `creature.get_mutations().has(X)` / `creature.get_cursed_flags().has(X)` 等の virtual アクセサ |
| `creature.race->X` / `(*creature.personality).X` / `(*creature.pclass_ref).X` | `creature.get_race_info()->X` / `(*creature.get_personality_info()).X` / `(*creature.get_class_info()).X` |
| `creature.skill_sav` / `creature.skill_dis` 等の直接読み取り | `creature.get_skill_save()` / `creature.get_skill_disarm()` 等 |
| `creature.see_infra` の直接読み取り | `creature.get_infravision()` |
| `creature.telepathy` / `creature.esp_*` の直接読み取り | `creature.has_telepathy()` / `creature.has_esp_*()` (代入は直接フィールドのまま) |
| `creature.see_inv` / `creature.can_swim` / `creature.levitation` の直接読み取り | `creature.can_see_invisible()` / `creature.has_can_swim()` / `creature.has_levitation()` |
| `creature.free_act` / `creature.anti_magic` / `creature.anti_tele` 等の BIT_FLAGS 読み取り | `creature.has_free_act()` / `creature.has_anti_magic()` / `creature.has_anti_tele()` 等 |
| `creature.regenerate` / `creature.hold_exp` / `creature.slow_digest` 等 | `creature.has_regen_flag()` / `creature.has_hold_exp()` / `creature.has_slow_digest_flag()` 等 (フィールド値読取り、`_flag` 等のサフィックス注意) |
| `creature.lite` / `creature.warning` / `creature.impact` / `creature.earthquake` の読み取り | `creature.has_lite_flag()` / `creature.has_warning_flag()` / `creature.has_impact_flag()` / `creature.has_earthquake_flag()` (FLAG_CAUSE_* ビットマスクとして使う場合は直接フィールドのまま残置) |
| `creature.see_nocto` / `creature.dec_mana` / `creature.easy_spell` 等 | `creature.has_see_nocto()` / `creature.has_dec_mana()` / `creature.has_easy_spell()` 等 |
| `creature.special_attack & ATTACK_XXX` | `creature.has_special_attack(ATTACK_XXX)` (代入は直接フィールドのまま) |
| `creature.special_defense & DEFENSE_XXX` | `creature.has_special_defense(DEFENSE_XXX)` |
| `creature.effects()->stun().current()` 等の値読取り | `creature.get_timed_effect(CreatureTimedEffect::STUN)` 等 (HALLUCINATION/CUT/POISON も enum に追加済み) |
| `creature.effects()->stun().reset()` の値クリア | `creature.set_timed_effect(CreatureTimedEffect::STUN, 0)` |
| `creature.effects()->cut().is_cut()` / `effects()->poison().is_poisoned()` | `creature.is_cut()` / `creature.is_poisoned()` (Phase 2 系の virtual) |
| `PlayerType::get_timed_effect()` / `set_timed_effect()` のオーバーライド | bakabakaband 側では基底クラスに分岐ロジック統一済みのため不要 (PlayerType オーバーライドは廃止) |
| `DungeonFeatureType::BIG` | `DungeonFeatureType::LARGEST` (上流 PR #5360 で改名済) |
| `small_levels` / `empty_levels` / `always_small_levels` / `ironman_small_levels` / `ironman_empty_levels` | `allow_smallest_floor` / `allow_arena_floor` / `always_small_floor` / `ironman_smallest_floor` / `ironman_force_arena_floor` (上流 PR #5360 91177e87f) |
| `GameOption` の旧 `(set, bits)` 引数 | `GameOption` の `GameOptionType::XXX` 列挙 (上流 PR #5363/#5364 で導入。bakabakaband 独自 `MONSTER_TOMBSTONES` (66) / `IRONMAN_ALLIANCE_HOSTILITY` (211) 追加済) |
| `misc_to_attr[256]` / `misc_to_char[256]` 個別配列 | `misc_to_display_symbol[256]` (DisplaySymbol) → 後に `ds_bolt[256]` に改名 (上流 PR #5352) |
| `ItemEntity *ref_item(...)` | `std::shared_ptr<ItemEntity> ref_item(...)` (上流 PR #5339) |
| `ItemEntity *choose_object(...)` | `std::pair<std::shared_ptr<ItemEntity>, short> choose_item(...)` (上流 PR #5339; 関数名も改名) |
| `wield_slot(creature, ItemEntity *)` | `wield_slot(creature, const ItemEntity &)` (上流 PR #5339) |
| `ae_type::o_ptr` (ItemEntity *) | `ae_type::item` (`std::shared_ptr<ItemEntity>`) + コンストラクタ + `decide_activation_level()` メソッド (上流 PR #5339) |
| `cosmic_cast_off(creature, ItemEntity **)` | `cosmic_cast_off(creature, const ItemEntity &)` 戻り値 `std::shared_ptr<ItemEntity>` (上流 PR #5342) |
| `curse_weapon_object(creature, bool, ItemEntity *)` / `enchant_equipment(ItemEntity *, ...)` | 引数を `ItemEntity &` 参照に変更 (上流 PR #5342) |
| `switch_activation(..., ItemEntity **, ...)` 戻り値 `bool` | `switch_activation(..., const ItemEntity &, ...)` 戻り値 `std::pair<bool, std::shared_ptr<ItemEntity>>` (上流 PR #5342) |
| `activate_artifact(creature, ItemEntity *)` 戻り値あり | `activate_artifact(creature, std::shared_ptr<ItemEntity> &)` 戻り値廃止 (上流 PR #5342) |
| `concptr ANGBAND_SYS/KEYBOARD/GRAF` | `std::string_view ANGBAND_SYS/KEYBOARD/GRAF` (上流 PR #5354) |
| `monster.get_monster_profile().ml` | `monster.is_visible_on_map()` (読取り) / `monster.set_visible_on_map(bool)` (書込み) (フェーズ 7) |
| `creature.get_monster_profile().alliance_idx` / `.sub_align` / `.parent_m_idx` / `.smart` / `.hold_o_idx_list` 読取り | `creature.get_alliance_idx()` / `get_sub_align()` / `get_parent_m_idx()` / `get_smart_flags()` (read-only) (フェーズ 9) |
| `creature.spell_exp[idx]` / `creature.skill_exp[key]` / `creature.weapon_exp[tval][sval]` 読取り | `creature.get_spell_exp(idx)` / `get_skill_exp(skill)` / `get_weapon_exp(tval, sval)` (フェーズ 10) |
| `MonsterProfile::hold_o_idx_list` / `ItemEntity::held_m_idx` 経由のモンスター所持 | `monster.inventory[INVEN_TOTAL]` 直接、`monster.store_item(item)` / `monster.acquire_item(item)` / `monster.drop_all_inventory(dropper)` (フェーズ A 完了で廃止) |
| `monster_drop_carried_objects(creature, monster)` | `monster.drop_all_inventory(creature)` (提案 17 で free function ラッパ削除) |
| `store_item_to_inventory(creature, item_ptr)` | `creature.store_item(item)` (提案 17 で OO 形式に統一)。free function は inventory-object.cpp 内部のみ残置 |
| `check_store_item_to_inventory(creature, item_ptr)` | `creature.can_store_item(item)` (提案 17) |
| `creature.effects()->protection().current()` | `creature.get_timed_effect(CreatureTimedEffect::PROTECTION)` (PlayerProtection も統一 API 経由) |
| 個別ターゲット選定の m_list 走査ループ | `creature.find_nearest_creature(predicate, require_projectable)` / `creature.has_visible_creature(predicate)` / `creature.collect_creatures(predicate)` (提案 14 / 14b) |
| `monster.get_monster_profile().mflag2.has(MonsterConstantFlagType::X)` 読取り | `monster.has_constant_flag(...)` あるいは個別 virtual `is_kage()` / `is_chameleon()` / `is_huge()` / `is_large()` / `is_small()` / `is_fat()` / `is_gaunt()` / `is_lightweight()` / `is_naked()` / `is_zombified()` / `is_illegal_modified()` / `is_santa()` / `is_angered()` / `is_waifuized()` / `is_quylthlug_born()` / `is_defecated()` / `is_vomited()` / `has_noflow()` / `is_nogeno()` 等 (提案 15 / 15b) |
| `monster.get_monster_profile().mflag2.set(...)` / `.reset(...)` 書込 | `monster.set_constant_flag(flag)` / `monster.reset_constant_flag(flag)` / 初期化リスト版 `set_constant_flags({...})` / `reset_constant_flags({...})` (提案 18) |
| `monster.get_monster_profile().mflag2 = bits` 一括代入 | `monster.set_all_constant_flags(bits)` / 取得は `get_all_constant_flags()` (提案 20)。savefile 復元での bool 代入は `assign_constant_flag(flag, bool)` |
| `monster.get_monster_profile().mflag.has(...)` 読取 / `.set(...)` 書込 | `monster.has_temporary_flag(flag)` / `set_temporary_flag(flag)` / `reset_temporary_flag(flag)`、個別 virtual `is_in_view()` / `is_marked_for_los()` / `is_sensed_by_esp()` / `was_present_at_turn_start()` / `has_prevent_magic()` / `has_sanity_blast()` (提案 16) |
| `monster.get_monster_profile().mflag.clear()` / `mflag2.clear()` 一括クリア | `clear_temporary_flags()` / `clear_constant_flags()` (提案 20) |
| `monster.get_monster_profile().alliance_idx = X` / `.sub_align = X` / `.parent_m_idx = X` 書込 | `set_alliance_idx(X)` / `set_sub_align(X)` / `add_sub_align(mask)` / `set_parent_m_idx(X)` (提案 9b) |
| `monster.get_monster_profile().smart.set(...)` / `.clear()` | `monster.add_smart_flag(flag)` / `monster.clear_smart_flags()` (提案 9b) |
| `monster.get_monster_profile().transform_r_idx = X` / `.transform_hp_threshold = X` / `.has_transformed = X` / `.death_count = X` | `set_transform_r_idx(X)` / `set_transform_hp_threshold(X)` / `set_has_transformed(X)` / `set_suicide_countdown(X)`、減算は `decrement_suicide_countdown()`、読取は `get_transform_r_idx()` / `get_transform_hp_threshold()` / `has_transformed()` / `get_suicide_countdown()` (提案 19。自壊カウンタは旧 `get_death_count()` 等から改名済み。**プレイヤーの死亡回数 `creature.death_count` とは別物**) |
| `monster.r_idx = X` / `monster.ap_r_idx = X` 書込 | `monster.set_r_idx(X)` / `monster.set_ap_r_idx(X)`、両方同期は `monster.polymorph_to(X)` (提案 22) |
| `monster.r_idx == X` / `monster.ap_r_idx` 読取り (`m_ptr->r_idx` 含む) | `monster.get_r_idx() == X` / `monster.get_ap_r_idx()` / `m_ptr->get_r_idx()` 等の getter 経由 (提案 28 / 28b) |
| `creature.riding = X` 書込 (compaction/floor 切替等の付替え) | `creature.set_riding(X)` (提案 22)。通常の騎乗開始/終了は `creature.ride_monster(X)` |
| `creature.riding == 0` / `creature.riding` 読取り (`m_ptr->riding` 含む) | `creature.get_riding() == 0` / `creature.get_riding()` 経由 (提案 28 / 28b) |
| `MonsterProfile` 直接アクセス (`get_monster_profile().X`) | **提案 21 でメンバ private 化済み。** CreatureEntity の virtual API 経由でのみアクセス可能。例外は `friend` 宣言された `CreatureEntity` 自身、`MonsterLoader50`、`MonsterWriter` |
| `creature.age = X` / `creature.ht = X` / `creature.wt = X` / `creature.prestige = X` 書込 | `creature.set_age(X)` / `set_ht(X)` / `set_wt(X)` / `set_prestige(X)`、加算は `add_age(d)` / `add_prestige(d)`、`prestige /= N` は `divide_prestige(N)` (提案 24) |
| `creature.inven_cnt` / `creature.equip_cnt` フィールド | **提案 25 でフィールド廃止。** `creature.get_inven_cnt()` / `creature.get_equip_cnt()` を呼ぶ。インベントリ変更時の cnt 同期は不要 (inventory[] から自動計算) |
| `creature.ambush_flag = X` / `creature.food = X` / `creature.town_num = X` / `creature.level = X` 書込 | `creature.set_ambush_flag(X)` / `set_food(X)` / `set_town_num(X)` / `set_level(X)` (提案 26) |
| `creature.max_plv = X` / `creature.msp = X` 書込 | `creature.set_max_plv(X)` / `creature.set_max_mp(X)` (提案 27、msp は提案 6 で `max_mp` に改名) |
| `creature.exp = X` / `creature.max_exp = X` / `creature.max_max_exp = X` 書込 | `creature.set_exp(X)` / `set_max_exp(X)` / `set_max_max_exp(X)` (提案 27) |
| `creature.au [+\-/]= X` / `creature.csp [+\-]= X` の compound assignment | `creature.set_au(X)` / `add_au(X)` / `sub_au(X)` / `divide_au(X)`、`set_current_mp(X)` / `add_current_mp(X)` / `sub_current_mp(X)` (提案 27b。csp は提案 6 で `current_mp` に改名)。約 110 箇所の `+=` / `-=` を移行済み |
| `creature.csp` / `creature.msp` / `creature.csp_frac` 読取り (上流の MP フィールド) | `creature.get_current_mp()` / `creature.get_max_mp()` / `current_mp_frac` (提案 6 でフィールドを `current_mp` / `max_mp` / `current_mp_frac` に改名。get/set/add/sub も `*_current_mp` / `*_max_mp` 系へ。**上流マージ時は `csp`→`current_mp`、`msp`→`max_mp` の置換が必要**) |
| `creature.num_blow[hand]` / `creature.num_fire` / `creature.to_m_chance` / `creature.cur_lite` 読取り | `creature.get_num_blow(hand)` / `get_num_fire()` / `get_to_m_chance()` / `get_cur_lite()` (提案 39) |
| `creature.num_blow[hand] = X` / `num_fire = X` 等の書込 | `creature.set_num_blow(hand, X)` / `set_num_fire(X)` / `set_to_m_chance(X)` / `set_cur_lite(X)` (提案 39) |
| `creature.cumber_armor` / `cumber_glove` 読取り | `creature.is_cumber_armor()` / `is_cumber_glove()` (提案 39) |
| `creature.heavy_wield[hand]` / `is_icky_wield[hand]` / `is_icky_riding_wield[hand]` 読取り | `creature.is_heavy_wield(hand)` / `is_icky_wield(hand)` / `is_icky_riding_wield(hand)` (提案 39) |
| `creature.riding_ryoute` / `creature.monlite` 読取り | `creature.is_riding_ryoute()` / `creature.is_monlite()` (提案 39) |
| `creature.is_icky_wield[hand]` / `is_icky_riding_wield[hand]` フィールド | **提案 39 でフィールド名を `icky_wield[hand]` / `icky_riding_wield[hand]` にリネーム。** メソッドからの読取りは `is_X(hand)` 経由のみ |
| `creature.ac = X` / `m_ptr->ac = X` 書込 | `creature.set_ac(X)` (提案 39)。`ac` フィールドの直接読取りは public 残置 (io-dump 用) |
| `creature.muta.has(X)` / `creature.trait.has(X)` 読取 | `creature.has_mutation(X)` / `creature.has_trait(X)` (提案 44) |
| `creature.muta.set(X)` / `creature.muta.reset(X)` / `creature.muta.clear()` 書込 | `creature.add_mutation(X)` / `creature.remove_mutation(X)` / `creature.clear_mutations()` (提案 44)。trait 系も同様 (`add_trait` / `remove_trait` / `clear_traits`) |
| `creature.muta = flags` / `creature.trait = flags` 一括代入 | `creature.set_mutations(flags)` / `creature.set_traits(flags)` (提案 44。savefile load 用) |
| `creature.cursed.has(X)` / `creature.cursed_special.has(X)` 読取 | `creature.has_curse(X)` / `creature.has_curse_special(X)` (提案 44) |
| `creature.cursed.set(CurseTraitType::X)` 単一フラグ | `creature.add_curse(CurseTraitType::X)` (提案 44) |
| `creature.cursed.set(obj_curse_flags)` 一括 OR-in | `creature.add_curses(obj_curse_flags)` (提案 44。bulk OR-in 専用) |
| `creature.cursed.reset(X)` / `creature.cursed.clear()` 書込 | `creature.remove_curse(X)` / `creature.clear_curses()` (提案 44)。cursed_special 系も同様 |
| `creature.cursed = flags` 一括代入 | `creature.set_curses(flags)` (提案 44。savefile load 用) |
| `creature.patron` 読取 / `creature.patron = X` 書込 | `creature.get_patron()` / `creature.set_patron(X)` (提案 44。Birther 等の他構造体の `patron` フィールドは別物で migration 対象外) |
| `creature.pet_extra_flags & PF_X` / `any_bits(creature.pet_extra_flags, PF_X)` 読取 | `creature.has_pet_extra_flag(PF_X)` (提案 40) |
| `creature.pet_extra_flags \|= PF_X` 書込 | `creature.add_pet_extra_flag(PF_X)` (提案 40) |
| `creature.pet_extra_flags &= ~PF_X` 書込 | `creature.remove_pet_extra_flag(PF_X)` (提案 40) |
| `creature.pet_extra_flags = value` 一括代入 | `creature.set_pet_extra_flags(value)` (提案 40。savefile load 用) |
| `creature.pet_extra_flags` 全体読取 | `creature.get_pet_extra_flags()` (提案 40。savefile save 用) |
| `(creature.pet_extra_flags & MASK) != MASK` (全ビットセット判定) | `!creature.has_pet_extra_flag(A) \|\| !creature.has_pet_extra_flag(B)` 等の個別判定に分解 (提案 40) |
| `creature.pet_follow_distance` / `creature.pet_t_m_idx` / `creature.riding_t_m_idx` 読取 | `creature.get_pet_follow_distance()` / `get_pet_t_m_idx()` / `get_riding_t_m_idx()` (提案 40) |
| 同上書込 | `creature.set_pet_follow_distance(X)` / `set_pet_t_m_idx(X)` / `set_riding_t_m_idx(X)` (提案 40) |
| `creature.health_who` | **提案 40 でフィールド削除** (デッドフィールドだった) |
| `creature.old_lite` / `old_race1/2` / `old_realm` / `old_spells` 読取 | `creature.get_old_lite()` / `get_old_race_flags1/2()` / `get_old_realm()` / `get_old_spells()` (提案 42) |
| 同上書込 | `creature.set_old_lite(X)` / `set_old_race_flags1/2(X)` / `set_old_realm(X)` / `set_old_spells(X)` (提案 42) |
| `creature.old_cumber_armor` / `old_cumber_glove` / `old_heavy_shoot` / `old_riding_ryoute` / `old_monlite` 読取 | `creature.was_cumber_armor()` / `was_cumber_glove()` / `was_heavy_shoot()` / `was_riding_ryoute()` / `was_monlite()` (提案 42) |
| `creature.old_heavy_wield[hand]` / `old_icky_wield[hand]` / `old_riding_wield[hand]` 読取 | `creature.was_heavy_wield(hand)` / `was_icky_wield(hand)` / `was_icky_riding_wield(hand)` (提案 42) |
| 同上書込 | `creature.set_was_heavy_wield(hand, X)` / `set_was_icky_wield(hand, X)` / `set_was_icky_riding_wield(hand, X)` (提案 42)、scalar bool は `set_was_X(value)` |
| `creature.old_realm \|= 1U << X` / `old_race1 \|= ...` 単一ビット追加 | `creature.set_old_realm(creature.get_old_realm() \| (1U << X))` (提案 42。意味的な単純化のため raw 操作を保持) |
| `creature.old_food_aux` | **提案 42 でフィールド削除** (デッドフィールドだった) |
| `creature.action` 読取 / `creature.action = X` 書込 | `creature.get_action()` / `creature.set_action(X)` (提案 43)。`.action` を持つ他構造体 (TerrainCharacteristics / autopick / cmd / DungeonDefinition 等) は別物で migration 対象外 |
| `creature.running` / `creature.resting` 読取 / 書込 | `creature.get_running()` / `set_running(X)` / `get_resting()` / `set_resting(X)` (提案 43)。`++` / `--` は `set_X(get_X() ± 1)` 形式に展開 |
| `creature.is_fired` 読取 / 書込 | `creature.is_fired()` / `creature.set_is_fired(X)` (提案 43。**フィールド名を `is_fired` → `fired` にリネーム**) |
| `creature.timewalk` / `creature.now_damaged` / `creature.playing` / `creature.leaving` / `creature.teleport_town` / `creature.sutemi` 読取 | `creature.is_timewalking()` / `is_now_damaged()` / `is_playing()` / `is_leaving()` / `is_teleport_town()` / `is_sutemi()` (提案 43) |
| 同上書込 | `creature.set_timewalking(X)` / `set_now_damaged(X)` / `set_playing(X)` / `set_leaving(X)` / `set_teleport_town(X)` / `set_sutemi(X)` (提案 43) |
| `creature.level_up_message` 読取 / 書込 | `creature.has_level_up_message()` / `set_level_up_message(X)` (提案 43) |
| `creature.monk_notify_aux` / `creature.fishing_dir` / `creature.yoiyami` 読取 / 書込 | `creature.get_monk_notify_aux()` / `get_fishing_dir()` / `get_yoiyami()` / `set_X(value)` (提案 43)。yoiyami の `\|=` は `set_yoiyami(get_yoiyami() \| X)` |
| 状態異常/バフ setter 内の 2 人称 `msg_print(_("あなたは…", "You …"))` | `creature.notify_self(2人称文)`、3 人称文がある状態なら `creature.notify_self(2人称文, _("%s^は…", "%s^ …"))` (提案 D2)。プレイヤーは 2 人称、モンスターは視認時のみ 3 人称で表示される |
| `teleport_player(creature, dis, mode)` / `teleport_away(player, m_idx, ...)` (被対象の型が不定な文脈) | `teleport_creature(target, dis, mode)` / `teleport_creature_to(target, pos, mode)` (提案 D3)。型が確定している call site は従来の個別関数のままでよい |

**GCC 固有の注意**:
上流は MSVC 前提のことが多く、`<cstdint>` 等のインクルード漏れがあれば追加する。

#### Step 5: ビルド・フォーマット確認

```bash
sh .github/scripts/check-cpp-format.sh
sh .github/scripts/ci-build-test.sh
```

エラーが出たら Step 4 に戻り、変換漏れを補修する。

#### Step 6: コミット

チェリーピック元のコミットメッセージを保ちつつ、bakabakaband 側の改変内容を明記する。

```bash
git commit -m "$(cat <<'EOF'
merge: [上流タイトル]（hengband#5323 相当）

変愚蛮怒 PR #5323 の内容を bakabakaband 構造に適応してマージ。

上流コミット: abc1234 (hengband/develop)
主な型変換:
- PlayerType *player_ptr → CreatureEntity &creature
- TIME_EFFECT 直接フィールド → get/set_timed_effect()
EOF
)"
```

#### Step 7: ISSUE への報告・クローズ

対応する ISSUE（例: #8166）にコメントして PR を作成、マージ後に ISSUE をクローズする。

### よくある落とし穴

1. **`MonsterEntity` 残存**: 上流では `MonsterEntity` クラスが存在するが bakabakaband では廃止済み。
   フィールド数や継承関係に差があるため、`CreatureEntity` への置換時にフィールド名・
   アクセス方法が変わっていないか要確認。

2. **`get_floor()` と `current_floor_ptr` の混在**: 上流は直接メンバ参照、bakabakaband は
   アクセサ必須。`.current_floor_ptr` を `.get_floor()` に、`*creature.current_floor_ptr` を
   `*creature.get_floor()` に変換する。

3. **直接 TIME_EFFECT フィールドの廃止**: 上流の
   `creature.hero` / `creature.invuln` / `creature.oppose_fire` 等の
   直接フィールド、および `creature.word_recall` / `creature.alter_reality`
   は bakabakaband では削除済み。全て `creature.get_timed_effect(...)` /
   `creature.set_timed_effect(...)` 経由で扱うこと。ストレージは
   `CreatureEntity::timed_effects_map` に集約されている。

4. **`MonsterTimedEffect` enum および `MonsterProfile::mtimed` の廃止**:
   上流にはこれらがあるが bakabakaband では削除済み。`CreatureTimedEffect`
   に統合されており、プレイヤー・モンスターとも `timed_effects_map`
   を共有する。

5. **グローバル `p_ptr` の廃止**: bakabakaband では `extern PlayerType *p_ptr` が存在しない。
   `PlayerType::get_instance()` に置換する必要がある。

6. **状態チェック自由関数の virtual メンバ化**: `has_resist_*(creature)` /
   `has_immune_*(creature)` / `has_vuln_*(creature)` / `has_pass_wall(creature)` 等の
   引数 1 個の状態チェック自由関数は bakabakaband では `creature.has_resist_X()` の
   ような virtual メンバに変換済み。自由関数自体は player-status-flags.cpp に残存し
   委譲に使われているため動作はするが、新規 call site は virtual メンバ形式で書くこと。
   モンスター時は MonraceDefinition の resistance_flags / feature_flags / misc_flags /
   brightness_flags 由来の値を返すため、プレイヤーと同じ呼出形でモンスター情報も取れる。

7. **構造体メンバへの直接アクセスから virtual アクセサへ**:
   - `creature.muta.has(X)` → `creature.get_mutations().has(X)`
   - `creature.cursed.has(X)` → `creature.get_cursed_flags().has(X)`
   - `creature.race->X` → `creature.get_race_info()->X`
   - `(*creature.personality).X` → `(*creature.get_personality_info()).X`
   - `(*creature.pclass_ref).X` → `(*creature.get_class_info()).X`

   読み取り箇所は virtual アクセサ経由が標準。書き込み (`creature.muta.set(X)` 等) は
   フィールド直接のままで OK。

8. **スキル・赤外線視・テレパシー・特殊攻撃防御の読取りは virtual 経由**:
   `creature.skill_sav` / `creature.see_infra` / `creature.telepathy` /
   `creature.special_attack & FLAG` 等の読取りは
   `creature.get_skill_save()` / `creature.get_infravision()` /
   `creature.has_telepathy()` / `creature.has_special_attack(FLAG)` に変換済み。
   **提案 33 完了で telepathy / esp_* / 装備集計 BIT_FLAGS / special_attack
   の書き込みも `set_X(BIT_FLAGS)` / `add_special_attack(flag)` /
   `remove_special_attack(flag)` virtual 経由に統一済み。**
   フィールド直接アクセスは private 化されており不可。

9. **PlayerType::get_timed_effect() オーバーライドの廃止**: 上流では PlayerType が
   この virtual を override して TimedEffects オブジェクト経由でアクセスしているが、
   bakabakaband では基底クラス CreatureEntity::get_timed_effect() に分岐ロジック
   (TimedEffects オブジェクト優先 / フォールバック map) を集約済みで、PlayerType
   オーバーライドは削除されている。上流からこのオーバーライドを取り込もうとする
   差分は無視するか基底クラス側で吸収すること。

10. **HALLUCINATION/CUT/POISON が CreatureTimedEffect に追加済み**:
    上流ではこれらは TimedEffects オブジェクト経由のみだが、bakabakaband では
    `CreatureTimedEffect` enum に追加されており、`get/set_timed_effect()` 統一 API
    でも扱える。マージ時は `effects()->cut().current()` 等の単純呼出は
    `get_timed_effect(CreatureTimedEffect::CUT)` に置換可能。

11. **ラスボスは『混沌のサーペント』ではなくメル子くん** (`MonraceId::MELKO` = 1287、
    クエスト `QuestId::MELKO` = 35、鉄獄 50 階)。倒すと＊勝利者＊になる。上流の
    `MonraceId::SERPENT` / `QuestId::OBERON` / `QuestId::SERPENT` による判定を取り込むと
    差し戻しになる (これまでに 2 回起きた: #6486、hengband#5378 のマージ)。
    種族の判定は `MonraceDefinition::is_last_boss()`、クエストの判定は `QuestId::MELKO` を使うこと。

### 差分吸収を Claude Code に委譲する場合のプロンプト雛形

```
以下の変愚蛮怒パッチを bakabakaband にマージしてください:
<パッチ内容または cherry-pick -n 後の git diff>

変換ルール（CLAUDE.md の「変愚蛮怒（上流）からのマージ指針」節を参照）:
- PlayerType * → CreatureEntity &
- p_ptr → PlayerType::get_instance()
- TIME_EFFECT 直接フィールド → get/set_timed_effect(CreatureTimedEffect::XXX)
- current_floor_ptr → get_floor() / set_floor()
- MonsterTimedEffect → CreatureTimedEffect
- mimic_form → get_mimic_form() / set_mimic_form()
- has_resist_X(creature) → creature.has_resist_X() (耐性/免疫/弱点系全 31 種)
- has_pass_wall/has_two_handed_weapons/has_reflect/has_sh_*/has_down_saving 等の
  装備集計系 → creature.has_X() (10 種)
- creature.muta.has(X)/.cursed.has(X) → creature.get_mutations().has(X) /
  get_cursed_flags().has(X) など (読取りのみ)
- creature.race->X / (*creature.personality).X → creature.get_race_info()->X /
  (*creature.get_personality_info()).X
- creature.skill_X / creature.see_infra → creature.get_skill_X() /
  creature.get_infravision()
- creature.telepathy/esp_X/see_inv/can_swim/levitation 等の読取り →
  creature.has_telepathy()/has_esp_X()/can_see_invisible()/has_can_swim()/
  has_levitation() 等。**書込みは creature.set_telepathy(BIT_FLAGS) /
  set_esp_X(BIT_FLAGS) / set_can_swim(bool) / set_levitation(BIT_FLAGS)
  virtual 経由 (提案 33 完了)。** 差分検出キャッシュ用 read は
  `creature.get_telepathy_flags()` / `get_esp_X_flags()` / `get_see_inv_flags()`
  / `get_mighty_throw_flags()` / `get_impact_flags()` /
  `get_earthquake_flags()` 経由
- creature.special_attack & FLAG → creature.has_special_attack(FLAG)
  / 書込みは `add_special_attack(flag)` / `remove_special_attack(flag)`
  / `set_special_attack_flags(BIT_FLAGS)` / `get_special_attack_flags()`
  経由 (提案 33 完了)。`creature.special_attack |= ATTACK_X` は
  `creature.add_special_attack(ATTACK_X)` に変換
- creature.effects()->X().current()/set/reset → creature.get/set_timed_effect(...)
  (提案 5 完了で effects() API 自体が削除済み)
- creature.effects()->stun().get_rank() / get_magic_chance_penalty 等 →
  PlayerStun::get_rank(creature.get_timed_effect(STUN)) / get_magic_chance_penalty(...)
- creature.effects()->cut().get_accumulation/get_damage/get_expr →
  PlayerCut::get_accumulation/get_damage/get_expr (static)
- HALLUCINATION/CUT/POISON も CreatureTimedEffect 経由 OK

作業後:
1. 変更ファイルをコンパイルチェック
2. clang-format 適用
3. 完全ビルド確認（sh .github/scripts/ci-build-test.sh）
4. 変換内容を要約した上でコミット
```

### マージ対象の優先順位

変愚マージ関連 ISSUE が多数溜まっているので、以下の順で優先する：

1. **バグ修正**: `[Fix]` プレフィックスの ISSUE。小さい差分で影響が限定的。
2. **データファイル更新**: jsonc、効果音、タイル等。ロジック変更を伴わないもの。
3. **小さな機能追加**: モンスター追加、アイテム追加等。
4. **リファクタリング**: `[Refactor]` プレフィックス。bakabakaband 側の差異吸収コストが高い。
5. **大規模機能**: HTTP 通信、X11 BGM 等。依存が多いものは最後。

### マージ作業前の適用可否判断

ISSUE の中には、以下のような理由で**マージ作業が不要**または**困難**なものが含まれている。
Claude Code が ISSUE を処理する際は、着手前に必ず以下の観点で可否を判定し、
該当する場合は**作業を止めてユーザーに指示を仰ぐこと**。

#### 作業不要と判断すべきケース

1. **既に修正済み**: 上流 PR の内容が別経路（独自実装、別マージ、リファクタリング時の
   副次的対応）で既に bakabakaband に反映されている。
   - 判定方法: 上流 PR の主要変更点が bakabakaband 現行コードに存在するか grep で確認。

2. **対象機能が bakabakaband に存在しない**: 上流が持つ機能を bakabakaband は実装していない、
   または既に削除している（例: 特定のプレイヤークラス、特定の UI モード）。
   - 判定方法: 変更対象ファイル/シンボルが bakabakaband に存在するか確認。

3. **bakabakaband の方針と矛盾する**: 上流の仕様変更が bakabakaband 独自の設計方針と
   衝突する（例: バランス調整、ゲームシステム変更）。
   - 判定方法: ISSUE の議論履歴を確認し、過去に方針差があった分野かをチェック。

4. **時代遅れ / 意味を失った**: 修正対象のコード自体が bakabakaband のリファクタリングで
   大幅に書き換えられており、上流パッチがそもそも適用対象外。
   - 判定方法: 上流 PR の変更ファイル・関数が bakabakaband に存在するか確認。

#### 作業困難と判断すべきケース

1. **差分吸収が大規模**: 上流 PR の変更点が bakabakaband の構造と大きく乖離し、
   機械的な変換マッピングでは対応できない（例: 根本的なクラス階層差異）。

2. **依存する上流変更が未マージ**: 対象 PR が別の未マージ PR に依存している場合、
   先にそちらを処理する必要があるか、まとめて対応する必要がある。

3. **判断が必要な設計選択**: 上流が複数の実装選択肢から 1 つを選んでいる場合、
   bakabakaband でも同じ選択で良いか人間判断が必要。

#### 判定時の報告フォーマット

ユーザーに指示を仰ぐ際は、以下の情報を整理して提示すること：

```markdown
## ISSUE #XXXX 判定結果: [作業不要 / 作業困難 / 要判断]

### 上流 PR 概要
- リポジトリ: hengband/hengband#YYYY
- 変更ファイル数: N
- 主な変更点: ...

### bakabakaband 側の現状
- 該当コードの存在: [ある / ない / 大幅に変更済み]
- 既存の対応: ...

### 判定理由
...

### 推奨アクション
- [ ] ISSUE クローズ（作業不要のため）
- [ ] 別 ISSUE に統合
- [ ] 保留（上流側の議論待ち等）
- [ ] ユーザー判断による作業継続
```

#### ISSUE 処理フロー全体

```
1. ISSUE 本文から上流 PR 番号を特定
   ↓
2. git log hengband/develop で該当コミット群を取得
   ↓
3. 適用可否を判定（上記基準）
   ├─ 作業不要/困難 → ユーザーに報告・指示待ち
   └─ 適用可能 → 次へ
   ↓
4. 作業ブランチ作成
   ↓
5. cherry-pick --no-commit で試行
   ↓
6. 衝突解決（変換マッピング適用）
   ↓
7. ビルド確認 → コミット → プッシュ
   ↓
8. ISSUE にコメント・クローズ
```

