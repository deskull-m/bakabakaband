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

CI (`.github/workflows/pull-request-status-check.yml`) は **clang++-15 (`-stdlib=libc++`) /
clang++-14 / g++-14 / MSVC** の 4 系統を回す。いずれも `-Werror` 相当なので、
手元のコンパイラで通っても CI だけで落ちるパターンがある。以下は実際に踏んだもの。

#### `std::ranges` のアルゴリズム・イテレータ操作 (libc++-15)

libc++-15 は `std::ranges` の大部分を `_LIBCPP_HAS_NO_INCOMPLETE_RANGES` で封じており、
`-fexperimental-library` なしでは使えない。**range concepts と CPO は使えるが、
アルゴリズムとイテレータ操作は使えない**という半半の状態なので注意。

| 分類 | 例 | libc++-15 |
|---|---|---|
| range concepts | `std::ranges::forward_range` / `sized_range` / `borrowed_range` / `random_access_range` | 利用可 |
| CPO | `std::ranges::begin` / `end` / `size` | 利用可 |
| イテレータ操作 | `std::ranges::next` / `prev` / `advance` / `distance` | **使用不可** |
| アルゴリズム | `std::ranges::find` / `find_if` / `all_of` / `sort` 等 | **使用不可** |

- アルゴリズムは `std::find(first, last, value)` 等の従来形を使う。
- イテレータを n 個進める処理では **`std::advance` / `std::next` も避けること**。
  これらは `std::iterator_traits` に依存し、`EnumRange::iterator`
  (`src/util/enum-range.h`) のように `iterator_category` を持たず `iterator_concept`
  のみを持つ C++20 イテレータでは libc++ の制約を満たず、別のエラーに化ける。
  `if constexpr (std::ranges::random_access_range<R>)` で分岐して `+= n` と `++` を
  書き分ける (`src/term/z-rand.h` の `rand_choice()` が実例)。
- clang++-14 ジョブは libstdc++ なので `std::ranges` は揃っている。**libc++ 固有の制約**。

#### 構造化束縛をラムダへ取り込まない (clang 14 / 15)

構造化束縛で導入した名前のラムダキャプチャは P1091 で許可されたが、実装は
**clang 16 以降**。clang 14 / 15 ではエラーになる。doctest の `CAPTURE()` は内部で
ラムダを展開するため、以下は MSVC では通るのに CI だけで落ちる。

```cpp
// NG: "reference to local binding 'key' declared in enclosing function"
for (const auto &[key, value] : map) {
    CAPTURE(key);
}

// OK: 通常の変数で受けてから渡す
for (const auto &entry : map) {
    const auto key = entry.first;
    const auto &value = entry.second;
    CAPTURE(key);
}
```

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
  (`src/info-reader/` 等の既存コードは素で書いている)。
- vendor の `fmt` / `nlohmann` も同じ理由で括弧形を採っている。
  なお `src/external-lib/include/xoshiro.h` は素で書いているが、
  現行の include 経路では `windows.h` より先に読まれるため顕在化していない。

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
  `smart`/`inventory`/`transform_*`/`death_count`/`r_idx`/`ap_r_idx`/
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

### モンスターの性格指定 (`personality`)

`MonraceDefinition` に `player_personality_type personality`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で個別モンスターの性格を固定指定できる。

```jsonc
"personality": "LUCKY"
```

指定可能なトークンは `r_info_personality`
(`src/info-reader/race-info-tokens-table.cpp`) を参照:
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

**`EMPTY_MIND` 持ちは JSON 指定より優先して「なし」になる。** 判定の優先順位は
**(1) `EMPTY_MIND` → `PERSONALITY_EMPTY`、(2) JSON の `personality` 指定、
(3) ランダム (いかさま除外)** で、`assign_random_personality()`
(`src/system/creature-entity.cpp`) と `apply_monrace_personality()`
(`src/birth/monster-birth.cpp`) の**両方で同じ順序**になっている。

- `PERSONALITY_EMPTY` (= 16、表示名「なし」/ `None`) は
  **`MAX_SELECTABLE_PERSONALITIES` (= 16) の外側**にあるため、ランダム抽選
  (`randint0(MAX_SELECTABLE_PERSONALITIES)`) でも対話選択でも選ばれない。
  `EMPTY_MIND` モンスター専用の値。
- **`personality_info[16]` (「なし」) の補正値は全て 0** で、
  `PERSONALITY_ORDINARY` (「ふつう」) と**数値的に完全に同一**。違うのは
  表示名だけなので、`EMPTY_MIND` が性格由来の有利不利を受けないことを表す。
- `player_birth_as_monster` で `EMPTY_MIND` 持ちを選んだ場合も、
  `apply_monrace_personality()` が `PERSONALITY_EMPTY` を設定して
  `return true` するため**性格選択画面がスキップされる**。
- 実データでは `EMPTY_MIND` が 352 体 / 明示的な `personality` 指定が 1 体で、
  **両方を持つ個体は存在しない**ため、現状この優先順位が実際に競合することはない。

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

指定可能なトークンは `r_info_player_race` / `r_info_player_class`
(`src/info-reader/race-info-tokens-table.cpp`) を参照（`PlayerRaceType` /
`PlayerClassType` の enum 名がそのままトークン。例: 種族 `HUMAN` / `HIGH_ELF` /
`DRACONIAN`…、職業 `WARRIOR` / `MAGE` / `PRIEST`…）。

- 未指定 (キー省略 = `NONE`) の場合は従来通り `prace`/`pclass` は NONE のまま。
- 指定時はモンスター生成 (`place_monster_one`) 内で
  `CreatureEntity::assign_fixed_player_race_and_class()` が `prace`/`pclass` に付与する
  (chameleon 判定後の実効 monrace を参照)。
- **第1弾は効果未反映**（フィールド付与のみ。種族耐性・職業特典等の戦闘効果は
  反映しない）。効果反映は C トラックのバランス判断のもと段階導入する方針。
- スキーマ `schema/MonraceDefinitions.schema.json` に `player_race`/`player_class`
  を登録済（CI の JSON 検証を通す）。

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

指定可能なトークンは `r_info_mutation`
(`src/info-reader/race-info-tokens-table.cpp`、`PlayerMutationType` の enum 名) を参照。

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

指定可能なトークンは `r_info_realm`（`RealmType` の enum 名。LIFE / SORCERY /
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

### 「秘孔を突く」と「害悪」の分離 (`VITAL_SPOT` / `CAUSE_4`) — Issue #781

最上位のクリエイト・ウーンズ系呪文 `CAUSE_4` は長らく表示名が「秘孔を突く」で、
メッセージも「お前は既に死んでいる」という北斗の拳の文言だった。しかし実データの
**保有者は 104 種**でリッチ・悪魔・神格・クトゥルフ神話勢が大半を占め、北斗神拳とは
無縁の個体が「秘孔を突く」を連発する不整合があった。そこで

| 枠 | 中身 |
|---|---|
| `CAUSE_4` | **「害悪」/ harm** に改名。D&D の上位 cause wounds 呪文として汎用化。保有者 103 種 |
| **`VITAL_SPOT`** (新設) | **「秘孔を突く」**。`CAUSE_4` の**完全コピー**。保有者は**ケンシロウとラオウの 2 種のみ** |

の 2 枠に分離した。**ゲーム上の仕様 (ダメージ・コスト・セーヴ式) は両者で完全に同一**で、
違うのは表示名とメッセージ、そしてケンシロウ特例の所属先だけ。

- Issue が求める「CAUSE_4 ではなくもう少し原作に忠実な近接処理にする」本体は**未着手**。
  本変更は**その器を分けただけ**で、`VITAL_SPOT` を近接処理へ組み替えるのは後続段。

#### 保有者 (北斗神拳の使い手 2 種のみ)

| id | 種族 | Lv | `skill.list` | 詠唱頻度 |
|---|---|---|---|---|
| 936 | 北斗神拳の使い手『ケンシロウ』 | 62 | `VITAL_SPOT` / `TELE_TO` | 1/3 |
| 1018 | 世紀末覇者『ラオウ』 | 69 | `VITAL_SPOT` / `BR_FORC` / `TELE_TO` | 1/4 |

- **ケンシロウは `CAUSE_4` からの移行**なので実挙動は不変 (無抵抗特例も一緒に移した)。
- **ラオウは新規付与=意図的なバランス変更 (強化)**。彼は `CAUSE_4` を持っておらず、
  本付与で **15d15 の遠距離呪文が 1 つ増える**。頻度 (1/4) は変えていないので「撃つ
  回数」は不変で、`BR_FORC`(200) / `TELE_TO` と択一になる形 (**15d15 は平均 120 なので
  フォースのブレス 200 より弱く、実質的には弱化しうる**点は realm_abilities と同じ構図)。
  絞りたい場合は当該 `skill.list` から外せばよい。
- **無抵抗特例はケンシロウのみ**。`effect_monster_curse_vital_spot()` /
  `effect_player_curse_vital_spot()` / `object/warning.cpp` の 3 箇所は
  `MonraceId::KENSHIROU` 固定なので、**ラオウの秘孔は通常どおりセーヴで防げる**
  (実測で「しかし秘孔を跳ね返した！」)。ラオウにも無抵抗を与えるなら 3 箇所の条件を
  `(r_idx == KENSHIROU || r_idx == RAOU)` に広げること (ラオウは `MonraceId` に
  定数を持たないので列挙への追加も要る)。近接処理化のときに併せて検討する。

#### 追加した enum とトークン

| 対象 | 値 | 備考 |
|---|---|---|
| `MonsterAbilityType::VITAL_SPOT` | 123 | **末尾 (`MAX` の直前) に追加** |
| `AttributeType::VITAL_SPOT` | 130 | 同上 |
| JSON トークン | `"VITAL_SPOT"` | `r_info_ability` / `r_info_attribute` / `gf_descriptions` (`GF_VITAL_SPOT`) に登録 |

- **セーブデータバージョンの更新は不要**。`r_ability_flags` / 青魔法の習得フラグは
  `wr_FlagGroup()` のバイト数前置、ものまねの `mane_list` は値をそのまま s16b で持つので、
  **末尾追加なら既存の値がずれない** (本書「セーブ/ロードの統合」節参照)。
  **中間挿入は禁止**。
- `schema/MonraceDefinitions.schema.json` の `skill.list` は enum を持たないので
  **スキーマ変更も不要**。未知のトークンは reader が読込時エラーで弾くため、
  **ゲームが起動すること自体がトークン登録の検証になる**。

#### 配線した全サイト (CAUSE_4 と同一仕様)

`CAUSE_4` を参照していた全箇所に `VITAL_SPOT` を並記した。**`CAUSE_3` を参照していて
`CAUSE_4` を参照していない箇所は存在しない**ので、`CAUSE_3` を grep して漏れを検算できる。

| 層 | ファイル | 内容 |
|---|---|---|
| mspell | `monster-power-table.cpp` | `monster_powers` (32/10/70/225/35/A_INT) と `monster_powers_short`。**両者で同一の数値** |
| mspell | `mspell-damage-calculator.cpp` | `Dice(15, 15)` を共有 |
| mspell | `mspell-attack.cpp` | 射線を要する特技の一覧 |
| mspell | `assign-monster-spell.cpp` | 対プレイヤー / 対モンスターの両ディスパッチ |
| mspell | `mspell-attack/mspell-curse.cpp` | `curse_list` のメッセージ 3 種 |
| mspell | `mspell-selector.cpp` | `spell_attack()` / `spell_annoy()` |
| monrace | `race-ability-mask.cpp` | `RF_ABILITY_ATTACK_MASK` |
| monrace | `monster-util.cpp` | `NO_MELEE` ダンジョンでの生成許可 |
| effect | `effect-monster-curse.{h,cpp}` | `effect_monster_curse_vital_spot()` を新設 |
| effect | `effect-player-curse.{h,cpp}` | `effect_player_curse_vital_spot()` を新設 |
| effect | `effect-monster-switcher.cpp` / `effect-player-switcher.cpp` / `effect-feature.cpp` | case 追加 |
| その他 | `object/warning.cpp` / `term/gameterm.cpp` | 警告の被害予測 / 弾の表示色 (0x0E) |
| 思い出 | `lore/magic-types-setter.cpp` / `view/display-lore-magics.cpp` | 「害悪」「秘孔を突く」の表示 |
| 青魔法 | `blue-magic-spirit-curse.cpp` / `learnt-info.cpp` / `blue-magic-caster.cpp` | 写像・コスト・ディスパッチ |
| ものまね | `cmd-action/cmd-mane.cpp` | `AIMING_SPELLS` とディスパッチ |

- **`mspell-selector.cpp` だけは「並記」では足りない**。`spell_attack()` /
  `spell_annoy()` は `spell_in_between(spell, CAUSE_1, MISSILE)` のような
  **連続範囲判定**で、末尾に追加した `VITAL_SPOT` (123) は範囲外になる。
  個別の `spell == MonsterAbilityType::VITAL_SPOT` 判定を足してある。
  **今後 `MonsterAbilityType` に値を足すときは必ずこの 2 関数を確認すること。**
- **`mspell-attack-util.cpp` の realm→能力写像 (C6) には足していない**。
  秘孔は北斗神拳の特技であって魔法領域由来の呪文ではないため、`realm_abilities` で
  配られるのは「害悪」(`CAUSE_4`) 側だけでよい。
- 青魔法の分類は `set_rf_masks()` の `BlueMagicType::OTHER`
  (`RF_ABILITY_ATTACK_MASK` − bolt/beam/ball/indirect) に自動的に入るので、
  `CAUSE_1`〜`4` と同じ括りで選べる。

#### ケンシロウ特例の移動 (挙動保持のため必須)

`CAUSE_4` には**ケンシロウが放った場合は抵抗・セーヴできない**特例が 3 箇所に
埋まっていた。これは秘孔固有の設定なので `VITAL_SPOT` 側へ移し、
**あわせてケンシロウ (936) の JSON を `"CAUSE_4"` → `"VITAL_SPOT"` に変更**した。
データを移さないと**ケンシロウが無抵抗特例を失う**ので、この 2 つは不可分。

| 箇所 | 移動後 |
|---|---|
| `effect_monster_curse_4` | `effect_monster_curse_vital_spot` へ |
| `effect_player_curse_4` | `effect_player_curse_vital_spot` へ |
| `object/warning.cpp` の `AttributeType::CAUSE_4` 分岐 | `AttributeType::VITAL_SPOT` へ (`CAUSE_4` は `CAUSE_3` / `HAND_DOOM` と同じ群に合流) |

- 「しかし秘孔を跳ね返した！」のセーヴ失敗メッセージも `VITAL_SPOT` 側へ移し、
  `CAUSE_4` は `CAUSE_1`〜`3` と同じ「しかし効力を跳ね返した！」に揃えた。
- **`effect_player_curse_vital_spot` には null ガードを足してある**。
  `EffectPlayerType::m_ptr` は**モンスター以外が放った場合 nullptr のまま**
  (`describe_effect_source()` が `is_monster()` のときだけ代入する) なので、
  移植元の `ep_ptr->m_ptr->get_r_idx()` を素で書くと**ウィザードのデバッグ砲
  (`src_idx == -1`) や溶岩で落ちる**。`ep_ptr->is_monster() &&` を前置して回避した
  (移植元に同じ素の参照があり、これは旧 `CAUSE_4` 経路の潜在バグだった。
  `CAUSE_4` 側は特例を外したので同時に解消している)。

#### 併せて直した既存バグ: `curse_list` の書式指定子

`curse_list` のメッセージは `%s^` という**printf 時代の書式のまま**残っており、
`CurseData::Format` が `fmt::format_string` に移行した後も変換されていなかった。
そのため **`CAUSE_1`〜`4` の詠唱メッセージは実機で `%s^` が literal 表示されていた**
(実測: 「`%s^`が「お前は既に死んでいる」と叫んだ。」)。`{}` へ直して解消した。

- `message_curse()` は `m_name` を `str_upcase_first()` 済みで渡すので、
  **`^` (先頭大文字化) は不要**。第 1 引数が詠唱者、第 2 引数が対象。
- **本件の範囲外の既存バグだが、新設した秘孔のメッセージも同じ表にあり
  そのままでは壊れて見えるため同時に直した。** 同じ `%s^` 残存は
  `src/mspell/mspell-summon.cpp` (39 箇所) と
  `src/view/display-lore-status.cpp` (1 箇所) にもあったが、
  **苦花の実装で前者が実際に露出したため両方まとめて解消した**
  (後述「召喚メッセージの書式指定子」節)。**現在リポジトリに `%s^` は 1 つも無い。**

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| トークン読込 | `"VITAL_SPOT"` を含むデータでゲームが正常起動 |
| 思い出 (スポイラー `mon-info.txt` 全 2,362 種) | **「害悪(15d15)」が 100 行 / 「秘孔を突く(15d15)」が 2 行**。後者はケンシロウとラオウのみ。**ダイスが一致**しており完全コピーを確認 |
| ケンシロウの思い出 | 「彼は的確に魔法を使うことができ、**秘孔を突く(15d15)**、テレポートバックの呪文を唱えることがある(確率:1/3)。」 |
| ラオウの思い出 | 「彼はフォース(200)のブレスを吐くことがある、なおかつ的確に魔法を使うことができ、**秘孔を突く(15d15)**、テレポートバックの呪文を唱えることがある(確率:1/4)。」 |
| ラオウの詠唱 (実機) | 召喚して 7 手番で「**世紀末覇者『ラオウ』があなたの秘孔を突いて「お前は既に死んでいる」と叫んだ。**」。続けて**「しかし秘孔を跳ね返した！」**が出るので、無抵抗特例がケンシロウ限定であることも確認できる |
| 詠唱メッセージ (秘孔) | 検証用に `VITAL_SPOT` を仮付与した マインド・フレイヤーの祭司 が「**何かがあなたの秘孔を突いて「お前は既に死んでいる」と叫んだ。**」 |
| セーヴ失敗 (秘孔) | 「しかし秘孔を跳ね返した！」 |
| セーヴ失敗 (害悪) | マスターリッチ (658) の詠唱で「**しかし効力を跳ね返した！**」。秘孔の文言が出ないことを確認 |
| null ガード | ウィザードの `k` (自分へ属性砲、`src_idx == -1`) で `EffectID 130` を撃っても落ちず、セーヴして「しかし秘孔を跳ね返した！」 |
| `AttributeType::MAX` | ウィザードの `k` のプロンプトが `EffectID(1-130)` と出る (末尾追加の確認) |

- **検証上の注意 1**: ウィザードの `n` (種族指定召喚) は**回数プレフィクスではなく
  プロンプトで入れる**。`^A` → `n` → **`^I` (タブ)** → MonsterID。
  ID 欄には既定値が入っているので**先に `\x7f` で消さないと数字が連結される**。
- **検証上の注意 2**: 召喚は成功しても `PM_ALLOW_SLEEP` で眠っており暗所だと
  `visible_monsters` に出ない。`cheat_hear` を有効にすると
  「WIZ-MONS:…を生成しました。」が出るので**成否の切り分けはこれで行う**
  (出ていない=失敗と誤認しやすい)。視認させるにはウィザードの `u` で全照明する。
- **検証上の注意 3**: スポイラー `mon-info.txt` は **`$HOME/.angband/<変愚名>/`**
  に出る (`ANGBAND_PATH` の下ではない)。中身は EUC-JP なので
  `iconv -c -f EUC-JP -t UTF-8` で読む (`-c` 無しだと不正バイトで失敗する)。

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

### モンスターの体構造 (`body_structure`) と装備枠

`MonraceDefinition::body_structure` (`BodyStructureType`) が、その種族が
**どの装備スロットを使えるか**を決める。JSON の `body_structure` キーで指定し、
未指定なら `HUMANOID` (全スロット可)。トークンは `r_info_body_structure`
(`src/info-reader/race-info-tokens-table.cpp`)、スロット可否は
`get_body_slot_policy()` (`src/system/monrace/body-structure-policy.cpp`) が返す。

**通常装備スロットを持つのは人型系 3 種と竜体だけで、それ以外の体構造は
1 つも持たない。** 人間用の装具は人型の体に合わせた形をしているため、獣・鳥・
蟲・蠕虫に「首と胴と頭だけ」のような部分的な人型スロットを与えるのは不整合
であり、**倒して身ぐるみを剥げるのは人型が主**という方針に合わせて閉じてある。
獣側の装飾は身体に合った**拡張スロット** (尾の指輪・両翼の装飾) で表現する。

| トークン | 表示名 | 装備できるスロット |
|---|---|---|
| `HUMANOID` | 人型 | 全 13 スロット (既定) |
| `WINGED_HUMANOID` | 有翼人 | 全 13 スロットから**体の上 (クローク) を除く** (+ 拡張: 両翼の装飾) |
| `WING_ARMED_HUMANOID` | 翼腕人 | 全 13 スロットから**利き手・逆手を除く** (+ 拡張: 両翼の装飾) |
| `DRACONIC` | 竜体 | 全 13 スロット (+ 拡張: 尾の指輪・両翼) |
| `BIPEDAL` | 二足型 | **なし** |
| `AVIAN` | 鳥型 | **なし** (拡張: 両翼の装飾のみ) |
| `QUADRUPED` | 四足型 | **なし** |
| `INSECTOID` | 節足型 | **なし** |
| `WORM` | 長胴型 | **なし** (拡張: 尾の指輪のみ) |
| `SERPENTINE` | 蛇型 | **なし** (拡張: 尾の指輪のみ) ※現在はコカトリスのみ |
| `AMORPHOUS` | 粘体型 | **なし** |
| `INCORPOREAL` | 非実体 | **なし** |
| `FORMLESS` | 不定形 | **なし** |
| `GASEOUS` | 気体 | **なし** |
| `VORTEX` | ボルテックス | **なし** |
| `XAREN` | ザレン型 | **なし** |
| `SPHERE` | 球体 | **なし** |

- **通常スロットの集合は 4 通りだけ**: 全 13 / 全 13 − クローク /
  全 13 − 両手 / なし。**部分的な集合を持つ体構造は存在しない**。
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
  選ぶと**装備品を一切身に着けられなくなる** (拡張スロットがある鳥型・長胴型・
  蛇型はそれのみ)。体構造に忠実な帰結だが、実験的モードの難度が上がる点は注意。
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
- **適用済み: 17 体**。**17 体とも旧体構造は `INCORPOREAL`** なので
  **実挙動は一切変わらない** (思い出タグが `[非実体]` → `[球体]` になるだけの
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
- **適用済み: 67 体**。

  | シンボル | 内容 | 体数 | 旧体構造 | 挙動の変化 |
  |---|---|---|---|---|
  | `c` | ムカデ 13 + 巨大カニ + バンダースナッチ 等 | 15 | SERPENTINE | **頭スロットを得る** |
  | `a` | 巨大アリ各種 + 『女王アリ』 | 9 | QUADRUPED | なし |
  | `K` | キラー・ビートル / 殺人クワガタ / 死番虫 等 | 13 | QUADRUPED | なし |
  | `S` | 蜘蛛・サソリ・ダニ (シェロブ / ウンゴリアント 等) | 30 | QUADRUPED | なし |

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
    既存の挙動を変えないため据え置き)。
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
  選ぶ。**性能 (AC / 打撃ダイス) を選定基準にしてはならない**: 本データには
  安価で高性能なフレーバー品 (`鉄の甲羅` AC22 が 1G、`サイコフレームヘルメット`
  AC26 が 75G 等) があり、性能で選ぶと予算が効かず Lv5 個体でも防具AC計 41〜86 に
  達する。実測比較は下表。性能値 (`calc_armament_quality`) は
  「装備しても無意味な AC0 の品」を候補から除く用途にのみ使う。

  | 選定基準 | Lv5 | Lv20 | Lv40 | Lv99 |
  |---|---|---|---|---|
  | 価値 (採用) | 防具AC計 17 / 武器ダイス 5 | 26 / 6 | 37 / 10 | 42 / 20 |
  | 性能 (不採用) | 41 / 5 | 79 / 6 | 80 / 16 | 86 / 24 |

- **候補の除外条件**: 生成確率が全て 0 の品 (通常フロアに出ない品)・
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
| 胴 | **軽装 (SOFT_ARMOR) のみ** | プレイヤー `MONK` も `heavy_armor()` の重量判定 (5 部位の防具重量合計 > 100 + レベル×4) に掛かると加速 (Lv10 以降) と耐麻痺 (Lv25 以降) を失い、隠密にもペナルティを受ける。忍者と同じ扱いで重鎧を外す (`heavy_armor()` 自体はモンスターでは発火しないので、忍者の盾・重鎧制限と同様「整合性のための縛り」) |
| 頭・脚・腕・体の上 | 従来どおり武装度予算で充填 | 素手打撃に干渉しない |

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
- トークンは `baseitem_civilizations` (`src/info-reader/baseitem-tokens-table.cpp`)、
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

**付与済み: 武器 110 点 + 防具 129 点 = 239 点のうち 203 点。**

| 水準 | 武器 | 防具 | 代表例 |
|---|---|---|---|
| `STONE` | 15 | 14 | 棍棒 / 丸太 / 六尺棒 / スリング / ショート・ボウ / 矢 / 丸い小石 / 革製シールド / 軟革ブーツ / 毛皮のクローク / 軟革よろい |
| `BRONZE` | 5 | 30 | コペシュ / 黄金の槍 / 錫杖 / ムチ / ハープ / 金属製シールド / 金の冠 / ローブ / 道着 / 金属製スケイル・メイル / エルフのクローク |
| `IRON` | 77 | 28 | 刀剣・長柄・鈍器の大半 / 鉄ヘルメット / プレート・メイル各種 |
| `INDUSTRIAL` | 3 | 26 | 火炎放射器 / ロスマリヌス / ダイヤモンド・エッジ / サングラス / 軍服 / 軍靴 / ブリーフ / ダンボール箱 / アルミホイルハット |
| `ATOMIC` | 1 | 0 | 光線銃 |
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
(トークン表は `r_info_civilization`、`src/info-reader/race-info-tokens-table.cpp`)。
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
| `IRON` | 394 | 見習冒険者〜騎士・修行僧・忍者・侍の大半 / オーク / エルフ・ドワーフ・ホビット / 和風の鬼 / 旧来の街の住人 |
| `INDUSTRIAL` | 270 | 現代日本の街の人間 (サラリマン / ヤクザ / 拓也県民…) / GOLAN の軍人 / 淫夢・ネットミーム系 / 西部のならず者 / ヴィクトリア朝ロンドンのトッシャー |
| `ATOMIC` | 28 | 北斗の拳勢 (ラオウ / ケンシロウ / 拳王軍 / 聖帝兵 / 南斗の将 / 牙一族) / チェルノブ |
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
扱えない品を買わないようにしてある。** 判定は共通述語
`is_civilization_usable(item_level, user_level)`
(`src/system/baseitem/civilization-level-types.{h,cpp}`) に集約:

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
- **`equip_kind` / `equip_tval` と役割装備 (SOLDIER / WARRIOR / SAMURAI / NINJA /
  ARCHER / RANGER / MAGE) は対象外**。製作者の明示指定なので、個体の水準と食い違う
  得物 (街のガキのライト・クロスボウ等) もそのまま持たせる。`JOKE` / `NASTY` の
  規制を入れる場合と同じ扱い。
- 無効化したい場合は `is_civilization_usable()` を常に true にすればよい。

**バランス影響 (実データでの試算)**。武装度充填に到達する 379 種のうち、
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
  これら 3 点にも水準を与えるか `is_civilization_usable()` の品側 `NONE` の条項を
  外すことを検討する。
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

**`JOKE` 付与済み (14 点)**

| 分類 | 品目 (id) |
|---|---|
| 下着・水着 | ブリーフ (803) / スクール水着 (701) / バニースーツ (805) / ドラゴン・ビキニ (759) / 危ない水着 (614) |
| 衣装 | メイド服 (768) |
| かぶりもの・変装 | アフロのカツラ (781) / カツラ (736) / かぼちゃマスク (767) / リボン (774) / つけ猫耳 (791) / つけうさ耳 (792) |
| その他 | ダンボール箱 (704) / 丸太 (688) |

**`NASTY` 付与済みの装備品 (5 点、既存のまま)**: 人間便器マスク (686) /
胸まであるゴム長 (681) / この世の終わりみたいなパンツ (682) /
伸縮性のあるボクサー型のパンツ (683) / 六尺ふんどし (702)。
(`NASTY` は全 25 点あるが、残り 20 点は糞便・薬・ブロマイド等で装備枠に入らない。)

**意図的に付与しなかった品**: 巫女服 (700) / 道着 (787) / 作業着 (777) /
軍服 (788) / 軍帽 (789) / 赤いベレー帽 (830) / 学帽 (780) / シルクハット (778) /
とんがり帽子 (793) / 鉢巻 (806) / メンポ (727) / テングの面 (707) / 能面 (734) /
オーラントの公使の帽子 (709) / メンシスの檻 (696) / アロハシャツ (770) /
スカウター (785)。いずれも**正当な衣服・装具**か、**`equip_kind` でフレーバーとして
既に使用中**のもの (アロハシャツ + サングラスはヘルジャパンからの亡命者 2068、
赤いベレー帽は GOLAN のレッドベレー 1828 等)。鉄の甲羅 (814, CLOAK AC22 が 1G) は
ネタではなく**価値と性能の乖離**という別問題なので対象外。

**武装度充填での規制は未実装 (次段)**。現状 `JOKE` / `NASTY` は分類だけで、
`pick_armament()` の候補プールは従来どおりこれらを含む。規制を入れる際の要点:

- **除外は `best_cost` の算出より前に行うこと。** 後段で弾くと「予算内で最高価な
  品の半額以上」の帯が空になり、該当スロットが裸になる。前段で除けば帯が 1 つ下へ
  自動的に落ちる。
- **候補が 1 品しか無い帯では重み付け (レアリティ) が効かない。** 実測で
  **Lv2 の胴は枠 16G に収まる最高価が ブリーフ (10G) で、半額ルールにより単独候補
  = 100% ブリーフ**になっていた (次点は軍服 3G)。重み付き抽選だけでは直らないので、
  除外 + 低確率の例外許可 (`one_in_(N)`) の形を採る。
- **JSON の `allocations.rarity` は武装度充填に効かない。** `is_purchasable_armament()`
  は `chance > 0` の有無しか見ず、レアリティの大小を参照しない。床の通常生成を
  絞りたい場合のみ `rarity` が有効。
- 規制後の防具 AC は**わずかに上がる** (安価で無価値な品が帯から消えるため)。
  実測の試算: Lv2 で 10.8 → 13.5 / Lv6 で 19.2 → 20.4 / Lv12 で 29.2 → 31.9 /
  Lv40 で 35.5 → 37.8 / Lv65 は不変。相殺したい場合は
  `ARMAMENT_LEVEL_PER_LEVEL` (既定 50) を下げる。
- **`equip_kind` / `equip_tval` と役割装備は規制対象外とする方針**。前者は製作者の
  明示指定、後者は sval を名指しする表でネタ品を含まない。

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
- トークンは `r_info_drop_category` (`race-info-tokens-table.cpp`)。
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
殺傷し得る軽量の刃物を持っていることが多い**という設定にし、**ダガー (id 43,
tval 23 SWORD, sval 4, 1d4, 重量 12, 10G)** を `equip_kind` で与えた。確率は
「持っていることが多い」に合わせて **`3_IN_4`** (grade 0 / `1d1` / `apply_magic` 既定)。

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
  される (`calc_weapon_melee_damage`) ので、ダガー 1d4 で 1 打撃あたり平均 +2.5。
  ブルー・イークは 2d4 (平均 5) → 平均 7.5 で約 1.5 倍、ボルドール (3 打撃) は
  合計 +7.5。「ちょっとは殺傷し得る」という狙いどおりの量。
- **武装度充填との関係が重要**。利き手は武装度充填 (`equip_monster_by_armament_budget`)
  の対象 7 部位に含まれるため、**イークは元から価値基準で選ばれた任意の武器を
  持っていた**。本付与の実効は「ランダムな武器」→「3/4 はダガー固定」への置換で、
  ダガーは 10G と安いので余った予算は他部位 (胴・頭・盾等) へ繰り越される。
  よって `3_IN_4` の外れた 1/4 は**素手ではなく充填任せの武器**になる。
- **実測** (ブルー・イーク 8 体召喚): 「ブルー・イークは**ダガーで攻撃してきた**。」が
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

- プレイヤーがモンスターとして開始する経路 (`player_birth_as_monster`) は従来どおり
  固定アイテムを付与しない。
- **既知のフレーバー上の粗**: 武装度充填は価値基準のため、高価だが弱いネタ装備
  (`サングラス` 500G、`伸縮性のあるボクサー型のパンツ` 200G 等) が選ばれることが
  ある。気になる場合は当該ベースアイテムの候補除外か価値の見直しで対応する。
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

### 略奪による社会的問題 (`src/market/loot-notoriety.{h,cpp}`)

刻印 (`ItemEntity::rightful_owner`) の付いた品を**拾った時点**を「略奪の成立」とみなし、
インシデント (`CreatureEntity::incident_tree`) に記録した上で 4 系統の社会的問題を
引き起こす。発火点は `process_player_pickup_item()`
(`src/inventory/player-inventory.cpp`) の `record_looted_rightful_property()` 1 箇所のみ。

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

- `attribute` のトークンは `r_info_attribute`
  (`src/info-reader/race-info-tokens-table.cpp`) を参照。`AttributeType` の
  enum 名がそのままトークンで、`NONE` を除く全 112 種を登録済み。
- **固定ダメージは `"Nd1"` と書く**。`Dice::roll` は `randint1(1)` を N 回呼ぶが、
  `rand_range(1, 1)` は `a >= b` で即 return し**乱数を消費しない**ため、
  固定値を直書きしていた旧実装と乱数列が変わらない。
- 未指定なら爆発しない。半径は 0〜20。
- 発火は `switch_special_death()` の `on_dead_explosion_by_data()`。
  **`PROJECT_ITEM` を含むため床のドロップ品を巻き込んで破壊しうるので、
  死亡時ドロップより後に呼ぶ**(旧 `case` 群と同じ位置)。
- **プレイヤーには当たらない**。旧実装から引き継いだフラグが
  `PROJECT_GRID | PROJECT_ITEM | PROJECT_KILL` で **`PROJECT_PLAYER` を含まない**
  ため、効果は周囲のモンスター・床のアイテム・地形に限られる。
- **`EXPLODE` 打撃とは別機構**。`method: "EXPLODE"` の打撃を持つ種族は
  `monster_death()` の `on_dead_explosion()` が別途爆発させる (半径 3 固定・
  属性は `mbe_info[effect].explode_type`・ダメージは打撃ダイス)。
  `地球はかいばくだん` は両方を持つので、挙動を検証する際は取り違えないこと。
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
  トークンは `r_info_attribute`。メカジキを冷気で倒したときだけ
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

### モンスター魔法「システムリカバー」(`SYSTEM_RECOVER`) — Issue #6720

**自身と周囲 1 マスのモンスターを回復する**モンスター魔法。回復モンスターの魔法棒の効果
(`AttributeType::OLD_HEAL`) を**半径 1 のボールとして自分のマスで炸裂させる**形で実装して
ある。実装は `spell_RF6_SYSTEM_RECOVER()` (`src/mspell/mspell-status.cpp`)。

```jsonc
"skill": {
  "list": ["SYSTEM_RECOVER"],
  "probability": "1_IN_4",
},
```

#### 効果

| 対象 | 処理 |
|---|---|
| 詠唱者自身 | `recover_monster_by_heal()` で朦朧・混乱・恐怖を解き、HP を `rlev * SYSTEM_RECOVER_HEAL_PER_LEVEL` (既定 3) 回復 |
| 周囲 1 マスのモンスター | 同じ回復量の `OLD_HEAL` ボールで回復。**距離 1 では `(heal + 1) / 2` に減衰する** (`make_description_of_affecred_monster()` の共通減衰) |
| プレイヤー | **回復しない** (後述) |

- **自己回復を本関数が直接行う理由**: ボールは中心のマスも含むが、`is_affective()`
  (`effect-monster.cpp`) が「効果の発生源と同じモンスター」を除外するため、詠唱者自身には
  ボールが当たらない。
- **朦朧・混乱・恐怖の解除は共通プリミティブに切り出してある**。
  `recover_monster_by_heal(creature, m_idx, show_msg)` (`effect/effect-monster-oldies.{h,cpp}`)
  を `effect_monster_old_heal()` (魔法棒の経路) と本魔法の自己回復が共用する。
  文言の重複を避けるための抽出で、魔法棒側の挙動は変えていない。
- 回復量は体力回復 (`HEAL`、`rlev * 6`) の半分にしてある。周囲も巻き込むぶん控えめにした
  もので、バランス調整は `SYSTEM_RECOVER_HEAL_PER_LEVEL` (`mspell-status.cpp` の匿名
  namespace) と `SYSTEM_RECOVER_RADIUS` (`mspell-status.h`) で行う。

#### プレイヤーを対象から外している (`PROJECT_NO_PLAYER` の新設)

**`project()` のプレイヤー被弾は `PROJECT_PLAYER` ではなく `PROJECT_KILL` で決まる**
(`effect-processor.cpp` の `if (flag & PROJECT_KILL)` ブロック)。`PROJECT_PLAYER` は
騎乗中の分岐にしか効かないため、モンスターのボールは**プレイヤーが射程内に居れば
必ず `affect_player()` を通る**。`AttributeType::OLD_HEAL` のプレイヤー側ハンドラ
(`effect_player_old_heal`) は `hp_player()` を呼ぶので、素のままでは
**敵の支援魔法がプレイヤーを回復してしまう** (実測: Lv42 の個体に隣接していると
1 詠唱あたり 63、2 体同時なら 1 ターンで 126 回復した)。

そこで**`PROJECT_NO_PLAYER` (`effect/effect-characteristics.h`、末尾に追加) を新設**し、
`project()` のプレイヤー処理ブロック自体を飛ばせるようにした。`fire_system_recover_ball()`
は常にこのフラグを立てる。

- フラグは `project()` の引数でセーブデータに載らないため、**セーブデータバージョンの
  更新は不要**。
- 「支援機を先に潰す」という本魔法の戦術上の意味が、プレイヤーへの回復で逆転するのを
  防ぐための判断。プレイヤーも回復させたい場合は
  `fire_system_recover_ball()` から `PROJECT_NO_PLAYER` を外せばよい。
- **プレイヤーが詠唱する経路 (ものまね・青魔法) では元から自分に当たらない**
  (`check_continue_player_effect()` が `ep_ptr->is_player()` で弾く)。プレイヤー自身の
  回復は `hp_player()` で直接行い、ボールは周囲のモンスターにだけ効く。

#### AI の選択条件 (`spell_area_heal` / `should_cast_area_heal`)

**回復魔法は「自分が手負いのときだけ」選ばれる**ので、`spell_heal` に入れただけでは
**支援専門の個体が無傷のまま何も唱えない** (実測で確認)。そこで `mspell-selector.cpp` に
範囲回復の枠を足した。

| 述語 | 内容 |
|---|---|
| `spell_area_heal(spell)` | `SYSTEM_RECOVER` なら真 (`HEAL` は含めない) |
| `should_cast_area_heal(creature, m_idx)` | 自分または半径 `SYSTEM_RECOVER_RADIUS` 内のモンスターが最大HPの 3/4 未満なら真 |

- 選択は `choose_attack_spell()` の**攻撃呪文の抽選より後**、自己回復 (`hp < maxhp*3/4`) の
  判定の直前に置いてある。攻撃呪文を併せ持つ個体では攻撃が優先され、支援専門の個体
  (スタビライザー) では仲間が傷ついていれば必ず唱える。
- `SYSTEM_RECOVER` は `spell_heal` にも入れてあるので、手負いのときの緊急回復としても
  選ばれる。
- `STUPID` 持ちは `rand_choice(mspells)` の経路なので本条件を通らない (従来どおり無条件)。

#### 配線した全サイト (`HEAL` と同等)

`MonsterAbilityType::HEAL` を参照していた全箇所に並記した。**`HEAL` を grep すれば
漏れを検算できる。**

| 層 | ファイル | 内容 |
|---|---|---|
| enum | `monster-race/race-ability-flags.h` | `SYSTEM_RECOVER = 124` (**末尾 `MAX` の直前**) |
| トークン | `info-reader/race-info-tokens-table.cpp` | `r_info_ability_flags` に `"SYSTEM_RECOVER"` |
| mspell | `mspell/mspell-status.{h,cpp}` | `spell_RF6_SYSTEM_RECOVER()` / `fire_system_recover_ball()` / `SYSTEM_RECOVER_RADIUS` |
| mspell | `mspell/assign-monster-spell.cpp` | 対プレイヤー / 対モンスターの両ディスパッチ |
| mspell | `mspell/mspell-damage-calculator.cpp` | `return -1` (威力を持たない呪文) |
| mspell | `mspell/monster-power-table.cpp` | `monster_powers` (25/18/70/0/25/A_WIS) と `monster_powers_short` |
| mspell | `mspell/mspell-selector.cpp` | `spell_heal` / `spell_area_heal` / `should_cast_area_heal` |
| monrace | `monster-race/race-ability-mask.cpp` | `RF_ABILITY_INT_MASK` / `RF_ABILITY_INDIRECT_MASK` |
| monrace | `system/monrace/monrace-definition.cpp` | 強さ評価 (`HEAL` と同じ 4/3 倍) |
| melee | `melee/melee-spell-flags-checker.cpp` | モンスター闘技場では 2/3 で封じる |
| effect | `effect/effect-monster-oldies.{h,cpp}` | `recover_monster_by_heal()` の抽出 |
| effect | `effect/effect-characteristics.h` / `effect/effect-processor.cpp` | `PROJECT_NO_PLAYER` |
| 思い出 | `lore/magic-types-setter.cpp` / `view/display-lore-magics.cpp` | 「システムリカバー」の表示 |
| ものまね | `cmd-action/cmd-mane.cpp` | `mane_info` (`回復:plev*3`) とディスパッチ |
| 青魔法 | `blue-magic/learnt-info.cpp` / `blue-magic/blue-magic-caster.cpp` | 情報表示 (`回復:plev*2`) とディスパッチ |

- **`mspell-selector.cpp` の `spell_attack()` / `spell_annoy()` には足していない**。
  回復魔法は攻撃でも妨害でもないため (`HEAL` も入っていない)。ただし**`MonsterAbilityType` に
  値を足すときはこの 2 関数を必ず確認すること** (連続範囲判定なので末尾追加は範囲外になる。
  本書「`VITAL_SPOT`」節参照)。
- **`monster-util.cpp` の `NO_MELEE` 許可一覧にも足していない**。攻撃呪文ではないため。
  `RF_ABILITY_NOMAGIC_MASK` にも入れていないので、**反魔法のダンジョンでは詠唱者として
  生成されなくなる** (`HEAL` 持ちと同じ扱い)。
- **`mspell-attack.cpp` の「直接の射線を要する特技」一覧にも足していない**。自分のマスで
  炸裂するので射線を必要としない (`default: return true`)。
- **`mspell-attack-util.cpp` の realm→能力写像 (提案C6) には足していない**。機械の自己修復
  システムであって魔法領域由来の呪文ではないため。
- **青魔法では実際には選べない**。`SYSTEM_RECOVER` は `RF_ABILITY_INDIRECT_MASK` に入り、
  `BlueMagicType::OTHER` は `RF_ABILITY_ATTACK_MASK` から INDIRECT を除くため、どの分類にも
  入らない。`HEAL` と全く同じ状況なので**パリティのために case を置いてある** (将来マスクが
  変わったときに動く)。**ものまねは有効**で、実測で習得・詠唱できる。
- **セーブデータバージョンの更新は不要**。`r_ability_flags` / 青魔法の習得フラグは
  `wr_FlagGroup()` のバイト数前置、ものまねの `mane_list` は値をそのまま s16b で持つので、
  **末尾追加なら既存の値がずれない**。**中間挿入は禁止**。
- `schema/MonraceDefinitions.schema.json` の `skill.list` は enum を持たないので
  **スキーマ変更も不要**。未知のトークンは reader が読込時エラーで弾くため、
  **ゲームが起動すること自体がトークン登録の検証になる**。

#### 保有者 (スタビライザーのみ)

Issue が「ほぼLIVEALIVEのスタビライザー専用」と述べるとおり、**スタビライザー (1982)
1 体にのみ**付与した。

| id | 種族 | Lv | `skill.list` | 詠唱頻度 |
|---|---|---|---|---|
| 1982 | スタビライザー | 42 | `SYSTEM_RECOVER` | 1/4 |

- **これは意図的なバランス変更 (OD-10 戦の強化)**。スタビライザーは
  OD-10 マザーCOM『コギトエルゴスム』(1981) の護衛 (`escorts` 8 体) かつ
  `spawn_creature` (3/16) で湧き続ける個体で、解説文も
  「OD-10システム全体を維持するための補助システムだ。」と述べているのに、
  **これまで `skill` を一切持たず何もしていなかった** (`freq_spell == 0`)。
  本付与で OD-10 と周囲のスタビライザーを回復するようになり、原作どおり
  「支援機を先に潰す」戦術が要る戦いになる。
- 回復量は Lv42 なので自己 126 / 隣接 63。8 体が頻度 1/4 で唱えると OD-10 (最大HP 1320) へ
  毎ターン 100 強が入る計算。絞りたい場合は `probability` を下げるか
  `SYSTEM_RECOVER_HEAL_PER_LEVEL` を下げる。
- **副作用**: `freq_spell` が 0 でなくなったため、スタビライザーは
  **反魔法のダンジョン (`NO_MAGIC`) では生成されなくなる**
  (`monster-util.cpp`)。OD-10 自身も元から同じ条件で生成されないので整合している。
  `NO_MELEE` ダンジョンでの除外は `NEVER_BLOW` により元からそうだったので変化なし。

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| トークン読込 | `"SYSTEM_RECOVER"` を含むデータでゲームが正常起動 |
| 思い出 (スポイラー `mon-info.txt` 全 2,362 種) | 「システムリカバー」は**スタビライザーの 1 行のみ**。「それは魔法を使うことができ、システムリカバーの呪文を唱えることがある(確率:1/4)。」 |
| **A/B (詠唱の決定的確認)** | `SYSTEM_RECOVER` を一切持たない 洞窟オーク (126) に一時付与すると、傷ついた個体が「洞窟オークはシステムリカバーを実行した。」「洞窟オークは自己修復した。」「**洞窟オークは体力を回復したようだ。**」を出す。3 行目は `effect_monster_old_heal()` の note で**ボール経由でしか出ない**ため、隣接個体が回復したことが確定する。外すと出ない |
| 回復の実測 | 傷ついた個体の健康バンドが `wounded` → `lightly_wounded` → `unhurt` と改善 |
| スタビライザー本体の詠唱 | 検証用に INVISIBLE / BREAK_DOWN を外した個体 (**呪文の指定は実データのまま**) を召喚して確認。「スタビライザーはシステムリカバーを実行した。」「スタビライザーは完全に修復された！」「あなたのスタビライザーは体力を回復したようだ。」 |
| **プレイヤーが回復しないこと** | `PROJECT_NO_PLAYER` 導入前は 2 詠唱で HP 1782 → 1908 (**+126**)。導入後は 3 詠唱の間 HP が自然回復ぶん (約 16/ターン) しか増えず、「ひじょうに気分が良くなった。」も出ない。隣接モンスターの回復は引き続き発生する |
| ものまね (`m`) | イミテーターが詠唱を目撃すると「a) システムリカバー 0% 回復:180」(= `plev * 3`) を習得。実行すると「システムリカバーを実行した！」→ 自分が +180、隣接オークが「**勇気を取り戻した。**」「**体力を回復したようだ。**」で恐怖解除と回復 |
| 単体テスト | 533 ケース / 83,004 アサーション すべて成功 |

- **検証上の注意 1**: スタビライザーは `BREAK_DOWN` (主なしでは存在を維持できない) を持つため、
  **ウィザードの `n` (種族指定召喚) では湧かない / 湧いても自分の手番で消える**。
  `N` (ペットとして召喚) なら残るので、挙動の確認はこちらが早い。
- **検証上の注意 2**: 数値入力プロンプトの既定値を消すのは **`\x7f` (DEL)**。
  **`\x08` (BS) はカーソルを左へ動かすだけ**で、既定値 `1` の前に `10` を入れると
  `101` になる (ジャンプ先の階を誤って 101 階にしてしまった)。
- **検証上の注意 3**: 回復魔法は「手負いの個体が近くにいる」ことが詠唱条件なので、
  **無傷のまま待っても一度も唱えない**。ウィザードの `Y` (指定ダメージ・半径0の属性ボール) で
  対象を傷つけてから手番を進めること。

### モンスターの周囲継続ダメージ (`aura_damage`) — Issue #1676

`MonraceDefinition` に `tl::optional<MonraceAuraDamage> aura_damage`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で「自身を中心とした半径内のプレイヤー・
モンスターへ一定周期で属性ダメージを与え続ける」オーラを指定できる。
**未指定なら何も起きない**ので既定バランスは不変。

```jsonc
"aura_damage": {
  "attribute": "POIS",
  "radius": 2,
  "damage_dice": "1d4",
  "interval": 1,      // 任意。省略時は 1 (毎 tick)
},
```

| キー | 意味 |
|---|---|
| `attribute` | ダメージの属性。トークンは `r_info_attribute` (`AttributeType` の enum 名)。`death_explosion` と同じ表 |
| `radius` | 効果半径 (0〜20) |
| `damage_dice` | ダメージダイス (`XdY`)。**固定値は `"Nd1"`** と書く (`rand_range(1,1)` は乱数を消費しないため乱数列が変わらない) |
| `interval` | 発動周期 (`TURNS_PER_TICK` = 10 ゲームターン単位、1〜1000)。省略時 1 |

- 実装は `src/monster/monster-damage-aura.{h,cpp}` の
  `process_monster_damage_auras()`。発火は `process_world()`
  (`TURNS_PER_TICK` 周期) の `process_world_aux_sudden_attack()` の直前で、
  **D7 の継続毒 tick と同じ場所・同じ周期**。
- **既存の `project()` をそのまま使う**ので、属性耐性・免疫・弱点・被弾メッセージ・
  死亡時のドロップと経験値・プレイヤー側の装備破壊等はすべて通常のボールと同一。
  自前のダメージ処理は書いていない。
- **`interval` はセーブデータに状態を持たない。** `AngbandWorld::game_turn /
  TURNS_PER_TICK % interval == 0` でゲームターンから算出するため、
  **セーブデータバージョンの更新は不要** (monrace 定義自体も JSON 由来で非保存)。

#### フラグの選び方 (`PROJECT_KILL | PROJECT_JUMP`)

| フラグ | 理由 |
|---|---|
| `PROJECT_KILL` | 射程内のモンスターに効く。**プレイヤーへの被弾もこのフラグが決める** (`PROJECT_PLAYER` ではない。本書「システムリカバー」節参照) ので、これ 1 つで「プレイヤーないし他のモンスター」の両方を対象にできる |
| `PROJECT_JUMP` | 発生源＝着弾点。自身のマスで直に炸裂させる |
| **`PROJECT_GRID` を立てない** | 毎 tick 地形を変えると (炎で森を焼く等) 破壊的すぎるため。`death_explosion` は 1 回限りなので立てている |
| **`PROJECT_ITEM` を立てない** | 毎 tick 床のアイテムを壊し続けると、プレイヤーが置いた品まで消えて極めて煩わしいため |
| **`PROJECT_NO_HANGEKI` は不要** | `postprocess_by_effected_pet()` の当該分岐は `em_ptr->is_player()` 配下にあり、**発生源がモンスターのときは効かない**。モンスター同士が殴り合うかどうかはアライアンス (`is_hostile_to_melee()`) が決めるので、オーラの有無では変わらない |

- **自身には当たらない**。`is_affective()` (`effect-monster.cpp`) が
  「効果の発生源と同じモンスター」を除外するため、オーラ持ちは自分のオーラで
  傷つかない (MtG の「苦花」は支配者がライフを失うが、ここでは「周囲へ放つ」側に
  読み替えてある)。
- **距離で減衰する**。`make_description_of_affecred_monster()` の共通減衰
  `(dam + r) / (r + 1)` が効くので、半径 2 なら距離 1 で約 1/2、距離 2 で約 1/3。
  実測でも距離 1 の個体が最も速く削れる。
- **ペットにも当たる**。オーラはクリーチャーを区別しないので、オーラ持ちの隣に
  ペットを置くと削れる。

#### 実装上の注意

- **対象を先に確定させてから撃つ**。オーラは他個体を殺し得て `m_list` が
  書き換わるため、`process_monster_damage_auras()` は m_idx を `std::vector` へ
  集めた後にループを回し、撃つ直前に `is_valid()` を再確認する
  (先に撃った別個体のオーラで死んでいることがある)。
- **プレイヤーが死んだら即 return する**。オーラはプレイヤーを殺し得るので、
  死亡後に残りのオーラを撃たないよう `creature.is_dead()` を各反復で確認する。
- 思い出 (`display-lore-status.cpp`) は「それは半径2マスの周囲へ絶えず1d4の
  ダメージを放ち続ける。」の形で**半径・威力・周期だけ**を述べ、**属性は述べない**。
  `AttributeType` の多言語名テーブルが存在しない (`gf_descriptions` は
  `GF_POIS` のような内部名のみ) ため。属性は被弾時の表示と自分の耐性から分かる。
  表示は一度でも倒していること (`r_tkills > 0`) が条件。
- スキーマ `schema/MonraceDefinitions.schema.json` に `aura_damage` を登録済。

#### 付与済み: 苦花 (2323) のみ

| id | 種族 | Lv | attribute | radius | dice | interval |
|---|---|---|---|---|---|---|
| 2323 | 苦花 | 22 | `POIS` | 2 | `1d4` | 1 (既定) |

- **`POIS` を選んだ理由**: 「苦花」という名が示すとおり毒の花粉を撒く表現が最も
  自然で、毒耐性で緩和できる (= 対策が存在する) ため。MtG 的には黒マナの
  ライフロスなので `NETHER` も候補だが、地獄は経験値吸収の副作用が重い。
  純粋な削りにしたい場合は `MANA` / `MISSILE` にすればよい。
- **`POIS` は毒のステータス異常も付く**。`effect_player_poison()` が
  `mod_poison(randint0(dam) + 10)` を呼ぶため、**ダメージ量に関わらず隣接 1 ターン
  ごとに毒が 10 以上蓄積する**。これが実質的な「隣に立つな」の圧になっている
  (毒耐性があれば付かない)。きつすぎる場合は属性を変えること。
- **自分の召喚したフェアリーも巻き込む**。ただし実測では主力の
  ローウィンのフェアリー (5d10 ≈ 27HP) は生き残り、最弱の オナホ妖精 (3d6 ≈ 10HP)
  が稀に死ぬ程度。フェアリーは移動するのでオーラ圏外へ出ていく一方、苦花は
  `NEVER_MOVE` なので**オーラは据え置きの危険地帯として機能する**。
  オーラで自滅することはない (実測で 60 手番後も `unhurt`〜`lightly_wounded`)。

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| データ読込 | `aura_damage` を含むデータでゲームが正常起動 |
| 思い出 (スポイラー) | 「それは半径2マスの周囲へ絶えず1d4のダメージを放ち続ける。」 |
| **プレイヤー側 (A/B、決定的)** | `skill` (S_FAIRY) を一時的に外した 苦花 を隣に召喚 → 周囲にモンスターが居ない状態で **HP 2439 → 2415 (12 手番で -24)** かつ「**毒に侵されてしまった！**」。苦花 は `NEVER_BLOW` / `NEVER_MOVE` で呪文も無いので、**オーラ以外の加害経路が存在しない** |
| **モンスター側 (A/B、決定的)** | 同じ構成で 観葉植物くん (1294、`NEVER_MOVE` / `NEVER_BLOW` / 10d10) を 5 体 半径 2 以内に召喚 → 45 手番で `unhurt` → `lightly_wounded` → `wounded` と劣化し 1 体が死亡。**攻撃手段を持たない植物同士なのでオーラ以外の加害経路が無い** |
| 距離減衰 | 距離 1 の個体が最も速く削れ (20 手番で `wounded`)、距離 2 は遅い |
| 実データでの通し確認 | 苦花 を召喚して 25 手番 → HP -21 / 毒あり / フェアリー 5 体 / 苦花 は `unhurt` |
| 単体テスト | 533 ケース / 83,004 アサーション すべて成功 |

- **検証上の注意 1**: **JSON はゲーム起動時にしか読まれない**。スクラッチパッドの
  `lib/edit` を書き換えたら**必ずプロセスを再起動すること** (再起動せず測って
  「変更が効かない」と誤認した)。
- **検証上の注意 2**: 苦花 をそのまま召喚するとフェアリーが大量に湧いて殴ってくる
  ため、**オーラのダメージだけを測ることができない**。`skill` を一時的に外した
  A/B が必要。
- **検証上の注意 3**: 深い階 (30 階等) で測ると『スレン王』の一団等が混ざって
  苦花 を攻撃する。**浅い階 (3〜5 階) へワープしてから召喚すること**
  (フェアリーの強さは `rlev = monrace.level` なので階層に依らない)。

### 苦花 (Bitterblossom) のステータス是正 — Issue #1676

MtG の「苦花」に由来する**動かない植物系のフェアリー召喚モンスター**
(monrace id 2323)。「フェアリー召喚 (`S_FAIRY`) を持つ植物系の不動モンスター」という
器自体は上流由来のコミット `2a1286b3eb` で既に入っており、**本件で変更したのは
ステータスだけ** (観葉植物くん (1294) を土台にした是正)。

| 項目 | 観葉植物くん (1294) | 苦花 変更前 | 苦花 変更後 |
|---|---|---|---|
| `speed` | 0 | **-1** | **0** |
| `hit_point` | 10d10 (平均 55) | **6d8 (平均 27)** | **12d10 (平均 66)** |
| `vision` | 999 | **10** | **999** |
| `armor_class` | 20 | **1** | **24** |
| `alertness` | 3 | 0 | 0 (維持) |
| `level` / `rarity` / `exp` | 5 / 2 / 50 | 22 / 1 / 230 | **22 / 1 / 230 (維持)** |

- **変更前は「Lv22 なのに Lv5 のモンスターより弱い」状態**だった (HP 半分以下・AC 1)。
  苦花は `NEVER_BLOW` / `NEVER_MOVE` で自分では一切攻撃せず、脅威はすべて召喚した
  フェアリーに由来するため、**本体の耐久はそのまま「召喚を止めるまでの猶予」になる**。
  体力と AC を上げたぶん、プレイヤーは花を潰しきるまでに多くのフェアリーを相手にする。
- **`level` / `rarity` / `exp` は意図的に据え置いた**。これらは本体の強さではなく
  「どの深さに出て、倒すといくらになるか」の設定であり、さらに `S_FAIRY` の召喚強度は
  `rlev = monster_level_idx(floor, m_idx)` で**種族レベルに比例する**ため、観葉植物くんの
  Lv5 まで下げると召喚されるフェアリーも弱くなり Issue の趣旨から外れる。
  出現階を浅くしたい場合はここを下げる。
- **`RES_TELE` は付けなかった**。観葉植物くんは持っているが、不動の召喚役に
  テレポート耐性を与えると `TELE_AWAY` で無力化する手が消え「少し強化」の範囲を
  超えるため。無力化を許したくない場合は `flags` に `RES_TELE` を足せばよい。
- 召喚頻度 (`skill.probability` = `1_IN_6`) と `S_NUM_4` (1 回の詠唱で 4 体の召喚試行) も
  変更していない。Issue が求める「絶えず生み出し続け」はこの既定値で既に満たされている。
- **「周囲へダメージを与え続ける」ギミックは実装済み** (前節
  「モンスターの周囲継続ダメージ (`aura_damage`)」)。半径 2 / `1d4` / 毎ターンの
  毒オーラで、原作の「支配者がライフを失う」を「周囲へ放つ」に読み替えてある。
- **「フェアリーのならず者」(Faerie Rogue) も新設済み** (後述)。原作で苦花が
  生み出すトークンにあたる個体で、`FAIRY` フラグ持ちとして召喚プールに入る。
  **これで Issue #1676 の要件は出揃った。**

#### 召喚されるフェアリー (`SUMMON_FAIRY`)

`summon-checker.cpp` の `SUMMON_FAIRY` は `MonsterKindType::FAIRY` を持つ種族を選ぶ。
実データは **9 種** (Lv5〜49)。苦花 Lv22 では主に フェアリーのならず者 (2363, Lv10) /
ローウィンのフェアリー (2324, Lv12) / オナホ妖精 (2164, Lv5) が湧き、
テング (194, Lv10) / コティングリーの妖精 (1275, Lv12) / ペリット (1928, Lv9) /
ギュネ・フォス (2023, Lv18) / 子泣きじじい (2359, Lv20) も混じる
(ケット・シー (1262, Lv49) は召喚強度が届く深い階のみ)。

- **実測の内訳**: 鉄獄 12 階で苦花 1 体を 90 手番放置した延べ目撃数は
  オナホ妖精 1,163 / ローウィンのフェアリー 906 / **フェアリーのならず者 870** /
  子泣きじじい 238 / テング 101 / コティングリーの妖精 89 / ペリット 67 /
  ギュネ・フォス 14。**ならず者の追加で主力 3 種の 1 枠を占めるようになった**
  (画面上に同時 20 体を観測)。

#### フェアリーのならず者 (Faerie Rogue) — monrace 2363 の新設

原作で苦花が各ターン生み出す **「1/1 黒のフェアリー・ならず者クリーチャー・
トークン (飛行)」** に相当する個体。**データのみの追加**で C++ の変更は無い。

| 項目 | 値 | 原作との対応 |
|---|---|---|
| `symbol` | 暗い灰色の `I` | 黒のクリーチャー (`Black` = `TERM_DARK` は背景と同色で見えないため暗い灰色) |
| `hit_point` / `armor_class` | `2d8` (平均 9) / 24 | 1/1 トークン。ローウィンのフェアリー (`5d10`) の約 1/3 |
| `speed` | +10 | 飛行する妖精 |
| `level` / `rarity` / `exp` | 10 / 2 / 20 | ローウィンのフェアリー (Lv12 / rarity 2) と同格の出やすさ |
| `body_structure` | `AMORPHOUS` | 既存のフェアリー 4 種と同じ。**装備枠が実質無い**ので 1/1 トークンが鎧を着ない |
| `blows` | `TOUCH`/`EAT_GOLD` + `TOUCH`/`EAT_ITEM` + `STING`/`HURT` `1d4` | ならず者 = 盗賊。金と品を盗んで消える |
| `flags` | `WEIRD_MIND` / `FRIENDS` / `CAN_FLY` / `RAND_25` / `TAKE_ITEM` / `EVIL` / `ROGUE` / `FAIRY` | 飛行 / 黒 (`EVIL`) / ならず者 (`ROGUE`) / 群れ (トークンが溜まる) |

- **`body_structure` に `WINGED_HUMANOID` を使っていないのは意図的**。人型系は
  `is_armament_capable()` が真で、かつ `ROGUE` は `ARMED_PROFESSION_MASK` に含まれる
  ため、武装度充填 (`level * 50` = 500) で全身に装備を着てしまう。1/1 トークンが
  鎧兜で現れるのは原作と食い違うので、既存フェアリーと同じ `AMORPHOUS` に揃えた。
- **`DROP_CORPSE` / `DROP_SKELETON` を持たない**ので死体を遺さない (MtG の
  トークンが消滅するのと整合。ローウィンのフェアリーも同様)。
- **`WILD_*` を 1 つも持たない**ので荒野には出ず、ダンジョンと召喚のみ。
- **`rarity` を 1 にしなかったのは既存バランスへの配慮**。`SUMMON_FAIRY` の抽選は
  `100 / rarity` の重みなので、rarity 1 にすると全フェアリー召喚者のプールを
  このモンスターが独占し、苦花の脅威の質 (ローウィンのフェアリーの幻覚・盲目・
  筋力吸収) まで置き換わってしまう。
- **`ROGUE` の思い出表示は出ない**。`monster-lore.cpp` が `lore_ptr->kind_flags` へ
  コピーするのは約 70 種だけで、`display-lore.cpp` が参照する約 140 種のうち
  `ROGUE` / `WARRIOR` / `SOLDIER` / `MAGE` / `NINJA` / `SAMURAI` / `ELF` / `DWARF`
  等は**どのモンスターでも表示されない** (本件の追加で生じたものではない既存の穴)。
  `ROGUE` フラグ自体は `player_birth_as_monster` の等価職業 (= 盗賊) として機能する。
- **セーブデータバージョンの更新は不要**。`load_lore()` は思い出の件数を
  `rd_u16b()` でファイルから読み、`loading_max_monrace_id` を超える分は
  `monrace.reset_max_number()` で初期化するため、**末尾への monrace 追加は
  旧セーブとの後方互換が保たれる** (新モンスターの思い出が空で始まるだけ)。
  **中間挿入は禁止** (思い出が全部ずれる)。

**実測 (ヘッドレス)**

| 項目 | 結果 |
|---|---|
| データ読込 | 新トークンを含むデータでゲームが正常起動 (未知トークンは読込時エラーなので、起動自体が検証になる) |
| ID の認識 | ウィザードの `n` のプロンプトが `MonsterID(1-2363)` と出る (末尾追加の確認) |
| 思い出 (スポイラー) | `=== Num:2363 Lev:10 Rar:2 Spd:+10 Hp:2d8 Ac:24 Exp:20` / 「**この邪悪なる妖精**を倒すことは…」「それは通常**集団**で現れる」「それは**空を飛び、アイテムを拾う**ことができる」「それはまれにテレパシーで感知できる」「それは**触って金を盗み、触ってアイテムを盗み、1d4 のダメージで刺して**攻撃する」 |
| **苦花からの召喚** | 鉄獄 12 階に苦花 1 体を召喚して 90 手番放置 → **画面上に同時 20 体**、延べ目撃数 870 (上記内訳) |
| 群れ生成 (`FRIENDS`) | ウィザードの `n` で 6 回召喚 → **36 体**が湧く |
| `TAKE_ITEM` | 「**大型のフェアリーのならず者が大地震の巻物を拾った。**」「**フェアリーのならず者がLv2 暗黒の魔法書[暗黒大成]を拾った。**」 |
| 打撃 | 「フェアリーのならず者に**触られた**。」(`TOUCH` 命中) / 「…の攻撃をかわした。」 |

- **検証上の注意**: AC131 の高レベルキャラクタでは Lv10 の打撃がほぼ当たらないため、
  窃盗そのもの (「お金を盗まれた！」) は観測しづらい。**床の品を拾う `TAKE_ITEM` の方が
  盗賊挙動の確認には確実**。
- **検証上の注意 2**: 既定キー配置では `\r` (Enter) が**コマンドメニューを開く**ため、
  `-more-` 送りに `\r` を無条件連打すると ものまね の呪文選択に入り込む。
  画面に「続く」がある時だけ `\r`、それ以外は `\x1b` (ESC) で閉じること。

#### 併せて直した既存バグ: 召喚メッセージの書式指定子

苦花の召喚を実測したところ **「`%s^`が魔法でフェアリーを召喚した。」**と書式指定子が
そのまま表示された。`src/mspell/mspell-summon.cpp` の召喚メッセージは
`MSpellMessageFormat` が `fmt` へ移行した後も **printf 時代の `%s^` のまま**残っていた
もので (本書「`curse_list` の書式指定子」節が「未着手」と記録していた残存分)、
**14 の召喚呪文・計 39 箇所**を `{}` へ直して解消した。

| 影響していた呪文 | |
|---|---|
| `S_FAIRY` (フェアリー) / `S_APE` (類人猿) / `S_BIRD` (鳥) | `S_NASTY` (クッソ汚いモンスター) |
| 混沌の王族 / `S_GOLEM` (ゴーレム) / `S_CAT` (猫) | `S_PERVERT` (変質者) / `S_PUYO` (ぷよ) |
| `S_HOMO` (ホモ) / `S_WALL` (壁) / `S_INSECT` (昆虫) | `S_ROBOT` (ロボット) / `S_ELDRAZI` (エルドラージ) |

- **`^` (先頭大文字化) は不要**。`print_monspell_message()` (`src/mspell/mspell-util.cpp`)
  は第 0 引数に `str_upcase_first()` 済みの詠唱者名を渡すので、素の `{}` で足りる
  (直上の `S_HYDRA` が既に `{}` で書かれており、これが正しい形)。
- 併せて `src/view/display-lore-status.cpp` の `TIMID` の思い出 1 行も
  (周囲の行と同じ `fmt::format(..., str_upcase_first(Who::who(lore_ptr->msex)))` の形へ)
  直した。**これでリポジトリ全体から `%s^` が消えた**ので、以後 `grep -rn '%s\^' src/` が
  0 件であることが退行検知になる。

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| データ読込 | 変更後の JSON でゲームが正常起動 |
| 思い出 (スポイラー `mon-info.txt`) | `=== Num:2323 Lev:22 Rar:1 Spd:+0 Hp:12d10 Ac:24 Exp:230` / 「それは AC24 の防御力と 12d10 の体力がある。」「9990 フィート先から侵入者に気付く」 |
| 召喚 | 鉄獄 25 階に 1 体召喚して 50 手番待機 → **ローウィンのフェアリー 20 体 + テング / ギュネ・フォス / 子泣きじじい**が湧き、視界が埋まる |
| 書式修正の確認 | 「**苦花が魔法でフェアリーを召喚した。**」(修正前は `%s^が魔法で…`) |
| 単体テスト | 533 ケース / 83,004 アサーション すべて成功 |

- **検証上の注意**: 召喚されたフェアリーは幻覚・盲目・筋力吸収・矢を撃ってくるため、
  低レベルのキャラクタでは観測前に死ぬ。実測は Lv60 / HP 2400 のキャラクタで行った。

### 淫夢の王『田所浩二』 — monrace 2364 の新設

メンテナ指定により、**アンバーの王『オベロン』(860) を雛形にした野獣先輩版のユニーク**を
新設した。指定は「`HOMO_SEXUAL` と `NASTY` を足し、アンバーの王族召喚 (`S_AMBERITES`) で
なく**くっそ汚い奴らの召喚 (`S_NASTY`)** を持たせる」。

| 項目 | 値 | オベロン (860) |
|---|---|---|
| `symbol` | 琥珀色の `p` | 万色の `p` |
| `level` / `rarity` / `exp` | 99 / 2 / 114514 | 99 / 1 / 130000 |
| `speed` / `armor_class` | +30 / 145 | +35 / 165 |
| `hit_point` | `114d114` | `99d111` |
| `civilization` | `INDUSTRIAL` | `IRON` |
| `armament_level` | **0** (全裸) | 未指定 + `equip_kind` グレート・ソード |
| `blows` | 浣腸/肛門破壊 12d12 / 拳 12d12 全ステータス- / 蹴 10d10 / 触 10d8 魔力- | 殴 10d12 ×4 |
| 固有フラグ | **`NASTY`** / **`HOMO_SEXUAL`** / `YAZYU` / `HUMAN` | `AMBERITE` + `player_race: AMBERITE` + `alliance: AMBER` / `ATTR_MULTI` / `HAS_LITE_2` / `REFLECTING` / `AURA_FIRE` / `AURA_ELEC` |
| 召喚 | `S_MONSTERS` / **`S_NASTY`** | `S_AMBERITES` / `S_DEMON` / `S_CYBER` / `S_HI_DRAGON` / `S_HI_UNDEAD` / `S_MONSTERS` |

- **`QUESTOR` は意図的に付けていない。** 同フラグはカオス武器の即死耐性・変身/魅了/量子
  消失の無効化・『混沌のサーペント』の勝利判定 (`monster-death.cpp`) に繋がるため、
  淫夢の王に与えるのは過剰。
- **`armament_level: 0`** で武装度充填を止めてある (全裸が本体なので)。職業フラグを
  1 つも持たないので `has_armed_profession()` 側でも止まるが (2 条件 AND なので
  **明示指定すると職業ゲートは外れる**)、`budget <= 0` で即 return するため結果は同じ。
  **ただし一般ドロップ (`ONLY_ITEM` + `DROP_GREAT` + `DROP_2D2`/`3D2`/`4D2`) は別経路**
  なので、`give_drop_item_to_monster()` → `acquire_item()` の自動装備で**武器や防具を
  身に着けた状態で湧く** (実測で エスパドン を構えて殴ってきた)。これはオベロンと同じ
  挙動で、武装度充填が止まっているのは「全身 7 部位にレベル相応の装備が配られる」分
  だけである。完全な全裸にしたいならドロップ個数フラグを外すこと (ボスとしての
  戦利品も消える)。
- **`FORCE_MAXHP` なので基礎HPは `hit_dice.maxroll()` 固定** (= 114×114 = **12996**)。
  `roll_monster_hp_table(force_max=true)` は per-level ダイスをロールせず
  `max_total * (i+1) / effective_level` で按分し、最終レベルでちょうど `maxroll()` に
  到達させる (本書「レベル別HPテーブル」節)。オベロンは `99d111` = 10989 なので
  **約 1.18 倍**。後段で能力値由来の CON 補正 (`calc_max_hp_con_bonus`) が加算され、
  `MONSTER_MAXHP` (= 10,000,000) でクランプされる。
- **能力値は JSON 未指定なのでレベル比例の既定補正が入る** (`monrace.level × 1.0` =
  表示 +99.0)。Lv99 なので 6 能力値すべてが表示 107〜116 相当まで上がり、CON 経由で
  最大HPへさらに乗る。絞りたい場合は `stat_modifiers` を明示指定する。
- **`HOMO_SEXUAL` 持ちの最高レベル個体**になる (従来は 創造神『KMR』Lv95 /
  太陽神『GO』Lv94、遍在する汚物『野獣先輩』は Lv70)。flavor の「遍在する汚物が
  彼の影に過ぎぬ」はこの序列に合わせたもの。

#### `S_NASTY` が実データで使えなかった 3 つの穴 (本件で修正)

`MonsterAbilityType::S_NASTY` は enum も `spell_RF6_S_NASTY()` の実装も揃っていたが
**保有者 0 体**だった。原因は独立した 3 つの穴:

| # | 穴 | 修正 |
|---|---|---|
| 1 | **JSON トークンが未登録** (`r_info_ability_flags`, `race-info-tokens-table.cpp`) | `{"S_NASTY", MonsterAbilityType::S_NASTY}` を追加。**これが無いとデータから到達できない** (書くと読込時エラーで起動しない) |
| 2 | **思い出に出なかった** (`set_summon_types()`, `magic-types-setter.cpp`) | 「汚いモンスター召喚」を追加 |
| 3 | **召喚の反復回数が `std::min(1, rlev / 20)`** (`mspell-summon.cpp`) | 兄弟の召喚呪文は全て `std::max`。`min` では **rlev 20 未満で 0 回**になり、メッセージだけ出て 1 体も召喚しない。`std::max` に修正 |

- **`spell_RF6_S_GOLEM` の同じ `std::min(1, rlev / 25)` は別コミットで修正した**
  (下記「`S_GOLEM` の反復回数 typo」)。当初この文書は「S_GOLEM には既存の保有者が
  いるためバランス変更になる」と書いていたが、**これは誤り**で S_GOLEM も
  JSON トークン未登録・保有者 0 の死にコードだった。
- **トークン未登録だった残り 4 つ (`S_APE` / `S_HOMO` / `S_PERVERT` / `S_PUYO`) も
  本件に続く別コミットで登録済み。** `S_GOLEM` を含む 5 つのトークンと、併せて
  見つかったディスパッチ・思い出の穴は次節「召喚特技 31 種の配線完成」を参照。

#### `S_GOLEM` の反復回数 typo (別コミットで修正)

`spell_RF6_S_GOLEM()` の召喚反復回数も `std::min(1, rlev / 25)` だった。
**`mspell-summon.cpp` で `rlev` に比例させる召喚呪文は 7 つあり、`min` は
S_GOLEM だけ**で残り 6 つはすべて `max` (うち 3 つは**除数まで同じ `rlev / 25`**)。

| 関数 | 反復回数 |
|---|---|
| `spell_RF6_S_NASTY` | `std::max(1, rlev / 20)` |
| **`spell_RF6_S_GOLEM`** | **`std::min(1, rlev / 25)` → `std::max(...)` に修正** |
| `spell_RF6_S_CATS` / `S_PERVERTS` / `S_PUYO` | `std::max(1, rlev / 25)` |
| `spell_RF6_S_ROBOT` | `std::max(1, rlev / 25)` |
| `spell_RF6_S_ELDRAZI` | `std::max(1, rlev / 30)` |

- **`min` だと `rlev < 25` で 0 回**になり、メッセージだけ出て 1 体も召喚しない。
  `rlev >= 25` でも常に 1 回で、レベル比例の意図が死んでいた。
- **保有者 0 なので実データのバランスは不変**。`S_GOLEM` は
  `r_info_ability_flags` に未登録 (= `skill.list` に書けない)・realm 写像 (C6) にも
  `set_summon_types()` にも無く、ものまね / 青魔法も「モンスターの詠唱を目撃する」
  ことが習得条件なので、**どの経路からも発動し得ない**。
- `SUMMON_GOLEM` のプールは**シンボル `g` で選ぶ** (`summon-checker.cpp`。
  `MonsterKindType::GOLEM` フラグではない)。実データは非ユニーク 67 種
  (Lv 最小 4 / 中央 30 / 最大 127、Lv40 以上が 27 種) で、将来 `S_GOLEM` を
  データから使えるようにした際に困らない規模がある。
- **`grep -n "std::min(1, rlev" src/mspell/mspell-summon.cpp` が 0 件であることが
  退行検知になる。**

**実測 (A/B、決定的)**: データから到達できない呪文なので、検証には
`race-info-tokens-table.cpp` へ **`S_GOLEM` トークンを一時登録**してビルドし直し
(検証後に revert)、洞窟オーク (126, **Lv7 = rlev 7**) に `S_GOLEM` / `1_IN_1` を
一時付与した。掃討済みの鉄獄 5 階で

- 「**洞窟オークが魔法でゴーレムを召喚した！**」が出る
- **マイア (Lv10) / 羽ばたき飛行機械 (Lv4) / メムナイト (Lv6) が湧き、3 種とも
  シンボル `g`** (= `SUMMON_GOLEM` のプール)

**rlev 7 では旧 `std::min(1, 7/25)` = 0 回なので 1 体も湧かない**から、これが
修正の効果の証明になる (S_NASTY の A/B と同じ形)。ビルド警告 0 /
単体テスト 533 ケース・83,006 アサーション成功。

#### 併せて埋めた思い出の表示漏れ

要約表示の 2 つのテーブルが、本文 (prose) 側より狭くなっていた。**どちらも本件とは
独立の既存の穴**だが、新モンスターの要約行がそれぞれ空欄・`?` になるため同時に埋めた。

| テーブル | 漏れていたもの |
|---|---|
| `summon_magic_defs()` (`display-lore-magics.cpp`、`[召喚魔法]` 行) | `S_NASTY` / `S_FAIRY` / `S_APE` / `S_BIRD` / `S_WALL` / `S_INSECT` の 6 種。コメントが `// set_summon_types()` と明記しているとおり同関数と同順・同数 (24 件) に揃えた |
| 打撃手段の略名 (`display-lore-attacks.cpp`、`[打撃]` 行) | `ENEMA` / `BIND` / `WHISPER` / `STAMP` / `FECES` / `PUTAWAY` / `CHOKE` の 7 種。`default: return _("?", "??")` に落ちていた |

- **`S_FAIRY` の漏れは苦花 (2323) の実害**だった。同個体の `[召喚魔法]` 行は
  **空欄**で、本文だけが「フェアリーを召喚」と述べていた。
- 打撃側は修正後、**全 2,364 種のどの `[打撃]` 行にも `?` が残っていない**ことを確認した
  (`grep -c '\[打撃\].*?' mon-info.txt` = 0)。これが退行検知になる。
- **`MonsterAbilityType` / `RaceBlowMethodType` に値を足すときはこの 2 テーブルも
  確認すること。** どちらも switch ではなく表なので、足し忘れてもコンパイルは通る。

#### `HOMO_SEXUAL` をユニークに付けても生成上の危険が無い理由

`HOMO_SEXUAL` を消費する生成経路は 3 つあり、**いずれもユニークを弾く**。

| 経路 | ユニークを弾く仕組み |
|---|---|
| とくさん襲来 (`SUMMON_TOKUSAN`、プレイヤーの `HOMO_SEXUAL` 変異が `process_world()` で 1/1919 発火) | `summon_specific()` に `PM_ALLOW_UNIQUE` を渡さないため `summon_specific_okay()` が UNIQUE を除外 |
| `しゃぶれよ` テキストコマンド (`SUMMON_HOMO`) | 同上 (`PM_NO_PET` のみ) |
| GAY_NEST / LES_PIT (`vault_aux_gay` / `vault_aux_les`) | `is_suitable_for_figurine()` が UNIQUE と `FORCE_DEPTH` を除外 |

残る消費者は `esp_homo` によるテレパシー感知と思い出タグだけなので、**付与の実効は
flavor と感知のみ**。

#### 生成できる階層 (`FORCE_DEPTH`)

`FORCE_DEPTH` + `level: 99` なので、`place_monster_one()` の
`is_deep = FORCE_DEPTH && (floor.dun_level < monrace.level)` により
**地下 99 階より浅い階では一切生成されない** (ウィザードの `n` / `N` でも同じ)。
検証時は `j` で 鉄獄 99 階へ飛ぶこと。

#### EUC-JP で書けない文字に注意

日本語版の内部エンコーディングは EUC-JP (`utf8_to_sys`) なので、
**`—` (U+2014 EM DASH) は変換できない**。`―` (U+2015 HORIZONTAL BAR) は変換できる。
flavor 文を書いたら `python3 -c "...".encode('euc_jp')` で全文を通して確認すること
(当初 flavor 末尾に `——` を使っていて落ちるところだった)。

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| トークン読込 | `"S_NASTY"` を含むデータでゲームが正常起動 (未知トークンは読込時エラーなので、起動自体がトークン登録の検証になる) |
| ID の認識 | ウィザードの `n` のプロンプトが `MonsterID(1-2364)` と出る (末尾追加の確認) |
| 思い出 (スポイラー) | `=== Num:2364 Lev:99 Civ:工業化 Rar:2 Spd:+30 Hp:12996 Ac:145` / `[ユニーク][男性][邪悪][人間][工業化文明]` / 本文「…**モンスター複数召喚、汚いモンスター召喚**の呪文を唱えることがある(確率:1/2)。」「**12d12 のダメージで浣腸して肛門を破壊し**、…」 |
| 要約行 (修正後) | `[打撃] 浣12d12 \| 拳12d12全- \| 蹴10d10 \| 触10d8魔-` (修正前は `?12d12`) / `[召喚魔法] モンスター複数 汚い怪物` (修正前は モンスター複数 のみ) |
| 要約行の退行検知 | 全 2,364 種のどの `[打撃]` 行にも `?` が残っていない。苦花 (2323) の `[召喚魔法]` 行も空欄から `フェアリー` になった |
| 生成 | 鉄獄 99 階 (`^A Z` で掃討済み) に `n` + ID 2364 で召喚 → `淫夢の王『田所浩二』` が生成される。**98 階以浅では `FORCE_DEPTH` で生成されない** |
| 打撃 | 「**淫夢の王『田所浩二』に浣腸された。**」(`ENEMA` が命中) / 「**淫夢の王『田所浩二』にパンチされた。**」 |
| **実データでの通し確認 (6 手番)** | 「**<破滅の手>を放った！**」(`HAND_DOOM`) / 「**地獄球の呪文を唱えた。**」(`BA_NETH`) / 「**あなたを指さして「死ね」と叫んだ。**」(`CAUSE_4` = 害悪) / 「**浣腸された。**」/「**パンチされた。**」/ 「**淫夢の王『田所浩二』がクッソ汚いモンスターを召喚した！**」= **実データのまま `S_NASTY` の直接メッセージも確認** |
| 一般ドロップの自動装備 | 「**淫夢の王『田所浩二』はエスパドンで攻撃してきた。**」。`armament_level: 0` でも `DROP_GREAT` の一般ドロップが `acquire_item()` で自動装備される (上記の注記参照) |
| **A/B (`S_NASTY` の決定的確認 1)** | `skill` を 1 つも持たない **洞窟オーク (126)** に `S_NASTY` / `1_IN_1` を一時付与すると、「**洞窟オークがクッソ汚いモンスターを召喚した！**」が出て、掃討済みの階に **どじょうくん / 小型MUR肉 / スローロリスくん** (いずれも `NASTY`) が湧く。**rlev 7 なので旧 `std::min(1, 7/20)` では 0 体**であり、`std::max` 修正の効果もここで確定する |
| **A/B (`S_NASTY` の決定的確認 2)** | 本人の `skill` を `S_NASTY` のみ / `1_IN_1` に一時付与すると、「**淫夢の王『田所浩二』がクッソ汚いモンスターを召喚した！**」が 19 手番で 3 回出て、掃討済みの階に **14 種 61 体が湧き、14 種すべてが `NASTY`** (目力先輩 / 課長猫 / 哀叫拓也 / イカせ隊員 / 糞の壁 / ミミック(糞便) / シン・MUR肉 / 巨大目力先輩 / 課長天使 等) |
| 実データでの召喚 | 実データ (24 呪文 / 1 in 2) のまま戦うと `S_MONSTERS` と混ざるため直接のメッセージは出にくいが、掃討済みの階に **シン・MUR肉 (Lv67) / 多脚ひで (Lv30) ×3 / ケツを浣腸する手 (Lv6) / 手を入れる専門家 (Lv17)** が湧き、いずれも `NASTY` |
| `SUMMON_NASTY` のプール | `NASTY` 非ユニーク **86 種** (Lv 最小 0 / 中央値 18 / 最大 99、Lv40 以上が 11 種)。Lv99 の詠唱者には十分 |
| 単体テスト | 533 ケース / 83,006 アサーション すべて成功 |

- **検証上の注意 1**: `FORCE_DEPTH` + `level: 99` なので**浅い階ではウィザードの `n` でも
  湧かない** (`place_monster_one()` の `is_deep` 判定)。「召喚できない」と誤認しやすい。
- **検証上の注意 2**: 実データの田所浩二は Lv60 / HP 2439 のキャラクタを**数手番で殺す**
  (12d12 ×2 + 10d10 + 10d8 を速度 +30 で振る)。長く観測するには scratchpad の
  `lib/edit` だけで `blows` を `1d1` に落とす A/B が必要。
- **検証上の注意 3**: 召喚呪文の選択は `choose_attack_spell()` で
  **距離 4 未満だと先に `tactic` が 75% で選ばれる**ため、テレポート系を持つ個体では
  隣接しているほど召喚が出にくい。24 呪文のうち召喚は 2 つなので、実データのまま
  直接メッセージを狙うのは効率が悪い。
- **検証上の注意 4**: プレイヤーが死ぬと**セーブファイルが壊れて次回起動で
  「セーブファイルが壊れています」になる**。検証用セーブは必ず別名で退避しておくこと。

### 召喚特技 31 種の配線完成 (トークン 5 件 / ディスパッチ 3 件 / 思い出 7 件)

`MonsterAbilityType` の召喚特技は全 31 種あるが、**実装はあるのに配線が欠けていて
データから使えない・思い出に出ない**ものが多数残っていた。`S_NASTY` (前節) と
`S_GOLEM` に続き残り全てを埋め、**31 種すべてが「JSON に書ける / 両方の
ディスパッチに乗る / ものまねの表に載る / 思い出の本文と要約の双方に出る」**状態に
した。

#### 配線すべき 7 箇所 (`MonsterAbilityType` に値を足すときの検算表)

| # | 箇所 | 足し忘れると |
|---|---|---|
| 1 | `r_info_ability_flags` (`info-reader/race-info-tokens-table.cpp`) | **`skill.list` に書けない** (書くと読込時エラーで起動しない) |
| 2 | 対プレイヤーのディスパッチ (`mspell/assign-monster-spell.cpp` の `monspell_to_player_impl`) | **プレイヤーを狙っても何も起きない** (`default: break` → `make_invalid()`) |
| 3 | 対モンスターのディスパッチ (同 `monspell_to_monster_impl`) | モンスター同士で何も起きない |
| 4 | `monster_powers` (`mspell/monster-power-table.cpp`) | ものまね / 青魔法の一覧に名前が出ない |
| 5 | `monster_powers_short` (同) | 同・短縮名が出ない |
| 6 | `set_summon_types()` (`lore/magic-types-setter.cpp`) | **思い出の本文に出ない** |
| 7 | `summon_magic_defs()` (`view/display-lore-magics.cpp`) | **思い出の `[召喚魔法]` 要約行に出ない** |

- 6 と 7 はコメントが `// set_summon_types()` と明記しているとおり**同順・同数**に
  保つこと (現在とも 31 件)。
- `RF_ABILITY_SUMMON_MASK` / `mane_info` (`cmd-mane.cpp`) /
  `blue-magic-caster.cpp` は**元から 31 件揃っていた**ので対象外。
  `learnt-info.cpp` は召喚系を 1 件も持たない (威力を持たない呪文群なので正常)。
- **どれも switch ではなく表か case の列挙なので、足し忘れてもコンパイルは通る。**
  下記の検算スクリプトを使うこと。

#### 本件で埋めた穴 (8 能力)

| ability | 欠けていたもの | 実データの保有者 |
|---|---|---|
| `S_APE` (119) | **トークン / 対プレイヤー・対モンスターの両ディスパッチ / `monster_powers_short`** の 4 箇所 | 0 |
| `S_HOMO` (114) | トークン / **対プレイヤーのディスパッチ** / 思い出 2 箇所 | 0 |
| `S_PERVERT` (115) | トークン / 思い出 2 箇所 | 0 |
| `S_PUYO` (113) | トークン / 思い出 2 箇所 | 0 |
| `S_GOLEM` (99) | トークン / 思い出 2 箇所 (反復回数 typo は前コミットで修正済) | 0 |
| **`S_CAT` (112)** | **思い出 2 箇所** (トークンは元からあった) | **1 (王妃『べルシエル』2288)** |
| `S_CHOASIANS` (95) | 思い出 2 箇所 | 0 |
| `S_ELDRAZI` (121) | 思い出 2 箇所 | 0 |

- **`S_CAT` だけは実データに保有者がいる実害**だった。王妃『べルシエル』
  (2288, Lv39, 詠唱率 **1/1**) は解説文が「猫を下僕にして様々な悪しき事を企んで
  いた」と述べ実際に `S_CAT` を毎ターン唱えるのに、**思い出は本文も
  `[召喚魔法]` 行もネコに一言も触れていなかった**。
- **`S_APE` はディスパッチが両経路とも無かった**ため、トークンだけ登録しても
  `make_invalid()` に落ちて一切発動しない。トークンと同時に埋める必要があった。
- `S_CAT` 以外の 7 種は保有者 0 なので**実データのバランスは不変**。思い出の
  表示が増えるのも `S_CAT` の 1 行だけ。
- **反復回数の `std::min`/`std::max` typo は残っていない**。`rlev` 比例の 7 関数は
  全て `std::max`、`S_APE` / `S_HOMO` / `S_CHOASIANS` は `S_NUM_4` 固定。
  `grep -n "std::min(1, rlev" src/mspell/mspell-summon.cpp` が 0 件であることが
  退行検知になる (前節参照)。

#### 召喚プールの規模 (実データ)

トークンを登録しても**プールが空なら 1 体も湧かない**ので、使う前に確認すること。
`summon-checker.cpp` の述語は `S_GOLEM` だけ**シンボル `g`** で、残りは
`MonsterKindType` のフラグで選ぶ。

| ability | プールの述語 | 非ユニーク | レベル帯 |
|---|---|---|---|
| `S_APE` | `MonsterKindType::APE` | 3 | Lv8〜20 |
| `S_HOMO` | `HOMO_SEXUAL` | 35 | Lv0〜99 |
| `S_PERVERT` | `PERVERT` | 9 | Lv0〜70 |
| `S_PUYO` | `PUYO` | 12 | **Lv25〜55** |
| `S_GOLEM` | シンボル `g` | 67 | Lv4〜127 |
| `S_CAT` | `CAT` | 19 | Lv0〜49 |
| `S_ELDRAZI` | `ELDRAZI` | 13 | Lv10〜99 |
| `S_CHOASIANS` | `CHOASIAN` | 2 | Lv25〜60 (プール全体は Lv25〜60) |

- **`S_CHOASIANS` のプールは当初空だった**が、後述「混沌の王族 (`CHOASIAN`) の
  付与」で 6 体を付与して解消済み。**ただし 6 体とも UNIQUE / 非 UNIQUE に
  関わらずアライアンス `COCHAOS` を持つため、`PM_ALLIANCE_LIMIT` で全部弾かれる**
  問題が別にあった (同節参照)。
- `S_PUYO` は**プール最低が Lv25** なので、低レベルの詠唱者では空振りする
  (`summon_specific` は詠唱者のレベルでプールを絞る)。

#### クイルスルグの「自分中心に召喚する」判定 (召喚特技 31 種すべてが対象)

`assign-monster-spell.cpp` は `MonsterKindType::QUYLTHLUG` 持ちの召喚を
**自分のマスを中心に湧かせる**。判定は対プレイヤー (`monspell_to_player_impl`) と
対モンスター (`monspell_to_monster_impl`) の 2 箇所にあり、どちらも
**`RF_ABILITY_SUMMON_MASK` を参照する 1 つの `if`** に統一してある。

```cpp
// クイルスルグは自身を中心に召喚する。召喚特技は全 31 種が対象なので
// 個別に case を並べず RF_ABILITY_SUMMON_MASK を参照する (特技を足しても追従する)
if (r_ptr->kind_flags.has(MonsterKindType::QUYLTHLUG) && RF_ABILITY_SUMMON_MASK.has(ms_type)) {
    x = m_ptr->x;
    y = m_ptr->y;
}
```

- **以前は 22 種 / 23 種を個別 `case` で並べた switch 2 つ**で、
  **互いに非対称** (`S_BIRD` が対モンスター側にしか無い) かつ 8〜9 種が漏れていた。
- **`RF_ABILITY_SUMMON_MASK` は召喚特技ちょうど 31 種で、`S_` 以外の値を 1 つも
  含まない**ので、意図 (「召喚なら自分中心」) をそのまま表せる。列挙の二重記述も
  消えて 65 行が 11 行になった。
- **今後 `MonsterAbilityType` に召喚特技を足したときは自動で追従する**
  (マスクに足せば済む)。前節の検算表の 7 箇所にこの判定を加える必要はない。

**これは実データに効くバランス変更**。影響は 1 種族の 1 特技だけ。

| 種族 | 変化 |
|---|---|
| **巨大サイバーワイアーム天使悪魔リッチ (929, Lv99, QUYLTHLUG)** | `S_DEAD_UNIQUE` (ユニーク・モンスター口寄せ) が**プレイヤーの位置 → 自分の位置**に湧くようになる。同個体は召喚特技を 16 種持ち、残り 15 種は元から自分中心だったので、**1 種だけプレイヤーの足下に湧く不整合が解消する** |
| 他の QUYLTHLUG 15 種 | 漏れていた 9 種の特技を 1 つも持たないため**挙動不変** |

- `S_BIRD` の非対称も解消したが、**`S_BIRD` を持つ QUYLTHLUG は実データに
  存在しない**ので実挙動は変わらない。
- 口寄せが自分の足下に湧くと**プレイヤーから遠い位置に敵が溜まる**ため、
  929 戦では「ユニークが自分の周りに湧かなくなる」= 対峙が楽になる方向。
  従来の挙動へ戻したい場合は `RF_ABILITY_SUMMON_MASK.has(ms_type)` を
  `ms_type != MonsterAbilityType::S_DEAD_UNIQUE && RF_ABILITY_SUMMON_MASK.has(ms_type)`
  にすればよい。

**実測 (ヘッドレス、決定的)**: 召喚位置を測るには**召喚された個体が動かない**ことが要る。
`S_PUYO` のプール (`MonsterKindType::PUYO`) は **12 種すべて `NEVER_MOVE` かつ呪文を
1 つも持たない**ので、湧いた位置がそのまま残り干渉もしない。しかも `S_PUYO` は
**旧実装では両方の一覧から漏れていた**ので、本変更の経路をちょうど突く。

クイルスルグ (342, `NEVER_MOVE`) の `skill` を `S_PUYO` / `1_IN_1` に一時付与し
(scratchpad のみ)、開けた砂漠 Lv30 で掃討 → 召喚 → プレイヤーだけ距離 10 まで離れ、
15 手番待機して全感知した。

| 項目 | 結果 |
|---|---|
| 待機中に**新規出現**した 9 体 (m_idx 差分で特定) | **全 9 体がクイルスルグまで距離 2** / プレイヤーまで 8〜12 |
| フロア上の全ぷよ 21 体 | クイルスルグまでの距離は **1〜3 のみ** (`mon_scatter(..., 2)` の半径と一致) |
| プレイヤー (距離 10) の半径 2 以内のぷよ | **0 体** |

**旧実装なら召喚中心はプレイヤーの位置**なので、新規 9 体はプレイヤーの半径 2 以内
(= クイルスルグから約 10) に湧くはずで、観測結果はその正反対。これで「召喚中心が
詠唱者に移った」ことが確定する。

- **検証上の注意**: 最初は `S_CAT` で測ろうとしたが、**ベルシエルの白猫/黒猫が
  `TELE_TO` でプレイヤーを引き寄せる**ため距離が保てず、さらに猫は移動するので
  湧いた位置が分からなくなった。**召喚位置の検証には「動かず呪文も持たない」
  プールを選ぶこと。**
- **検証上の注意 2**: ぷよは不動なので半径 2 の 24 マスが埋まると `mon_scatter()` が
  失敗して以降の詠唱が空振りする (実測で 8 体で飽和した後、プレイヤーが離れてから
  また 9 体湧いた = 空きマスができたぶんだけ湧く)。**「湧かなくなった」を
  実装の不具合と誤認しないこと。**
- ビルド警告 0 / 単体テスト 533 ケース・83,006 アサーション成功。

#### 検算スクリプト

7 箇所すべてを機械的に突き合わせる。**穴があれば `-` が出る。**

```sh
python3 - <<'PY'
import re, pathlib
r = pathlib.Path('.')
enum = [n for n, _ in re.findall(r'(S_[A-Z_0-9]+) = (\d+)', (r/'src/monster-race/race-ability-flags.h').read_text())]
tok  = set(re.findall(r'\{"(S_[A-Z_0-9]+)", MonsterAbilityType::', (r/'src/info-reader/race-info-tokens-table.cpp').read_text()))
lore = set(re.findall(r'MonsterAbilityType::(S_[A-Z_0-9]+)', (r/'src/lore/magic-types-setter.cpp').read_text()))
summ = set(re.findall(r'MonsterAbilityType::(S_[A-Z_0-9]+)', (r/'src/view/display-lore-magics.cpp').read_text()))
asg  = (r/'src/mspell/assign-monster-spell.cpp').read_text()
pl   = set(re.findall(r'MonsterAbilityType::(S_[A-Z_0-9]+): return.*MONSTER_TO_PLAYER', asg))
mo   = set(re.findall(r'MonsterAbilityType::(S_[A-Z_0-9]+): return.*MONSTER_TO_MONSTER', asg))
pw   = (r/'src/mspell/monster-power-table.cpp').read_text().splitlines()
full = set(re.findall(r'MonsterAbilityType::(S_\w+)', '\n'.join(pw[9:140])))
shrt = set(re.findall(r'MonsterAbilityType::(S_\w+)', '\n'.join(pw[144:272])))
bad = 0
for n in enum:
    cells = [n in tok, n in lore, n in summ, n in pl, n in mo, n in full, n in shrt]
    if not all(cells):
        bad += 1
        print(n, ''.join('o' if c else '-' for c in cells))
print('穴のある能力:', bad, '/', len(enum))
PY
```

- `monster-power-table.cpp` の行範囲 (`pw[9:140]` / `pw[144:272]`) は 2 つの表の
  境界なので、表が伸びたら更新すること。

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| トークン読込 | 5 トークンを含むデータでゲームが正常起動 (未知トークンは読込時エラーなので、起動自体が登録の検証) |
| 検算スクリプト | **穴のある能力 0 / 31**。本文 (`set_summon_types`) と要約 (`summon_magic_defs`) がとも 31 件・同順 |
| **A/B (4 能力の同時確認)** | 洞窟オーク (126) に 5 能力 / `1_IN_1` を一時付与し Lv40 化 (scratchpad のみ) → 掃討済みの鉄獄 40 階で「**魔法でゴーレムを召喚した！**」「**魔法で変質者を召喚した！**」「**魔法で類人猿を召喚した。**」「**魔法でホモを召喚した！**」が出て、エオグ・ゴーレム / 雲ゴーレム (`g`) / ちんちん亭催眠おじさん / 種付けおじさん / 迫真相撲部員 (`PERVERT`) / サスカッチ / イエティ / シコザル (`APE`) / 『NKTIDKSG』 / デビルひで / チンポバトル兄貴 (`HOMO_SEXUAL`) が湧く |
| **A/B (`S_PUYO` 単独)** | 同じ個体を `S_PUYO` のみに差し替え → 「**魔法でぷよを召喚した！**」が繰り返し出て、全感知で **おじゃまぷよ 14 / 岩ぷよ 3 / 青ぷよ 2 / 月ぷよ 2 / 黄ぷよ 1 / 星ぷよ 1 / 固ぷよ 1 = 7 種 24 体**。5 能力すべてが末端まで到達することを確認 |
| **`S_CAT` の思い出 (実害修正)** | 実データのスポイラーで 王妃『べルシエル』(2288) が `[召喚魔法] モンスター複数 **ネコ** デーモン` / 本文「モンスター複数召喚、**ネコ召喚**、デーモン一体召喚の呪文を唱えることがある(確率:1/1)。」 |
| 退行検知 | 全 2,364 種の `[召喚魔法]` 行 397 件に**空行が 1 つも無い**。本文に「召喚」があって要約行が無い 3 種 (815 / 842 / 1004) はいずれも flavor 文での誤検出で、召喚特技を持たない |
| ビルド | 警告 0 (`-Werror -Wall -Wextra`) |
| 単体テスト | 533 ケース / 83,006 アサーション すべて成功 |

- **検証上の注意 1**: スポイラー出力は**ウィザードコマンド**の `^A` → `"` → `5`。
  `"` を素で押すと**設定変更コマンド**が開くだけ (本書の旧記述は `^A` が抜けていた)。
  出力先は `$HOME/.angband/<変愚名>/mon-info.txt` (EUC-JP)。
- **検証上の注意 2**: `^A` → `"` の実行後は**制御ポートの接続が切れる**ので、
  同じボットセッションで続けて操作できない。スポイラーは最後に撃つこと。
- **検証上の注意 3**: 保有者 0 の能力は、A/B で一時付与した個体の**プールの
  レベル帯に届く詠唱者レベル**が必要。`S_PUYO` (プール最低 Lv25) は Lv7 の
  洞窟オークでは空振りするので、一時的に `level` を 40 へ上げて測った。

---

### 混沌の王族 (`CHOASIAN`) の付与 — `S_CHOASIANS` のプールを埋める

`MonsterKindType::CHOASIAN` (「混沌の王族」) は `AMBERITE` (「アンバーの王族」) と
対になる血統フラグで、enum・JSON トークン (`r_info_kind_flags`)・思い出表示・
知識画面の分類・死亡時の特殊挙動まで**配線は全て揃っていたのに、保有者が
データ上 0 体**だった。そのため `S_CHOASIANS` (混沌の王族召喚) は
**プールが空で、付与してもメッセージだけ出て 1 体も湧かない**状態だった。

#### 付与済み: 7 体

**判定基準はアライアンス `COCHAOS` (混沌の宮廷) に属する人型知性体**。
`AMBERITE` が「アンバーの王族 12 兄妹の血統」を表し、その従者 (ジュリアンの猟鷹 /
フィオナの影の怪物 / コーウィンの銃士 等 8 体) には付かないのと対称に、
**混沌の宮廷の主筋にのみ付ける**。

| id | 種族 | Lv | rarity | 備考 |
|---|---|---|---|---|
| 517 | 人間トランプ『ジャート』 | 34 | 5 | UNIQUE |
| 573 | 『ボレル公爵』 | 36 | 2 | UNIQUE |
| 598 | ログルスの達人『マンドール』 | 38 | 5 | UNIQUE |
| 642 | ブランドの情婦『ジャスラ』 | 40 | 3 | UNIQUE |
| 651 | 『ストリガルドワー』 | 41 | 3 | UNIQUE |
| 737 | 混沌の王族 | 60 | 3 | **非 UNIQUE** |
| 2365 | 混沌の末裔 | 25 | 2 | **非 UNIQUE**。下位種として新設 (後述) |

- **`alliance: "COCHAOS"` を持つのは実データで 7 体**で、付与しなかったのは
  **660 ブランドの息子『リナルド』 (Lv41 UNIQUE)** だけ。彼は現在 `AMBERITE` 持ちで、
  原作ではブランドの息子＝アンバーの血統でありながら混沌の宮廷に与する立場なので、
  **「血統 = `AMBERITE` / 所属 = `COCHAOS`」という既存データの切り分けをそのまま
  尊重して据え置いた**。両プールに入れたい場合は `AMBERITE` を残したまま
  `CHOASIAN` を併記すればよい (フラグは排他ではない)。
- **混沌を名に持つ非 COCHAOS のモンスターは対象外**。カオス・シェイプチェンジャー
  (203) / 混沌の獣人 (318) / 混沌の落とし子 (574) / 虹色の蝶人 (578) は獣・変化
  生物であって王族ではなく、混沌の覇者『はぶ』(770) / <ミ＝サクラ>の混沌の戦士
  (1443) は `COCHAOS` に属さない。プールを厚くしたい場合の候補ではあるが、
  本フラグは下記の死亡時挙動を伴うので安易に広げないこと。

#### 下位種の追加: 混沌の末裔 (2365, Lv25)

`S_CHOASIANS` のプールが Lv34 以上の 6 体 (うち 5 体が UNIQUE) しか無く、
**低レベル帯の詠唱者では空振りし、連打に耐える非 UNIQUE が 737 混沌の王族
(Lv60) 1 体だけ**だったので、混沌の王族の下位種として **混沌の末裔**
(`Scion of Chaos`) を monrace 2365 として末尾に新設した。

| Lv | id | 種族 | 速度 | HPダイス | AC | exp | rarity | 詠唱 | 種別 |
|---|---|---|---|---|---|---|---|---|---|
| 25 | **2365** | **混沌の末裔** | +5 | `20d10` | 40 | 250 | 2 | 1/6 | 非 UNIQUE |
| 33 | 498 | ログルス使い | +10 | `30d10` (FORCE_MAXHP) | 50 | 550 | 3 | 1/6 | 非 UNIQUE |
| 38 | 598 | ログルスの達人『マンドール』 | +10 | `88d11` (FORCE_MAXHP) | 90 | 1600 | 5 | 1/2 | UNIQUE |
| 60 | 737 | 混沌の王族 | +20 | `45d55` (FORCE_MAXHP) | 80 | 17500 | 3 | 1/2 | 非 UNIQUE |

- **血統の目印は 737 から引き継ぎ、Lv25 に過ぎるものは全て落とした**。

  | 引き継いだもの | 落としたもの |
  |---|---|
  | `p` / Violet / `HUMANOID` / `IRON` / `COCHAOS` / `CHOASIAN` / `EVIL` / `HUMAN` / `SMART` | `FORCE_MAXHP` / `INVISIBLE` / `SHAPECHANGER` / `HAS_LITE_2` |
  | `ATTR_MULTI` + `ATTR_ANY` (万色に揺らぐ姿) | `IM_ACID` / `IM_FIRE` / `IM_COLD` / `IM_ELEC` の 4 免疫 (`IM_POIS` のみ残す) |
  | `RES_CHAO` / `IM_POIS` / `OPEN_DOOR` / `BASH_DOOR` | `NO_CONF` / `NO_SLEEP` (状態異常が一切通らなくなる) |
  | 蹴り 2 連 + 毒の殴り (737 と同じ構成を縮小: `5d4` / `4d4` / `4d4` の 3 連) | `HIT/LOSE_ALL` の全能力値吸収打撃 |

- **呪文は到達レベルで選んだ**。実データの下限は `BA_CHAO` が Lv33 (ログルス使い) /
  `PSY_SPEAR` が Lv48 / `S_MONSTERS` が Lv25 なので、737 の主力 (`BA_CHAO` /
  `PSY_SPEAR` / 召喚 2 種 / `HEAL`) は Lv25 には早すぎる。代わりに
  **`BLINK` / `CONF` / `SCARE` / `MIND_BLAST`** (下限 Lv0〜12) の搦め手だけを
  与え、頻度も 737 の 1/2 ではなく ログルス使い と同じ **1/6** に落としてある。
  「ログルスの手綱をまだ握りきれぬ」という flavor がそのまま能力の説明になる。
- **`FRIENDS` は付けていない**。`rarity: 2` で単体で湧く個体なので、群れで出ると
  下記の死亡時挙動が重なって Lv25 帯の圧が跳ね上がる。
- **進化 (`next_mon`) は配線していない**。「末裔 → 王族」は自然な進化だが、
  `src/info-reader/race-reader.cpp` が読むのは `evolve.need_exp` / `evolve.to` で、
  **実データのどのモンスターも `evolve` キーを持たない** (トップレベルの `next_exp`
  443 件 / `next_mon` 449 件はどこからも読まれず、スキーマにも無い死にデータ)。
  ここだけ進化させると**ゲーム中で唯一機能する進化**になるため、既存データの慣例に
  合わせて `next_exp: 0` / `next_mon: 0` を書くだけに留めた。

**バランス上の注意 — `death_choasians` が Lv25 で発火する。** 前節のとおり
`CHOASIAN` は撃破時 2/3 で `2 + 1d3` 回の混沌効果 (装備への呪い / テレポート 100 /
`sanity_blast` / 1/3 で強制突然変異 / ランダム属性 `1d100` のボール) を撒くので、
**本体のステータスは Lv25 相応でも、撃破の後始末は Lv34 以上の個体と同格**になる。
中盤のキャラクタには永続的な被害 (突然変異・装備の呪い) が入りうる。重すぎる場合は

1. `death_choasians()` の `one_in_(3)` を下げる (全 `CHOASIAN` に効く)、
2. `chaos_effects` の回数を絞る (同上)、
3. **この個体から `CHOASIAN` を外す** (血統の表示と `S_CHOASIANS` のプール入りは
   失うが、ステータスは Lv25 相応のまま残る)

のいずれかで調整する。

- **ログルス使い (498, Lv33, `p` / Violet, 非 UNIQUE) には `CHOASIAN` も
  `alliance` も無い**。混沌の血統の中段に当たり `BA_CHAO` の実データ下限でもあるが、
  アライアンス `COCHAOS` を持たないため本節の判定基準 (COCHAOS に属する人型知性体) に
  掛からず据え置いた。梯子を揃えたい場合の第一候補。

**実測 (ヘッドレス)**

| 項目 | 結果 |
|---|---|
| データ読込 | 新 monrace を含むデータでゲームが正常起動 (未知トークンは読込時エラーなので、起動自体が検証になる) |
| ID の認識 | ウィザードの `n` のプロンプトが `MonsterID(1-2365)` と出る (末尾追加の確認) |
| 生成 | `^A n` → ID 2365 で `混沌の末裔` が生成される |
| 思い出 | 「彼は通常地下 25 階で出現し、やや素早く動いている。この混沌の宮廷に所属している邪悪なる**混沌の王族の**人間を倒すことは…」「彼は万色に輝いている。彼はあらゆる色で現れる。」。**この「混沌の王族の」は `monster-lore.cpp` への 1 ブロック追加で初めて出るようになった** (前節の既存の穴を参照) |
| **`death_choasians` の発火** | 召喚・撃破を 8 回繰り返して **7 回**「混沌の末裔は死の際に混沌の力を解き放った！」(期待値 2/3)。「突然変異した！」も観測 |
| セーブデータ | **バージョン更新は不要**。`load_lore()` は思い出の件数を `rd_u16b()` でファイルから読み、`loading_max_monrace_id` を超える分を `reset_max_number()` で初期化するため、**末尾への monrace 追加は後方互換** (新モンスターの思い出が空で始まるだけ)。**中間挿入は禁止** |

#### 付与で発火する既存の挙動 (4 つ)

`CHOASIAN` は表示用のタグではなく**実挙動を持つ**。付与した 7 体は以下を得る。

| 配線先 | 内容 |
|---|---|
| `MonsterDamageProcessor::death_choasians()` (`monster/monster-damage.cpp`) | **撃破時 2/3 の確率で「混沌の力を解き放った！」**。`2 + 1d3` 回、装備への呪い (`curse_equipment(50, 25)`) / テレポート 100 / `sanity_blast` / 1/3 で強制突然変異 / ランダム属性 1d100 ダメージのボールを無作為に発火 |
| `display-lore.cpp` | 思い出の種族説明に「**混沌の王族の**」(`TERM_L_RED`)。**ただし下記のとおり当初は表示されず、本件で配線した** |
| `knowledge-monsters.cpp` | 知識画面の「混沌の王族」分類に列挙される |
| `creature-entity.cpp` / `birth/monster-birth.cpp` | `player_birth_as_monster` での等価プレイヤー種族が `PlayerRaceType::CHOASIAN` (106、`race_info[]` にエントリあり) になる |

- **`death_choasians` は `death_amberites` (1/2 で血の呪い) と対になる**設計で、
  どちらも `MonsterDamageProcessor::mon_take_hit()` から無条件に呼ばれ、
  フラグの有無だけで分岐する。つまり**本付与は 6 体の撃破難度を上げる意図的な
  バランス変更**にあたる。重すぎる場合は `death_choasians()` の `one_in_(3)` を
  下げるか、`chaos_effects` の回数を絞る。
- **思い出の「混沌の王族の」は当初どの個体でも表示されなかった** (既存の穴)。
  `display-lore.cpp` は `lore_ptr->kind_flags.has(MonsterKindType::CHOASIAN)` を
  読むが、`lore/monster-lore.cpp` の `set_race_flags()` は `AMBERITE` を写すだけで
  **`CHOASIAN` を思い出スナップショットへ写していなかった**ため、表示側のコードが
  死んでいた。本書「思い出の表示漏れの修正と学習記録」節で述べた
  「`monster-lore.cpp` の個別コピーが約 70 種しか書かれておらず、
  `display-lore.cpp` が参照する約 140 種との差が表示されない」(`ROGUE` と同類) の
  取り残しで、`AMBERITE` の直後へ 1 ブロック足して解消した。**`MonsterKindType` の
  表示を足すときは表示側と `set_race_flags()` の両方を見ること** (switch ではなく
  独立した `if` の列挙なので、片方だけでもコンパイルは通る)。

#### `PM_ALLIANCE_LIMIT` によりプールを埋めても 1 体も湧かない (次節で修正)

データを付与しても `S_CHOASIANS` は依然 0 体しか召喚しない。原因は
`summon_specific()` (`monster-floor/monster-summon.cpp`) が

```cpp
const auto r_idx = get_mon_num(subject, 0, (dlev + lev) / 2 + 5, mode);
```

と呼び、**`get_mon_num()` の第 5 引数 `alliance_type` を渡していない**こと。
既定値は `AllianceType::NONE` なので、`monster-list.cpp` の

```cpp
if (any_bits(mode, PM_ALLIANCE_LIMIT)) {
    if (monrace.alliance_idx != alliance_type) {   // alliance_type は常に NONE
        continue;
    }
}
```

が「**アライアンスを持つモンスターを全て弾く**」判定として働く。
`alliance_type` を明示指定する `get_mon_num()` 呼出はコードベース全体に
**1 つも無い**ので、`PM_ALLIANCE_LIMIT` は**事実上「無所属限定」フラグ**だった。

- **`PM_ALLIANCE_LIMIT` はほぼ全ての召喚呪文が渡している** (`mspell-summon.cpp` の
  31 サイト)。それでも今まで露見しなかったのは、フェアリー (9/9 無所属) /
  ぷよ (12/12) / ネコ (27/27) のように**主要なプールが無所属で占められていた**ため。
- **血統プールだけが全滅していた**: `CHOASIAN` 6 体は 6/6 が `COCHAOS`、
  **`AMBERITE` 12 体も 12/12 がアライアンス持ち** (11 体が `AMBER`、
  リナルドのみ `COCHAOS`)。よって `S_AMBERITES` も**既存 5 詠唱者**
  (ドリードロード『ツエラクス』68 / 肉塊の帝王『クルズククルズップ』92 /
  いたずら者『ロキ』85 / アンバーの王『オベロン』99 /
  巨大サイバーワイアーム天使悪魔リッチ 99) で**一切召喚できていなかった**。

**実測 (A/B、決定的)**: 洞窟オーク (126) を Lv60 にし `skill` を
`S_PUYO` + `S_CHOASIANS` / `1_IN_1` の 2 つだけにして (scratchpad のみ)、
鉄獄 60 階の開けた部屋で掃討 → 召喚 → 起床させ 100 手番観測した。

| 能力 | メッセージ | 実際に湧いた数 |
|---|---|---|
| `S_PUYO` (無所属プール 12/12) | 「洞窟オークが魔法でぷよを召喚した！」 | **26 体** (おじゃまぷよ 16 / 赤 2 / 王冠 2 / 彗星 2 / 青 1 / 黄 1 / 固 1 / 月 1) |
| `S_CHOASIANS` (`COCHAOS` プール 6/6) | 「洞窟オークが混沌の王族を召喚した！」×3 | **0 体** |

**同一個体・同一フロア・同一の `summon_possible` 状態で片方だけが湧かない**ので、
プールの中身でもレベル帯でも地形でもなく**アライアンス判定が原因**と確定できる。

- **検証上の注意**: ウィザードの `n` で召喚した個体は `PM_ALLOW_SLEEP` で
  眠っており、**眠っている間は呪文を唱えない**。隣接して 1 回殴って起こすこと。
  開けた場所を引く必要がある点など、測定手順のその他の罠は次節の
  「実測 (ヘッドレス、修正前後の A/B)」にまとめてある。

#### 修正: 血統プールの召喚から `PM_ALLIANCE_LIMIT` を外す

`S_AMBERITES` / `S_CHOASIANS` の `summon_specific()` 呼出から
`PM_ALLIANCE_LIMIT` を落とした (`mspell/mspell-summon.cpp` の 2 行)。

```cpp
// 血統で定義されたプールなので PM_ALLIANCE_LIMIT は渡さない。
// AMBERITE 全 12 体がアライアンス持ちで、同フラグは実質「無所属限定」として
// 働くため (get_mon_num() の alliance_type が常に NONE)、渡すと 1 体も召喚できない
count += summon_specific(creature, y, x, rlev, SUMMON_AMBERITES, (PM_ALLOW_GROUP | PM_ALLOW_UNIQUE), m_idx) ? 1 : 0;
```

- **この 2 つのプールは血統 (`AMBERITE` / `CHOASIAN` フラグ) で定義されており、
  血統がそのまま所属を含意する**ので、アライアンス判定は本来冗長。実装の意図
  (「自分の一族を呼ぶ」) を満たすにはフラグを外すのが最小の修正になる。
- **`summon_specific()` 側 (全召喚呪文に効く根本修正) には手を付けていない。**
  `get_mon_num()` に召喚者のアライアンスを渡すと `PM_ALLIANCE_LIMIT` は名前どおりの
  意味になるが、**31 の召喚呪文すべてに波及する**。アライアンス持ち 339 種が
  同一アライアンスの詠唱者からのみ呼べるようになる一方、無所属の詠唱者 (大多数) は
  その 339 種を全て失うため、影響が極めて広い。やるなら専用のバランス検討が要る。
- **他の 29 サイトの `PM_ALLIANCE_LIMIT` は従来どおり**。実質「無所属限定」として
  働き続けるが、主要なプール (フェアリー / ぷよ / ネコ 等) は無所属で占められて
  いるため挙動は変わらない。
- **元に戻すには当該 2 行に `PM_ALLIANCE_LIMIT` を書き戻すだけ。**

**これは意図的なバランス変更 (強化)**。影響は 2 呪文に限られる。

| 呪文 | 変化 |
|---|---|
| `S_AMBERITES` | **既存 5 詠唱者で初めて機能するようになる**。ドリードロード『ツエラクス』(68, 1/3) / 肉塊の帝王『クルズククルズップ』(92, 1/1) / いたずら者『ロキ』(85, 1/3) / アンバーの王『オベロン』(99, 1/2) / 巨大サイバーワイアーム天使悪魔リッチ (99, 1/3)。詠唱頻度は不変なので「撃つ回数」は変わらず、**今まで空振りしていた枠が当たるようになる** |
| `S_CHOASIANS` | プール 7 体が呼べるようになる。**この修正の時点では詠唱者が実データに 1 体も居なかった**ため実ゲームの挙動は不変だったが、後述の詠唱者付与 (862 / 737) で実際に発火するようになった |

- `S_AMBERITES` のプールは **12 体すべて Lv41〜99 の UNIQUE**。UNIQUE は 1 体 1 回
  しか呼べず、既に倒されていれば呼べないので、連打しても数回で枯れる有界な強化。
  絞りたい場合は当該行に `PM_ALLIANCE_LIMIT` を戻すか、`PM_ALLOW_UNIQUE` を外す。

#### 実測 (ヘッドレス、修正前後の A/B)

修正前後で**完全に同じ手順**を踏んだ (洞窟オーク 126 を Lv60 /
`skill` を `S_PUYO` + `S_CHOASIANS` / `1_IN_1` の 2 つだけに一時変更 (scratchpad のみ)
→ 鉄獄 60 階へワープ → 掃討 → 全照明 → 召喚 → 隣接個体を殴って起床 → 手番を進める)。

| | 修正前 | 修正後 |
|---|---|---|
| `S_PUYO` の召喚 (対照、無所属プール 12/12) | **26 体** (おじゃまぷよ 16 / 赤 2 / 王冠 2 / 彗星 2 / 青 1 / 黄 1 / 固 1 / 月 1) | — |
| `S_CHOASIANS` の召喚 (`COCHAOS` プール 6/6) | メッセージのみ 3 回 / **0 体** | **『ボレル公爵』(573) + 人間トランプ『ジャート』(517) が出現** |

修正後のメッセージ:

```
洞窟オークが混沌の王族を召喚した！
洞窟オークが召喚した『ボレル公爵』に殴られた。
洞窟オークが召喚した『ボレル公爵』はツヴァイハンダーで攻撃してきた。
```

**「洞窟オークが召喚した」の接頭辞が付く**ので、フロア生成で湧いた個体ではなく
`S_CHOASIANS` の産物であることが確定する。出現した 2 体はいずれも本件で
`CHOASIAN` を付与した個体。

| その他 | 結果 |
|---|---|
| ビルド | 警告 0 (`-Werror -Wall -Wextra`) |
| 単体テスト | 533 ケース / 83,006 アサーション すべて成功 |

- **検証上の注意 1 (最重要、実際に何度も踏んだ)**: `summon_possible()`
  (`mspell-checker.cpp`) は**プレイヤーの周囲半径 2 に空きグリッドがあること**を
  要求し、無ければ `mspell-attack.cpp` が `RF_ABILITY_SUMMON_MASK` を丸ごと
  `reset()` する。**開けた場所でないとどの召喚呪文も一度も唱えない**。
  画面の `@` の周囲 5×5 に床 (`.`) が**20 マス以上**あるフロアを引くまで
  ワープを繰り返すこと。実測では**開放度 15 や 19 では対照の `S_PUYO` すら
  撃たず**、24 で初めて両方撃った (25 回振り直して 11 回目でヒット)。
  「召喚されない」を実装の不具合と誤認しないこと。
- **検証上の注意 2**: 床の判定には**全照明 (ウィザードの `u`) が必要**。
  照らさないと周囲が未知のままで `.` が描かれず、開放度が常に 0 になる。
- **検証上の注意 3 (実際に踏んだ)**: ヘッドレスの観測ループは `b.screen()` が重く、
  全照明した 132×132 のフロアに召喚された個体が増えると 1 手番あたり数秒かかる。
  `-more-` 送りのために毎手番 `screen()` を呼ぶ作りにすると **30 分走っても
  1 ラウンドも終わらない**。**観測ループでは `screen()` を使わず、手番を進め切った
  後に `state` の `visible_monsters` と `messages` を 1 回だけ読む**こと
  (召喚されたかどうかの判定には種族 ID があれば足りる)。
- **検証上の注意 4 (実際に踏んだ)**: 出力を `| tail -30` へ通すと**パイプ終端まで
  バッファされて途中経過が一切見えない**。長時間走る観測は
  `python3 -u script.py > log 2>&1` でファイルへ直接書くこと。
- **検証上の注意 5 (実際に踏んだ)**: 洞窟オーク (126) には `skill` キーが**無い**。
  テスト用に JSON へ挿入する際、挿入位置を「次の `"id":` 行の直前」にすると
  **次のモンスター (127 森蜘蛛) のオブジェクトに入ってしまう**。対象を閉じる
  `    },` の直前に入れること。最初の測定はこれで丸ごと無効だった。

#### 詠唱者の付与: 混沌のサーペントと混沌の王族 (2 体)

プールと召喚経路が通った後も**`skill.list` に `S_CHOASIANS` を持つ monrace が
実データに 1 体も無く**、通常プレイでは一度も発火しなかった。メンテナの指定により
**混沌の宮廷の主とその実働部隊の 2 体**へ付与して解消した。

| id | 種族 | Lv | 詠唱頻度 | 能力数 | 位置づけ |
|---|---|---|---|---|---|
| 862 | 『混沌のサーペント』 | 100 | 1/3 | 15 → **16** | **混沌の宮廷の主**。`S_AMBERITES` を持つアンバーの王『オベロン』(860) と対になる最終ボス |
| 737 | 混沌の王族 | 60 | 1/2 | 6 → **7** | 非 UNIQUE の実働部隊。既に `S_MONSTERS` / `S_DEMON` を持つ |

- **オベロンとの対称性が付与の根拠**。`S_AMBERITES` の詠唱者 5 体にはアンバーの王
  オベロン自身が含まれており、「一族の長が自分の血統を呼ぶ」構図が既にある。
  本付与で混沌側にも同じ構図が揃った。
- **`skill.probability` は両者とも変更していない**ので「撃つ回数」は不変。変わるのは
  **撃つ中身の幅**だけ (realm_abilities の付与と同じ構図)。
- 列挙順は機能に影響しない (`ability_flags` はフラグ群) ので、**他の召喚特技の隣**に
  置いて可読性を優先した。オベロンも `S_AMBERITES` を列の末尾寄りに置いている。

**プールの重み (実データ)**。1 回の詠唱で `S_NUM_4` = **4 回**召喚を試みる。

| id | 種族 | Lv | rarity | 重み | 選ばれる確率 | 種別 |
|---|---|---|---|---|---|---|
| 573 | 『ボレル公爵』 | 36 | 2 | 50 | 20.9% | UNIQUE |
| 2365 | 混沌の末裔 | 25 | 2 | 50 | 20.9% | 非 UNIQUE |
| 642 | ブランドの情婦『ジャスラ』 | 40 | 3 | 33 | 13.8% | UNIQUE |
| 651 | 『ストリガルドワー』 | 41 | 3 | 33 | 13.8% | UNIQUE |
| 737 | 混沌の王族 | 60 | 3 | 33 | 13.8% | 非 UNIQUE |
| 517 | 人間トランプ『ジャート』 | 34 | 5 | 20 | 8.4% | UNIQUE |
| 598 | ログルスの達人『マンドール』 | 38 | 5 | 20 | 8.4% | UNIQUE |

- 召喚レベルの上限は `(dlev + lev) / 2 + 5` なので、**737 が深度 60 で唱えれば
  65**、862 が深度 100 で唱えれば 105。どちらもプール全 7 体が候補に入る。
- **UNIQUE 5 体は 1 体ずつしか湧かず、討伐済みなら湧かない**ので、連打で出続けるのは
  非 UNIQUE の 737 / 2365 (合計 34.7%) だけ。期待値は 1 詠唱あたり約 1.4 体。

**バランス上の注意 1 — 737 は自分自身を召喚できる (自己複製)。**
`summon_specific()` の経路に**同種族を除く判定は無い**ため、混沌の王族は 13.8% で
混沌の王族を呼ぶ。1/2 の頻度 × 4 回試行なので、放置すると増え続ける。

- **`mob_num: 130` は上限として効かない。** `MonraceDefinition::can_generate()` は
  `kind_flags.has_not(UNIQUE) && population_flags.has_not(NAZGUL)` を**第 1 項で
  無条件に true にする**ため、非 UNIQUE の 737 では `cur_num < mob_num` の判定に
  到達しない。**同時存在数に制限は無く**、歯止めはモンスターリストの容量と
  `mon_scatter()` が空きマスを見つけられるかだけになる。

- **これは既存の `S_KIN` (同族召喚) と同じ構図**で、非 UNIQUE で `S_KIN` を持つ種族は
  実データに **18 種**ある (アーチリッチ Lv64 / パワー・ワイアーム Lv90 /
  サーペント・ゾンビ Lv127 等)。よって前例の無い挙動ではないが、
  **737 は従来「増えないモンスター」だったので明確なバランス変更**にあたる。
- 絞りたい場合は 737 の `skill.list` から `S_CHOASIANS` を外す (862 だけに残す) か、
  `skill.probability` を下げること。

**バランス上の注意 2 — 862 では弱化しうる。** 混沌のサーペントの既存 15 能力は
`BR_CHAO` / `BR_MANA` / `BR_NUKE` / `BR_DISI` / `HAND_DOOM` 等の高威力ブレスが主で、
召喚に手番を使うぶん**瞬間火力は下がる**。代わりに取り巻きによる消耗戦が増えるので、
強化とも弱化とも言い切れない (アンナタールが `CAUSE_1` を覚えたのと同じ構図、
本書「高位ユニークへの職業指定」参照)。

- **`death_choasians` が重なる点には注意**。召喚された混沌の王族を倒すたびに
  2/3 で混沌効果 (装備への呪い / テレポート 100 / `sanity_blast` / 1/3 で強制突然変異
  / ランダム属性 `1d100` のボール) が撒かれるため、**862 戦の消耗が目に見えて増える**。
  重すぎる場合は前節の 3 つの調整項目 (`one_in_(3)` / `chaos_effects` の回数 /
  当該個体の `CHOASIAN`) で絞る。

- プールをさらに厚くしたい場合は非 UNIQUE の混沌勢
  (1443 <ミ＝サクラ>の混沌の戦士 Lv34 / 574 混沌の落とし子 Lv36 / 578 虹色の蝶人
  Lv37 等) に `CHOASIAN` を足す選択肢もあるが、**`death_choasians` が付く**ので
  安易に広げないこと (前節「付与で発火する既存の挙動」参照)。
- プール最低レベルは **下位種の追加で 34 → 25 に下がった**。それでも**実効レベルが
  25 に届かない詠唱者は空振りする** (`S_PUYO` の Lv25 と同じ罠)。さらに低い帯でも
  使わせたいなら、より低レベルの混沌勢をプールへ入れる必要がある。

**実測 (ヘッドレス)**

| 項目 | 結果 |
|---|---|
| データ読込 | 2 体の `skill.list` に `S_CHOASIANS` を含むデータでゲームが正常起動 (未知トークンは読込時エラーなので、起動自体が検証になる) |
| 思い出 (スポイラー `mon-info.txt` 全 2,365 種) | 「**混沌の王族召喚**」は**ちょうど 2 行**で、737 と 862 のみ。737「彼は的確に魔法を使うことができ、純ログルス(120+10d10)、光の剣(100+d90)、精神攻撃(7d7)、治癒、モンスター複数召喚、デーモン一体召喚、**混沌の王族召喚**の呪文を唱えることがある(確率:1/2)。」/ 862「…サイバーデーモン召喚、**混沌の王族召喚**、ユニーク・モンスター召喚の呪文を唱えることがある(確率:1/3)。」 |
| **A/B (737 の詠唱、決定的)** | 737 の `skill.list` を `S_CHOASIANS` のみ / `1_IN_1` に、`blows` を全て `1d1` に一時変更 (scratchpad の `lib` のみ) し、掃討済みの鉄獄 60 階 (プレイヤー周囲 5×5 の床 21 マス) で召喚・殴って起床 → 「**混沌の王族が混沌の王族を召喚した！**」が出て、以降フロアに現れた monrace は **プール全 7 体 (517 ジャート / 573 ボレル公爵 / 598 マンドール / 642 ジャスラ / 651 ストリガルドワー / 737 混沌の王族 / 2365 混沌の末裔) だけ**。**自己複製 (737 → 737) も実測で確認** |
| 非 CHOASIAN が混ざらないこと | 上記 A/B で CHOASIAN 以外に現れたのは 635 九首ヒドラ 1 種のみで、メッセージは「**ブランドの情婦『ジャスラ』が召喚した**九首ヒドラ」= 召喚された ジャスラ 自身の呪文由来。737 の召喚 (「混沌の王族が召喚した〜」) は全て CHOASIAN |
| 単体テスト | 533 ケース / 83,006 アサーション すべて成功 |

- **検証上の注意 1**: 737 は **`INVISIBLE`** なので、召喚しても `visible_monsters`
  に出ず画面にも描かれない。**`^A d` (全感知) を撃つまで「湧いていない」と誤認する**。
- **検証上の注意 2**: 737 は **`SHAPECHANGER`** なので、召喚された個体の表示名は
  毎ターン無作為に変わる (「混沌の王族が召喚した**ヨヨ姫**」「**大型のポジコロ兄貴**が
  混沌の王族を召喚した！」等)。**表示名で「CHOASIAN 以外が湧いた」と判定してはいけない**。
  判定は `state` の `race_id` で行うこと。
- **検証上の注意 3**: 実データのまま観測しようとすると `MIND_BLAST` で**幻覚状態**になり、
  `visible_monsters` の `race_id` / `name` が `null` に落ちて集計できない。毎ターン
  `^A a` (全快) で解除するか、上記のように `skill.list` を絞る A/B にすること。
- **検証上の注意 4 (実際に踏んだ)**: `-more-` 送りに **Enter を使ってはいけない**。
  プロンプトが無い状態の Enter は**コマンドメニューを開く**ため、以降のキーがメニューに
  食われて `^A j` 等が一切効かなくなる。`-more-` 送りは **ESC** で行うこと
  (ただし能力値選択プロンプトは ESC では抜けられず再提示されるので、そこだけ Enter)。
- **検証上の注意 5 (実際に踏んだ)**: ESC を連打している間にも**溜まっていた手番が
  解決してプレイヤーが死ぬ**。**死亡するとセーブファイルが「断末魔の叫び」状態で
  書き出され再利用できない**ので、検証用セーブは別名で退避しておくこと。
- **検証上の注意 6**: 862 は `FORCE_DEPTH` + Lv100 なので**地下 100 階より浅い階では
  ウィザードの `n` でも湧かない**。詠唱経路は 737 と完全に同一 (`spell_RF6_S_CHOASIANS`)
  なので、本件の実測は 737 側で行った。

---

### 思い出の表示漏れの修正と学習記録 (時代フラグ / 見た目フラグ / 観察で判るフラグ)

思い出 (`lore_type`) の各フラグ群について「表示側が参照しているのに、`lore_ptr` へ
値が入る経路が無い」箇所を機械的に洗い出し、**どのモードでも表示されなかった 2 群と、
調査 (probe) か cheat でしか表示されなかった 9 フラグ**を表示されるようにした。
さらにこれらを**観察で段階的に判明する (学習記録を持つ)** 形へ移行した
(セーブデータ v64)。

#### `lore_ptr` へ値が入る 4 つの経路

| 経路 | 対象 | 条件 |
|---|---|---|
| `lore_type` のコンストラクタ (`lore-util.cpp`) | ability / aura / behavior / drop / resistance / feature / special / misc / **era / visual** を `monrace->X & monrace->r_X` で写す。**brightness のみ `r_` 相当が無く無条件コピー** | 常時 |
| `set_flags_for_full_knowledge()` (`lore-calculator.cpp`) | 上記 10 群を `monrace->X` で**丸ごと上書き** | `know_everything` (スポイラー / `cheat_know` / 研究・デバッグモード) |
| `set_flags1()` / `set_race_flags()` (`monster-lore.cpp`) | kind_flags と misc の一部 (QUESTOR / HAS_FRIENDS / ESCORT / MORE_ESCORT / FORCE_MAXHP / FORCE_DEPTH / STALKER) | `set_flags1` は常時、`set_race_flags` は `r_tkills \|\| know_everything` |
| **各 gameplay 経路の学習サイト** (`monrace.r_*_flags.set(...)`) | 下表「学習サイト」の 5 種。記録すれば 1 番目の経路のマスクを通って表示される | 観察できたとき |

**この 4 経路のどれにも載らないフラグは、表示コードがあっても絶対に表示されない。**
思い出の表示を足すときは必ずどれかに載せること。

#### 本件で直した漏れ

| 群 | 修正前の状態 | 実データ |
|---|---|---|
| `era_flags` (時代/文明ランク) | **`lore_ptr->era_flags` への書込が全ツリーに 0 件**。`display_monster_alignment()` の 7 行がスポイラー・cheat を含めどのモードでも表示されなかった | 1 体 (戊辰戦争兵器『サイクロップス先輩』1427, `INFORMATION_AGE`) |
| `visual_flags` (見た目) | 書込 0・参照 0 の**完全な死にメンバ**。思い出の表示行自体が存在しなかった | 6 種で計 178 体 |
| misc 8 種 + behavior 1 種 | `r_misc_flags` / `r_behavior_flags` への**観察由来の学習サイトが無い**ため、`probe_lore()` (調査) か `know_everything` でしか出なかった | `REGENERATE` 198 / `RIDING` 218 / `MASOCHIST` 4 / `BREAK_DOWN` 1 / `GUARDIAN` 実行時付与 15 / `DIURNAL` `NOCTURNAL` `SADIST` `TIMID` は 0 |

#### 学習記録 (セーブデータ v64)

**当初は「一度でも倒したか」(`r_tkills`) で一括開示する `set_unobservable_flags()`
を置いていたが、他のフラグ群と同じ「観察して判ったものだけ記録する」形へ移行した**
(同関数は削除済み)。記録先は他の群と同じ `monrace.r_*_flags` で、表示は
`lore_type` ctor の `monrace->X & monrace->r_X` マスクを通る。

- **`r_visual_flags` を新設**した (`MonraceDefinition`)。これがセーブデータ
  バージョンを上げた理由で、`wr_lore()` のフラグ群の末尾へ追記し、`rd_lore()` は
  `older_than(64)` なら未学習 (空) で読む。
- **`r_era_flags` は v33 から保存済だったが学習サイトが無く常に空だった**。
  本バージョンから実際に埋まるので**値の意味が変わる**が、フォーマットは
  v33 以降と同一 (旧セーブは空から学習し直す)。
- `probe_lore()` (調査) と `set_flags_for_full_knowledge()` (スポイラー /
  `cheat_know`) にも era / visual を追加したので、**従来どおり一括開示もできる**。
- `r_kind_flags` は依然として表示に使わない (`monster-lore-snapshot.cpp:12` が
  明記)。本件の対象外。

**学習サイト** (5 種):

| 学習するもの | サイト | 条件 |
|---|---|---|
| era 全フラグ / visual 全フラグ / misc の `DIURNAL` `NOCTURNAL` `GUARDIAN` `RIDING` | `MonraceDefinition::learn_lore_by_sight()` を `decide_sight_invisible_monster()` (`monster-update.cpp`) から呼ぶ | **`INVISIBLE` / `COLD_BLOOD` の学習と同じガード**(視線あり / 非盲目 / 感知済み / 本来の姿 / 非幻覚)。姿を見るだけで判るものに限る |
| misc の `REGENERATE` | `regenerate_monsters()` (`hp-mp-regenerator.cpp`) の `old_hp != monster.hp` 分岐 | 傷が実際に塞がり、かつ `is_original_ap_and_seen()` |
| misc の `MASOCHIST` | `MonsterDamageProcessor::process_masochist_reaction()` | 「苦痛に悦んでいる！」が出る反応が発火し、かつ `is_original_ap_and_seen()` |
| misc の `SADIST` | `MonsterDamageProcessor::process_sadist_reaction()` | 「他者の苦痛に興奮している！」が出る反応が発火し、かつ `is_original_ap_and_seen()` |
| misc の `BREAK_DOWN` | `process_monsters()` の主を失って消える分岐 (`monster-processor.cpp`) | 消滅時に `is_original_ap_and_seen()` |
| behavior の `TIMID` | `mon_will_run()` (`monster-sweep-grid.cpp`) の `TIMID` 即 return | 逃走判定で真を返すとき、かつ `is_original_ap_and_seen()` |

- **`learn_lore_by_sight()` に置くのは「姿を見れば判る」ものだけ**。挙動で判るもの
  (再生・マゾヒスト・サディスト・主を失う・臆病) はそれぞれの発火点で学習する。
  新しいフラグを足すときもこの線引きで振り分けること。
- **撃破は条件にしない**ので、`DIURNAL` / `RIDING` 等は従来 (撃破後) より**早く**
  判明する。逆に `REGENERATE` / `MASOCHIST` / `SADIST` / `BREAK_DOWN` / `TIMID` は
  **その挙動を目にするまで判らない**ので従来より遅い (これが学習記録の狙い)。
- `DIURNAL` / `NOCTURNAL` は生成時にしか参照されない (`monster-list.cpp`) ため
  挙動から判る機会が無く、`GUARDIAN` は実行時にダンジョン定義側が立てるフラグ
  (`dungeon-definition.cpp`) なので、どちらも視認による学習にしてある。

#### 時代フラグの表示

名称は `src/monster-race/monster-era-type-name.cpp` の
`get_monster_era_type_name()` を**単一の表**として使う。本件まで同ファイルは
`src/Makefile.am` に登録されておらず `SConstruct` の孤立ソース除外リストに入って
いた (= autotools / Godot でビルドされていなかった。MSVC だけは登録済み) ため、
**ビルド登録と `_()` による多言語化を併せて行った**。

- 表示色は `display-lore.cpp` の `ERA_COLORS` (時代→色の対応表) が持ち、
  思い出本文 (`display_monster_alignment`) と要約タグ (`display_monster_kind_tags`)
  で共用する。名称を view 側に二重定義しないための分離。
- 本文は「この**情報化時代級の**野獣先輩を倒すことは…」の形で種族説明へ挿入され、
  要約タグ (`show_lore_summary` 有効時) は文明水準 `[情報化時代文明]` の直後に
  `[情報化時代級]` として出る。
- **`get_monster_era_type_tag()` は未使用のまま**残してある (トークン名を返す関数。
  スポイラーへ `Era:` を足す等の用途で使える)。

#### 見た目フラグの表示

`display_monster_constitutions()` (`display-lore-status.cpp`) の光源・暗黒の直後に
6 行を追加した。**「透明で目に見えない」(`INVISIBLE`) とは別概念**で、見えてはいるが
姿・色が定まらない状態を述べる。

| フラグ (トークン) | 表示 | 体数 |
|---|---|---|
| `CLEAR` (`CHAR_CLEAR`) | 「〜の姿は背景に溶け込んでいる。」 | 16 |
| `CLEAR_COLOR` (`ATTR_CLEAR`) | 「〜は周囲の色に紛れている。」 | 27 |
| `MULTI_COLOR` (`ATTR_MULTI`) | 「〜は万色に輝いている。」 | 82 |
| `RANDOM_COLOR` (`ATTR_SEMIRAND`) | 「〜の色は個体ごとに異なる。」 | 2 |
| `ANY_COLOR` (`ATTR_ANY`) | 「〜はあらゆる色で現れる。」 | 43 |
| `SHAPECHANGER` | 「〜の姿は定まらない。」 | 8 |

#### 検算の手順 (再発防止)

表示側と投入側の差集合を取れば漏れが機械的に出る。

```sh
# 表示側が参照する kind_flags と、思い出へ写される kind_flags の差
comm -13 \
  <(grep -o 'MonsterKindType::[A-Z_]*' src/lore/monster-lore.cpp | sed 's/.*:://' | sort -u) \
  <(grep -o 'kind_flags.has(MonsterKindType::[A-Z_]*' src/view/display-lore.cpp | sed 's/.*:://' | sort -u)
```

- **変数/マスク経由の学習サイトを見落とさないこと**。`ability` は
  `r_ability_flags.set(msa_ptr->thrown_spell)`、`resistance` は
  `apply_monster_element_resist_native()` の `r_resistance_flags.set(resist_flag)` で
  学習するため、literal の grep では「未学習」に見える (実際は全種学習可)。
- **`kind_flags` の表示漏れ (約 76 種) は別セッションで対応済み**。
  `monster-lore.cpp` のフラグごとの個別コピーが約 70 種しか書かれておらず、
  `display-lore.cpp` が参照する約 140 種との差が表示されなかったもの。
- 併せて `src/lore/lore-store.cpp` が**ヘッダを持たず呼出元も 0 の死にファイル**
  であることを確認した (`probe_lore()` の古い複製で、しかも aura を写さない差異を
  抱えている)。既に `SConstruct` の除外リストに入っており未ビルドなので放置してある。

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| スポイラー (`know_everything`) | 見た目 6 種の出現件数が**実データの保有数と完全一致** (16 / 27 / 82 / 2 / 43 / 8)。時代も 1 件 |
| **時代 (通常プレイ・cheat なし)** | サイクロップス先輩 (1427) を撃破後、知識画面の思い出が「彼は通常地下 47 階で出現し…**この情報化時代級の**野獣先輩を倒すことは…」 |
| 要約タグ | `show_lore_summary` を有効にすると `[ユニーク][男性]`**`[情報化時代級]`** |
| **見た目・RIDING の A/B (決定的)** | カオス・ドレイク (501, `ATTR_MULTI` + `ATTR_ANY` + `RIDING`) を召喚 → **撃破前**は「それは空を飛ぶことができる。それの攻撃については何も知らない。」のみ。**撃破後**は「…**それは万色に輝いている。それはあらゆる色で現れる。それに乗ることができる。**…」 |
| REGENERATE (一括開示時代) | 同じ経路でサイクロップス先輩に「**彼は素早く体力を回復する。**」 |
| ビルド | 警告 0 (`-Werror -Wall -Wextra`)。新規に `monster-era-type-name.o` が生成される |
| 単体テスト | 533 ケース / 83,004 アサーション すべて成功 |

**学習記録 (v64) の実測**:

| 項目 | 結果 |
|---|---|
| 後方互換 | v62 のセーブが新バイナリでそのまま読める (`r_visual_flags` は空から始まる) |
| **視認による学習 (決定的)** | サイクロップス先輩 (1427) は**同一セッション内で**、召喚して視認する前は時代の行が出ず、視認後に「**情報化時代級**」が出る |
| **一括開示が消えたこと (決定的)** | バンパイア・バット (391) を**撃破して「少なくとも1体は殺している」状態にし、かつ視認済**でも「素早く体力を回復する」は**出ない**。旧 `set_unobservable_flags()` なら `r_tkills > 0` で即出ていた |
| **挙動による学習 (決定的)** | 同じバットを 25 ダメージで `lightly_wounded` にし、約 40 手番視認し続けて `unhurt` へ戻るのを見ると「**素早く体力を回復する**」が出る |
| 視認による学習 (見た目・騎乗) | カオス・ドレイクの思い出に「それは**万色に輝いている**。それは**あらゆる色で現れる**。それに**乗ることができる**。」。`r_visual_flags` は v62 セーブでは空、`RIDING` は本コミット以前に学習サイトが存在しないため、**この 3 行は新しい学習経路からしか出ない** |
| **セーブ往復 (v64)** | セーブ → プロセス再起動 → ロード後も バットの再生 / ドレイクの万色・騎乗がいずれも残る |
| 単体テスト | 533 ケース / **83,006** アサーション すべて成功 (スナップショットの 2 群を追加) |

- **検証上の注意**: 本セーブのキャラクタは ものまね師 なので **`x` は look ではなく
  ものまねの呪文選択**になる。look は `l`、ターゲット送りは `+`、思い出は `r`。
- **検証上の注意 2**: ユニークは一度倒すと再召喚できないため、撃破後の思い出は
  `~` → `5` (既知のモンスター) → `6` で右ペインへ移り `2` で送って `r`、という
  知識画面の経路で見る。
- **検証上の注意 3 (任意の種族の思い出を読む最短経路)**: **`/` → `Enter`
  (= `KTRL('M')` の名前検索) → 英名の一部 → `y` → `r`**。`do_cmd_query_symbol()`
  は `cheat_know` が無い限り**既知の種族しか検索に出さない**ので、未知の種族は
  「名前:…にマッチ」と出た直後にコマンド入力へ戻る (これを「表示されない」と
  誤認しやすい)。`y` の後に `r` を押すまで思い出は出ない。
- **検証上の注意 4 (実際に踏んだ)**: 思い出の本文は**画面幅で折り返され行末が空白で
  埋まる**ため、画面行を連結して `in` で判定すると「それに乗ることが／できる。」の
  ように**フレーズが分断されて一致しない**。照合前に空白を全て落とすこと。
- **検証上の注意 5 (実際に踏んだ)**: **ロード直後の最初の更新で、保存フロアに
  居合わせたモンスターは即座に視認され学習される**。視認前の状態を測りたい種族が
  セーブされたフロアに居ないことを先に確かめること (前回検証で召喚した
  カオス・ドレイクがフロアに残っており、「視認前」が取れなかった)。
- **検証上の注意 6**: ウィザードの `Y` (指定ダメージ・半径0のボール) は
  Damage → EffectID → 方向 の 3 段で、`*` のターゲット巡回は**アイテムのある
  グリッドも巡る**ため目的のモンスターに届かないことがある。対象が隣接するなら
  方向キー (テンキー配置) で撃つのが確実。EffectID 11 = `ARROW` が副作用なく使える。

### モンスターの死亡時詠唱 (`death_spells`) — Issue #6768

`MonraceDefinition` に `std::vector<MonraceDeathSpell> death_spells`
(`src/system/monrace/monrace-definition.h`) を持ち、JSON
`lib/edit/MonraceDefinitions.jsonc` で**死に際に一定確率で放つ特技**を指定できる。
Issue が挙げる「召喚や叫ぶを行うモンスター」の器にあたる。

```jsonc
"death_spells": [
  { "ability": "SHRIEK", "probability": 100 },
],
```

| キー | 意味 |
|---|---|
| `ability` | 放つ特技。トークンは **`skill.list` と同じ `r_info_ability_flags`** (`MonsterAbilityType` の enum 名) |
| `probability` | 発動確率 [%]。範囲 1〜100 |

- **各エントリはリスト順に独立して抽選される** (`artifacts` と同じ扱い)。2 つ書けば
  両方発動しうる。「どれか 1 つ」にしたい場合は `drop_kind` の `exclusive_group`
  相当の仕組みが必要なので、現状は確率の積み上げで表現すること。
- 未指定・空なら何も唱えない。**実データの付与は絶叫おばけキノコ (40) の 1 体のみ**
  なので、他 2,300 種の挙動は完全に不変。
- 実装は `src/mspell/mspell-dying.{h,cpp}` の `cast_dying_spells()`。発火は
  `monster_death()` の `enrage_monsters_by_broken_pot()` の直後で、
  **`on_dead_explosion()` より前**。この時点でモンスターの実体はまだ有効で自身の
  グリッドに居るため、既存 mspell 経路 (ターゲットも射線判定も本人の位置基準) を
  そのまま使える。召喚を含むので死体・ドロップを作る前に済ませる。

#### 撃つ経路と「唱えない」条件

**既存の `monspell_to_player()` をそのまま呼ぶ**ので、ダメージ計算・耐性・
メッセージ・青魔法のラーニングは通常の詠唱と完全に同一。一方で頻度
(`freq_spell`) と特技の選定は行わない (データが特技と確率を名指しするため。
`freq_spell` が 0 の種族でも死亡時詠唱は発動する)。

**対象は常にプレイヤー**で、以下をすべて満たさないと何も唱えない。

| ゲート | 理由 |
|---|---|
| `death_spells` が空でない | 指定の無い種族は O(1) で早期 return。死亡処理に負荷を掛けない |
| モンスターが混乱していない | 通常の詠唱 (`make_attack_spell()`) と同じ |
| プレイヤーへ**敵対**している | 対象がプレイヤーなので、ペットでは意味を持たない |
| プレイヤーまで射程内かつ**射線が通る** | 通常の詠唱と同じ。見えない相手へボルトを撃たないため |
| NO_MAGIC ダンジョンで封じられない | `check_mspell_stupid()` と同じ。非 STUPID 個体は `RF_ABILITY_NOMAGIC_MASK` (ブレス・SHRIEK・ROCKET・SHOOT・SPECIAL) 以外を使えない。**SHRIEK はこのマスクに入っているので反魔法の洞窟でも叫ぶ** |
| 闘技場・モンスター闘技場で封じられない | `check_mspell_arena()` と同じ。召喚系と `TELE_LEVEL` を落とす (闘技場を召喚で埋められると困る) |

- **`MonsterTemporaryFlagType::PREVENT_MAGIC` は意図的に見ない。** あれは
  「出現した直後の手番に即魔法を使わせない」**出生時ガード**で
  (`one-monster-placer.cpp` が全個体に立て、プレイヤーの次の手番で落ちる)、
  名前に反して「反魔法状態」ではない。死亡時詠唱はモンスターの手番の行動ではなく
  撃破への**反応**なので、湧いた直後に倒された個体でも断末魔は上げる。
  **当初これを見るコードにしていたため、召喚した個体をその手番に倒す実機検証が
  まるごと空振りした** (下記「検証上の注意」参照)。
- **ペットと、プレイヤーと無関係なモンスター同士の戦闘で倒れた個体は発動しない。**
  上記の敵対・射線ゲートによる帰結で、「誰を狙うか」を解く仕組み
  (`monspell_to_monster()` 用のターゲット選定) を持ち込まないための割り切り。
  モンスター同士でも撃たせたくなったら、`monster_death()` に撃破者の m_idx を
  渡す拡張が要る。
- **思い出フラグ (`r_ability_flags`) は立てない。** `death_spells` は通常の
  `ability_flags` とは独立のリストなので、立てると「普段も唱える特技」として
  思い出に出て実態と食い違う。死亡時詠唱の思い出は種族定義から直接出す (下記)。

#### 思い出表示

`display_monster_death_spells()` (`src/view/display-lore-magics.cpp`) が詠唱頻度の
直後に 1 行出す。

```
それは悲鳴で助けを求めることがある。それは倒されると、叫ぶ(必ず)を唱える。
```

- 表示名は**ものまねの `monster_powers`** (`src/mspell/monster-power-table.cpp`) を
  流用する。全特技に多言語の名前があり、「害悪」「秘孔を突く」等の改名も自動で追従する。
- 確率 1/1 は「確率100%」ではなく **「(必ず)」**と書く (冗長さの回避)。
- **一度でも倒していないと出ない** (`r_tkills == 0` ガード)。ドロップの思い出
  (`display_drop_entries()`) と同じ扱い。

#### セーブデータ

**セーブデータバージョンの更新は不要**。monrace 定義は JSON 由来でセーブに載らない。
`MonsterAbilityType` の enum にも手を付けていない。

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| トークン読込 | `death_spells` を含むデータでゲームが正常起動 |
| 思い出 (スポイラー) | 絶叫おばけキノコに「**それは倒されると、叫ぶ(必ず)を唱える。**」 |
| 発動 (叫ぶ) | フロアに**1 体だけ**召喚した絶叫おばけキノコを撃破 → 「絶叫おばけキノコを葬り去った。」の直後に「**絶叫おばけキノコがかん高い金切り声をあげた。**」「何かが突如興奮したような騒々しい音が遠くに聞こえた！」(`aggravate_monsters` が発火)。撃破後の残存キノコは 0 体なので、生存個体の通常詠唱ではないことが確定する |
| **A/B (決定的)** | SHRIEK を**一切持たず `freq_spell` も 0** の 号泣ベトベト (41) に `death_spells` で SHRIEK を一時付与すると、撃破直後に金切り声が出て周囲が「怒れる」になる。外すと出ない。**通常詠唱と取り違えようがない形で発動を確認** |
| 発動 (召喚) | 同じく 号泣ベトベト へ `S_MONSTERS` を一時付与 → 「号泣ベトベトを葬り去った。」の直後に「**号泣ベトベトが魔法でモンスターを召喚した！**」が出て 2 体生成。召喚された個体はその手番から行動し、死体・ドロップ処理も通常どおり完走する (クラッシュ・例外なし) |
| 単体テスト | 533 ケース / 83,001 アサーション すべて成功 |

- **検証上の注意 1 (実際に踏んだ)**: ウィザードの `n` で召喚した個体を**その手番に
  倒すと、`PREVENT_MAGIC` の出生時ガードで死亡時詠唱が発動しない**という実装に
  当初していたため、検証が空振りした。ゲートを外して解消済みだが、**同種の
  「湧きたて個体に効かない」挙動を疑うときはこのフラグを見ること**。
- **検証上の注意 2 (実際に踏んだ)**: 絶叫おばけキノコは**通常詠唱でも SHRIEK を
  使う** (`skill.list` に SHRIEK / 頻度 1/4) ため、複数体を召喚して 1 体倒すと
  「生存個体の通常の叫び」と区別が付かない。**死亡時詠唱の検証には、その特技を
  通常詠唱では持たない種族へ一時付与する A/B が必要**。
- **検証上の注意 3**: セーブデータの設定によってはローグ風キー配置が無効で、
  `k` は北への移動ではなく**アイテム破壊コマンド**になる。移動・攻撃は数字キー
  (`8` が北、`3` が南東 等) で送ること。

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
- **移行済み**: 『チョコラータ』(1368) の「どこからか声が聞こえる…」、
  地球はかいばくだん (1445) の「ワーオ！22世紀の文明の叡知が今炸裂した！」。
  いずれも `switch_special_death()` から `case` ごと削除した。
- **旧実装との差**: 旧 `on_dead_manimani()` は `is_seen()` を要求したが
  `dying_scream()` に視認判定は無いので、見えていなくても表示される
  (「どこからか声が聞こえる」という文面にはむしろ合う)。また発火位置が
  `switch_special_death()` より前 (撃破メッセージの直前) になる。
  旧 `on_dead_earth_destroyer()` の `is_player()` ガードは、
  `monster_death()` の全呼出元がプレイヤーを渡すため元から no-op だった。

### 植木鉢くんの破壊で周囲が激怒する (`UEKIBACHIKUN`) — Issue #180

`MonsterMiscType::UEKIBACHIKUN` を持つ種族が倒されると、**周囲の敵対モンスターへ
`MonsterConstantFlagType::ENRAGED_BY_BROKEN_POT` が付き、常時の大きなバフが乗る**。
さらに**壊したのがプレイヤー自身なら、時間経過でしか消えない時限バッドステータス
`CreatureTimedEffect::BROKEN_POT_GUILT` を背負う** (後述「壊した者が背負う罪悪感」)。
JSON の `flags` 配列に `UEKIBACHIKUN` と書いて指定する。

```jsonc
"flags": ["EMPTY_MIND", "NEVER_MOVE", "NO_CONF", "NO_SLEEP", "NO_FEAR", "RES_TELE", "NASTY", "UEKIBACHIKUN"],
```

- **既存の「周囲のモンスターを怒らせる」(`ANGER`) とは別枠**。`aggravate_monsters()`
  が付ける `ANGER` は一時加速 (`set_monster_fast`) のみで表示も「怒れる」だが、
  本件は**別の mflag2 値**で、表示も 「植木鉢くんの無残な姿に怒る」、効果も下表の
  5 種のボーナスが**フロアを離れるまで続く**。両者は独立に立つ (単体テストで検証済み)。
- **実装**: 発火は `enrage_monsters_by_broken_pot()`
  (`src/monster/monster-rage.{h,cpp}`)。`monster_death()` の
  `collapse_party_morale()` の直後に呼ぶ (この時点で `md.m_ptr` はまだ有効なので
  走査の除外対象に使える)。バランス調整は `monster-rage.h` の 10 定数で行う
  (激怒のボーナス 5 / 届く距離 / 罵る確率 / 罪悪感の継続時間 2 / AC 低下 /
  被クリティカル率)。
- **振り分けはデータ、挙動は C++**。種族の名指し (`MonraceId`) はコードに持たない
  ので、他の種族を同じ扱いにしたければ JSON に `UEKIBACHIKUN` を足すだけでよい
  (例: 観葉植物くん 1294。本件では**メンテナの指定どおり 植木鉢くん (1976)
  1 体にのみ付与**してある)。

#### 激怒の効果

| 項目 | ボーナス | 配線先 |
|---|---|---|
| 速度 | **+15** | `get_temporary_speed()` のモンスター分岐 (狂乱 `FRENZY` の +10 より大きい) |
| 近接命中 | **+20** | `monster-attack-player.cpp` / `melee/monster-attack-monster.cpp` の `power` |
| 近接ダメージ | **+10** | 同 2 経路の `damage` |
| AC | **+30** | `get_ac()` のモンスター分岐 |
| セーヴ | **+10** | レベル基準セーヴの実効レベル (`spells-diceroll.cpp` / `effect-monster-psi.cpp` / `effect-monster-util.cpp` の 3 サイト) |

- 取得は `is_enraged_by_broken_pot()` / `get_rage_melee_hit_bonus()` /
  `get_rage_melee_damage_bonus()` / `get_save_rage_bonus()` の virtual。
  **プレイヤーと非激怒個体では 0 を返す**ので、フラグが立たない限り挙動は不変。
- **一度きりの付随効果**: 眠っていれば叩き起こし、怯えていれば恐怖を解き、
  `NOPET` を立てて**もう手懐けられなくする** (既存の `ANGER` と同じ扱い)。
- **ペットは対象外**。既に激怒している個体は二重に数えない。
- 届く距離は `RAGE_BROKEN_POT_RADIUS` (= 12) で、**見通しは要求しない**
  (無残な姿が見えなくとも「やった」ことは伝わる)。

#### 表示

- モンスター名の接頭辞 (`monster_desc()`): 「植木鉢くんの無残な姿に怒る」/
  `pot-avenging `。既存の「怒れる」の直後に積む。
- 発火時のメッセージ: 視認できる個体が 1 体でもあれば
  「周囲のモンスターが植木鉢くんの無残な姿に激怒した！」、見えなければ
  「どこかで何かが激怒したような気配を感じた！」。
- 思い出 (`display-lore-status.cpp`): 「それを破壊すると、周囲のモンスターが
  その無残な姿に激怒する。」。**`lore_ptr->misc_flags` は
  `monrace->misc_flags & monrace->r_misc_flags` なので思い出フラグを立てないと
  出ない**。発火時に視認できていれば `r_misc_flags.set(UEKIBACHIKUN)` で記録する
  (他の `r_misc_flags` 学習サイトと同じ形)。

#### 激怒した人型の罵り (`speak_rage_by_broken_pot`)

**激怒した個体のうち人型系の体構造を持つものは、`CAN_SPEAK` に依らず虐待おじさんの
ブチ切れセリフを吐く**。Issue 本文のコメントは「`CAN_SPEAK` を付与して喋らせる」案
だったが、メンテナの指定で**喋る条件を体構造 (人型であること) に置き換えてある**。

| 項目 | 内容 |
|---|---|
| 条件 | `is_enraged_by_broken_pot()` **かつ** `monrace.is_humanoid_body()`。**`speak_flags` (CAN_SPEAK / SPEAK_ALL 等) は一切見ない** |
| 人型の定義 | `HUMANOID` / `WINGED_HUMANOID` / `WING_ARMED_HUMANOID` の 3 種 (`MonraceDefinition::is_humanoid_body()`)。**`DRACONIC` は含めない** (全 13 スロットを持つが人型ではない) |
| 発火位置 | `process_speak()` (`monster-floor/monster-move.cpp`) の冒頭。**罵ったらその手番の通常の喋りは行わない** (1 手番に 2 回喋らない) |
| 声が届く条件 | 通常の喋りと同じく `aware` かつ `has_los_at(pos)` かつ `projectable()`。罵る相手はプレイヤーなので見えていない相手には喋らない |
| 確率 | `one_in_(RAGE_SPEECH_CHANCE)` (= 1/8)。通常の喋りの `chance_speak` と同じ桁 |
| 表示 | `{}は「{}」と凄んだ。` / `{} snarls, "{}"`。名前は `monster_desc()` なので激怒の接頭辞も付く |

- **セリフは 14 行**で、`monster-rage.cpp` の匿名 namespace の `RAGE_SPEECHES` に
  `std::array` で置いてある。`rand_choice()` で毎回 1 行を選ぶ。flavor なので
  追加・差し替えはこの表だけで済む (ゲームバランスには影響しない)。
- **`MonraceDefinition::is_humanoid_body()` は再利用可能な述語として新設**した。
  CLAUDE.md の「人型系 3 種」と同じ括りなので、将来「人型だけに効く挙動」を足す
  ときはこれを使う。
- **実測**: 洞窟オーク (126) は **`speak_flags` を 1 つも持たない**が、激怒すると
  14 行すべてを吐くことを確認 (40 手番で全行を観測)。一方 岩もぐら (161、
  `QUADRUPED`) は「植木鉢くんの無残な姿に怒る岩もぐらに噛まれた。」と激怒は
  しているが**一度も喋らない**ので、ゲートが体構造で効いていることが確認できる。

#### セーブデータ

**セーブデータバージョンの更新は不要**。mflag2 は
`MonsterWriter::write_to_savedata()` が `wr_FlagGroup(..., wr_byte)` で
**バイト数前置**で書くため、`MonsterConstantFlagType` に値を足しても旧セーブが
読める (本書「セーブ/ロードの統合」節の「件数をファイル側に持つ読込は安全」を参照)。
**末尾 (`MAX` の直前) に追加すること**。

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| 発火 | 植木鉢くんを突き刺して撃破 → 「周囲のモンスターが植木鉢くんの無残な姿に激怒した！」 |
| 表示 | 「植木鉢くんの無残な姿に怒るブルー・イークに殴られた。」「…怒る洞窟オークはショート・ソードで攻撃してきた。」 |
| ボーナス実測 | 洞窟オーク 15 体で **速度 110→125 / AC 50→80 / 命中 +20 / ダメージ +10 / セーヴ +10** (一時計測を仕込んで確認) |
| 覚醒 | 眠っていた個体が全て `asleep=false` になり即座に襲ってくる |
| 思い出 | 撃破後に `x` → `r` で「それを破壊すると、周囲のモンスターがその無残な姿に激怒する。」 |
| セーブ往復 | 激怒した個体を抱えてセーブ→再起動ロード後も `x` のターゲット表示が「植木鉢くんの無残な姿に怒るブルー・イーク」 |

- **検証上の注意**: 制御 API の `messages` は直近 20 件しか返さないため、激怒した
  一団の攻撃ログで一時計測の出力が押し流される。数値を測るときは
  `msg_print` ではなく **stderr へ出してログファイルで読む**こと。
- **検証上の注意 2**: `state` の `visible_monsters[].name` は**種族名そのまま**で
  接頭辞を含まない。接頭辞 (`monster_desc()` の出力) を見るには攻撃メッセージか
  `x` のターゲット行を読む。

#### 壊した者が背負う罪悪感 (`BROKEN_POT_GUILT`)

**植木鉢くんを壊したのがプレイヤー自身なら、時限バッドステータス
`CreatureTimedEffect::BROKEN_POT_GUILT` を背負う。回復手段は時間経過しかない**
(どの回復アイテム・呪文・祈りからも参照していない)。Issue #180 本文のコメントが
挙げる「新規作成した時限のバッドステータス」にあたる。

| 項目 | 内容 |
|---|---|
| 継続時間 | `BROKEN_POT_GUILT_DURATION_BASE` (200) + `1d BROKEN_POT_GUILT_DURATION_DICE` (200) tick。1 tick = `TURNS_PER_TICK` (10) ゲームターンなので 200〜400 プレイヤー手番相当 |
| 常時反感 | `has_aggravate()` が無条件に真を返す。実効は「眠っているモンスターが起きる」「魅了・服従が失敗する」等 14 サイト |
| AC 低下 | `calc_to_ac()` から `BROKEN_POT_GUILT_AC_PENALTY` (20) を減算。**表示値 (`dis_to_a`) にも効く** (後ろめたさは自分で分かる) |
| 被クリティカル率向上 | `SUPERHURT` 打撃のクリティカル判定のダイス面数へ `BROKEN_POT_GUILT_CRITICAL_SIDES` (300) を加算 |
| 累積 | `mod_broken_pot_guilt()` なので**壊した数だけ加算される**。ボール系や視界内魔法を撒き散らすほど重くなる (Issue の「むやみやたらと…使えない」) |

- 定数はすべて `src/monster/monster-rage.h`。バランス調整はこの 4 定数で行う。
- setter は `BadStatusSetter::set_broken_pot_guilt()` / `mod_broken_pot_guilt()`
  (`src/status/bad-status-setter.cpp`)、毎 tick の減衰は
  `reduce_magic_effects_timeout()` (`src/core/magic-effects-timeout-reducer.cpp`)。
  **回復アイテム・呪文側からは一切呼ばないこと** (呼んだ時点で Issue の要件
  「回復手段は時間経過しかない」が崩れる)。
- **常時反感は `has_aggravate()` に足してある**。`player_aggravate_state()` 側へ
  入れると影フェアリーの特別扱い
  (`PlayerStealth::is_aggravated_s_fairy()` の**等値**判定) を崩すため。
  よって隠密値 (`PlayerStealth`) は変わらず、効くのは覚醒・魅了失敗等の
  `has_aggravate()` 経路のみ。
- **被クリティカルはプレイヤーが受ける唯一のクリティカル経路**
  (`RaceBlowEffectType::SUPERHURT` の「痛恨の一撃！」) に配線した。判定は
  `randint1(rlev * 2 + 300) > ac + 200` で、**面数を増やすほど AC の壁を越え
  やすくなる**ため面数側へ加算している (AC が高い個体ほど効きが大きい)。
- 表示は下部ステータスの `BAR_BROKENPOT` (「植木鉢」/ `PotGuilt`) と
  自己分析 (`self_info`) の 1 行。

**発火条件: プレイヤーが壊したときだけ**。`monster_death()` に
`killed_by_player` 引数を足し、4 つの呼出元で与えている
(**周囲のモンスターの激怒は誰が壊しても起きる**のに対し、罪悪感は壊した者だけ
が背負うため、2 つの軸を分けてある)。

| 呼出元 | `killed_by_player` | 根拠 |
|---|---|---|
| `MonsterDamageProcessor::mon_take_hit()` | `true` | プレイヤーの打撃・射撃・投擲・オーラ経路。プレイヤー以外が呼ぶ少数の経路 (継続毒の tick / モンスターの自爆・絶頂) はいずれも `suffers_poison_dot` か `blows` を要するため、**どちらも持たない植木鉢くんには該当しない** |
| `effect-monster.cpp` (魔法効果) | `!em_ptr->is_monster()` | `is_monster()` は `src_idx > 0`。プレイヤーの呪文 (`src_idx == 0`) と無主体の効果 (`src_idx == -1`、ウィザードのデバッグ砲と溶岩) が真になる |
| `melee-postprocess.cpp` (モンスター同士の近接) | `false` | 他人の喧嘩 |
| `quantum-effect.cpp` (量子消失) | `false` | 壊れたのではなく消え去った |

**セーブデータバージョンの更新は不要**。時限効果のダンプは v60 以降
**件数 (u16) 前置**なので、`CreatureTimedEffect` に値を足しても旧セーブが読める
(本書「セーブ/ロードの統合」節参照)。**末尾 (`MAX` の直前) に追加すること**
(フォーマットは列挙順依存なので中間挿入は全時限効果をずらす)。

**実測 (ヘッドレス)**

| 項目 | 結果 |
|---|---|
| 発火 | 植木鉢くんを撃破 → 「周囲のモンスターが植木鉢くんの無残な姿に激怒した！」の直後に「取り返しのつかないことをしてしまった…。」 |
| AC 低下 | `state.player.ac` が **16 → -4** (ちょうど -20) |
| 下部ステータス | 「植木鉢」が点灯 |
| 自己分析 (デバッグ `P` → `k`) | 「あなたは植木鉢くんを壊した後ろめたさに苛まれている。」と、常時反感による「あなたはモンスターを怒らせている。」が並ぶ |
| 時間経過で回復 | 休憩 (`R` 100 ターン) を 4〜5 回重ねると「ようやく後ろめたさが薄れてきた。」が出て AC が 16 へ戻る |
| **モンスターが壊した場合** | ペットとして召喚した植木鉢くんを洞窟オークに壊させると、**激怒は起きるが罪悪感は付かない** (AC 16 のまま・メッセージなし)。`killed_by_player` の切り分けが効いている |
| セーブ往復 | 罪悪感を抱えてセーブ → 再起動ロード後も AC -4 / 下部ステータスに「植木鉢」 |

- **検証上の注意**: ヘッドレスで**新規**キャラクタを作った場合、デバッグコマンドは
  ゲームプレイ・オプションの `allow_debug_opts` を有効にしないと使えない
  (「デバッグコマンドは許可されていません。」)。`=` → `4` の 14 番目の項目。
- **検証上の注意 2**: 破損したセーブデータ (「チェックサムがおかしい」) のロードに
  失敗した直後に `keep_savefile` で新規キャラクタを始めると、**AC が -20 され
  下部ステータスに「植木鉢」が点灯した状態で始まった**。セーブファイルを消して
  作り直すと再現しない。中断したロードが残したプレイヤー状態を引き継いでいると
  思われるが**原因は未確認**で、本機能とは独立の挙動 (本機能が可視化しただけ)。
  実測の前にセーブファイルを消すこと。

#### Issue #180 のコメントとの対応

Issue 本文のコメントの項目はすべて実装済み。**ただし 2 点は意図して読み替えてある**。

| コメントの項目 | 実装 |
|---|---|
| 観葉植物くんとは別に植木鉢くんを実装する | 植木鉢くん (1976) / 観葉植物くん (1294) として既にデータ側に存在。`UEKIBACHIKUN` は**メンテナの指定どおり 1976 の 1 体にのみ**付与 |
| 新規作成した時限のバッドステータス。回復手段は時間経過しかない | `CreatureTimedEffect::BROKEN_POT_GUILT` (上記「壊した者が背負う罪悪感」) |
| 常時反感 | `has_aggravate()` に OR-in |
| 視界内にいるモンスターが加速し | **読み替え**: 「視界内」の継続判定ではなく、**破壊の瞬間に半径 12 以内の個体へ mflag2 を付け、フロアを離れるまで加速が続く**形 (上記「激怒の効果」)。加速だけでなく命中・ダメージ・AC・セーヴも乗る |
| CAN_SPEAK を持ち、虐待おじさんのブチ切れセリフを吐く | **読み替え**: メンテナの指定により **`CAN_SPEAK` ではなく人型の体構造**を条件にしてある (上記「激怒した人型の罵り」) |
| プレイヤー側に AC 低下や被クリティカル率向上などのペナルティ | 罪悪感の効果として実装 (AC -20 / `SUPERHURT` のクリティカル判定の面数 +300) |

- **プレイヤー側のペナルティとモンスター側の激怒は別の軸**。激怒は**誰が壊しても**
  起きるが、罪悪感は**プレイヤーが壊したときだけ**背負う
  (`monster_death()` の `killed_by_player` 引数)。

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
| `MonsterCorpse` (`src/system/floor/monster-corpse.{h,cpp}`) | `CreatureEntity body` (死亡時点の実体) + `next_corpse_idx` (同一グリッドの次の死体) |
| `FloorType::corpses` | `std::vector<std::shared_ptr<MonsterCorpse>>`。添字 0 はダミー。`o_list` と同じく `push_back` で伸ばすだけで**添字の再利用はしない** |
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
- **自動拾い (autopick) は死体の中身に効かない**。床を経由しないため。
  これは意図した結果 (散乱を減らす目的) だが、操作感が変わる点は注意。

#### 死体を漁る操作 (第 4 段)

実装は `src/inventory/corpse-rummage.{h,cpp}` の `rummage_corpses_here()`。
**専用キーは増やさず、床のアイテムを拾う経路 (`carry()`) に相乗りする**。

| 操作 | 挙動 |
|---|---|
| 死体の上へ移動 (`pickup` が偽) | 「〜の死体がある。」と伝えるだけ |
| `g` / `,` (拾う、`pickup` が真) | 死体が 1 体なら「〜を漁りますか？」、複数なら `CandidateSelector` でどの死体かを選ぶ |
| 死体を選んだ後 | その死体の所持品を一覧表示し、`a)` `b)` … で 1 品ずつ取り出す。中身が尽きるか ESC で終了 |

- **`easy_floor` の分岐より前**に置いてあるので、床のアイテム表示の設定に
  依らず同じ操作で漁れる。
- **パック・装備枠の区別をしない**。生前に装備していた品を剥ぎ取る操作なので、
  `inventory[0..INVEN_TOTAL)` の有効な品を全て一覧に並べる。
- ザックが満杯なら「ザックには〜を入れる隙間がない。」と出して漁るのを打ち切る。
- **取り出しは `record_looted_rightful_property()` を必ず呼ぶ**
  (`market/loot-notoriety.h`)。床を経由しなくなったぶん
  `process_player_pickup_item()` を通らないため、ここで呼ばないと
  **既存の略奪ペナルティ (評判低下・買い叩き・買取拒否・賞金首化・
  アライアンス敵対度) を素通りできてしまう**。クエストのアーティファクト判定
  (`check_find_art_quest_completion()`) も同じ理由で呼ぶ。
- 取り出しのメッセージは**品名だけを述べる** (「〜を取り出した。」)。品そのものが
  「〜の死体」になりうるため、「死体から」を足すと「洞窟オークの死体を死体から
  取り出した。」と二重になる。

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

#### 遺物アイテム (死体/骨/ソウル/がらくた) も床へ落とさない

`store_monster_remains()` が `MONSTER_REMAINS` の品を**死体の所持品として納める**
(`corpse.body.store_item()`)。床へ落とすと死体 1 体につき遺物が 1〜3 個増え、
本件の目的 (床の散乱を減らす) と矛盾するため。

- 死体か骨かの判定 (HP 比による分岐)・ソウルの `one_in_(ユニーク ? 1 : 4)`・
  `DROP_JUNK` のがらくた・`ItemMagicApplier` の適用は**従来と同一**。
  変えたのは**届け先だけ**。
- **死体が作れなかったとき (`MAX_FLOOR_CORPSES` 到達、死体の所持枠溢れ) は
  従来どおり床へ落とす**。品が消えるのを避けるためのフォールバック。

#### 破棄とライフサイクル

| 経路 | 対応 |
|---|---|
| `clear_cave()` | `corpses` をクリアし、全グリッドの `corpse_idx` を 0 にする |
| `wipe_monsters_list()` | `wipe_corpses()` を呼ぶ (フロア離脱・生成やり直し・キャラ作成) |
| 保存フロア | フロアのセーブ/ロードに含まれるのでモンスターと同じ寿命で復元される |

**死体の腐敗 (一定ターンで消える) は未実装**。現状はフロアのデータと同じ寿命で、
1 フロアあたり最大 `MAX_FLOOR_CORPSES` 体まで積む。

#### セーブデータ (v62)

- 書込: `wr_saved_floor()` のモンスターの直後に件数 (u16) + 各死体の実体を
  `MonsterWriter` で書く (モンスターと完全に同形式)。
- 読込: `rd_dungeon_object()` で `older_than(62)` なら死体なしで読む。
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

`display-map.cpp` のアイテム層とモンスター層の間に死体層を挟む
(`feat_priority` はアイテム 20 / **死体 25** / モンスター 30)。
シンボルは**種族の文字を `TERM_L_DARK` (暗い灰色) で描く**ので、何が倒れているかが分かる。

- **既知の粗**: 文字が生きている個体と同じなので、**色だけが手掛かり**になる。
  紛らわしい場合は固定シンボル (`%` 等) に変える余地がある
  (変更箇所は `display-map.cpp` の死体層 1 箇所)。
- `display_autopick` 指定時は従来の描画を壊さないよう死体層を飛ばす。

#### 死体に関する既知の仕様

| 項目 | 現状 |
|---|---|
| 死体の寿命 (腐敗) | **未実装**。フロアのデータと同じ寿命で、1 フロアあたり `MAX_FLOOR_CORPSES` (= 1024) 体まで積む。入れるなら `MonsterCorpse` に生成ターンを持たせて `process_world()` で消す形になる |
| 中身を取り切った死体 | **残る**。骨も含めて空になっても死体そのものは消えない (そこに倒れている事実は残る)。消したい場合は `collect_item_slots()` が空のとき死体を外す処理を足す |
| モンスターは死体を漁らない | `TAKE_ITEM` は床の `o_idx_list` しか見ないので、**死体の中身がモンスターに盗まれることはない** |
| 死体の上にモンスターは立てる | `Grid::corpse_idx` と `m_idx` は独立。描画はモンスター (30) が死体 (25) より手前 |
| 添字の再利用 | しない (`o_list` と同じ)。空になった死体のスロットも解放されない |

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
| ベースアイテム | id 832 「の鱗」/ `Scale~` (`ItemKindType::MONSTER_REMAINS` = tval 10, **sval 7 = `SV_SCALE`**)。重量 10 (0.5kg)・価値 0・**`allocations` なし** |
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

### メリンライトの変異指定サービス (`BACT_GAIN_MUTATION` / `BACT_LOSE_MUTATION_CHOICE`)

辺境の地 (Outpost) の **生体研究所『メリンライト』** (建物 12) に、**突然変異を
1 つ選んで付加する / 取り除く**サービスを追加した。既存の
「突然変異を治療する」(`BACT_LOSE_MUTATION`) がランダムに 1 つ治すだけなのに対し、
**プレイヤーが変異を選べる代わりに高額**という位置づけ。

```
 m) 突然変異を治療する ($5000)      s) 性転換する ($5000)
 a) メリンライトの薬品庫            b) フナヒヤンダの武器蔵
 g) 変異を指定して付加 ($100000)    x) 変異を指定して削除 ($100000)
```

| 項目 | 内容 |
|---|---|
| 町データ | `lib/edit/towns/01_Outpost_Full.txt` の建物 12 の `A:4` / `A:5` |
| 価格 | **一律 100000** (会員・非会員で変えない)。既存の**任意テレポート**「階を指定してテレポート」(`BACT_TELEPORT_LEVEL`、トランプ魔術の塔 / モリバント / アングウィル) の会員価格と同額 |
| 実装 | `src/market/building-mutation.{h,cpp}` の `gain_chosen_mutation()` / `lose_chosen_mutation()` |
| UI | `CandidateSelector` の一覧選択 (106 種で 5 ページ)。ESC でキャンセルでき、**成功時のみ課金**する |

- **候補からは「払っても何も起きない変異」を除く**。付加側は既に持っている変異と、
  `switch_gain_mutation()` が `PlayerMutationType::MAX` に潰す変異
  (カオス・ウォリアーのパトロン / いかさま師の黒いオーラ / メスガキの変質者引きつけ)
  を外す。削除側は抽選表に対応番号が無い変異 (いかさま師の白いオーラ等) を外す。
  候補が空なら「これ以上埋め込める突然変異が無い。」/「取り除ける突然変異が無い。」。
- **ランダム治療では治らない 4 種も指定すれば取り除ける** (下記)。肛門破壊・頭部喪失の
  唯一の治療手段になる。
- `act_names[8][30]` はバイト長の上限なので、**サービス名は日本語 (EUC-JP) で 14 文字
  以内**にすること。表示は `35 * (i % 2)` 列から始まるので、`" x) " + 名前 + " ($…)"`
  が 35 桁に収まる長さに抑える (本件は 33 桁)。
- **会員価格と非会員価格を同額にしてあるので、`is_owner()` の判定に依らず常に
  100000 を請求する**。任意テレポートは 100000 / 1000000 の二段構えだが、本サービスは
  種族・職業・領域による差を付けない方針。
- 建物の `buildings[]` は `init_buildings()` が町マップのパース前に毎回クリアするので、
  他の町の建物 12 (トランプ魔術の塔等) にスロットが残ることはない。

#### 突然変異の指定 API を型安全化 (既存バグ 3 件の修正)

本サービスを正しく動かすために、`gain_mutation()` / `lose_mutation()` の「指定」の
受け渡しを `tl::optional<PlayerMutationType>` に変えた。

```cpp
bool gain_mutation(CreatureEntity &creature, tl::optional<PlayerMutationType> choose_mut = tl::nullopt);
bool lose_mutation(CreatureEntity &creature, tl::optional<PlayerMutationType> choose_mut = tl::nullopt);
```

| 旧 | 新 |
|---|---|
| `gain_mutation(creature, 0)` (ランダム) | `gain_mutation(creature)` |
| `gain_mutation(creature, static_cast<int>(PlayerMutationType::X))` | `gain_mutation(creature, PlayerMutationType::X)` |

内部の `glm_type::choose_mut` も `tl::optional<int>` になった。**獲得側の番号は
`PlayerMutationType` の enum 値、喪失側は `switch_lose_mutation()` の重み付き抽選表の
case 番号で、両者の番号体系は一致しない。** 公開 API は `PlayerMutationType` で受け、
喪失側は内部で `find_lose_mutation_case()` が case 番号へ変換する。

これで直った既存バグ:

1. **`choose_mut == 0` が「ランダム」と区別できず、`SPIT_ACID` (enum 0) を指定できなかった。**
   ウィザードの `^A M` → `g` で ID 0 を入れるとランダムな変異が付いていた。
2. **喪失側に enum 値をそのまま渡していた。** `^A M` → `l` で ID 4 (テレポート) を
   入れると case 4 = 酸の唾 が消えていた。`find_lose_mutation_case()` 経由にして
   一致させた (実測: ID 4 で「自分の意思でテレポートする能力を失った。」が出る)。
3. **「生きているカードに変わる」(`become_living_trump`) の変異が食い違っていた。**
   `MUTATION_IDX mutation = one_in_(7) ? 12 : 77;` は gain-switcher が重み付き抽選表
   だった頃の case 番号で、enum 直接指定になった現在は 12 = 位置交換 / 77 = 騒音 に
   なっていた。コメントどおり `VTELEPORT` / `RTELEPORT` に修正した。

**`find_lose_mutation_case()` は抽選表そのものを 1〜`LOSE_MUTATION_CASE_MAX` (210) まで
引き直して探す** (`src/mutation/lose-mutation-switcher.cpp`)。対応表を別に持たないので
表と食い違う余地が無く、指定ありの `switch_lose_mutation()` は乱数を消費しないため
抽選列も乱れない。サービス 1 回あたり O(210) の走査は無視できる。

#### ランダム治療の無限ループを修正

`switch_lose_mutation()` の抽選は `randint1(LOSE_MUTATION_RANDOM_CASE_MAX)` (= 205) だが、
**case 番号は 210 まである**。よって

| 変異 | case |
|---|---|
| 貧弱な下半身 | 206 / 207 |
| 変質者を引きつける | 208 |
| 肛門を完全破壊された | 209 |
| 頭部を失った | 210 |

の 4 種は**ランダム治療では決して当たらない**。`BACT_LOSE_MUTATION` は
`while (!lose_mutation(creature)) { ; }` と当たりが出るまで引き直すので、
**これらしか持っていない状態でメリンライトの治療を頼むとゲームが固まっていた**
(肛門破壊はモンスターの打撃で付くため、新規キャラでも容易に到達する)。

`has_randomly_curable_mutation()` (`building-mutation.cpp`) で事前に弾き、
「ここでは治せない突然変異だけだ。」を出して課金せず戻るようにした
(実測: 肛門破壊のみの状態で `m` を選んでも固まらず、所持金も減らない)。

#### 突然変異の多言語名テーブル

一覧表示のために `MutationDataManager::get_mutation_name(PlayerMutationType)`
(`src/mutation/mutation-data.{h,cpp}`) を追加した。`PlayerMutationType` の列挙順に
並んだ `mutation_name_table[]` を添字で引く (要素数は `get_mutation_name()` 内の
`static_assert` が検査する)。**`PlayerMutationType` に値を足したらこの表にも足すこと。**

- 従来 `src/wizard/wizard-mutation.cpp` が持っていた**日本語専用 106 行のテーブル**は
  削除し、この共通テーブルに置き換えた (英語版でも変異名が出るようになった)。
- 獲得時のメッセージ (`MutationData::gain_msg_*`) とは別物。名前は一覧・選択 UI 用の
  短い表記。

#### 実測 (ヘッドレス)

| 項目 | 結果 |
|---|---|
| 施設の表示 | 生体研究所に `g) 変異を指定して付加 ($100000)` / `x) 変異を指定して削除 ($100000)` が並ぶ |
| 付加 | `a) 酸の唾` (enum 0) を選ぶと「突然変異した！」「酸を吐く能力を得た。」で所持金が**ちょうど 100000** 減る |
| 重複除外 | 付加後、付加リストから 酸の唾 が消え、削除リストに 酸の唾 だけが並ぶ |
| キャンセル | ESC では所持金が変わらない |
| 抽選表外の変異 | 肛門を完全破壊された を付加 → 削除サービスで「あなたの肛門は再生した！」(case 209 の文言) が出る |
| ランダム治療のガード | 肛門破壊のみの状態で `m` → 「ここでは治せない突然変異だけだ。」で固まらず無課金 |
| 空リスト | 全変異獲得後の削除リストは 5 ページ、付加リストは残り 5 種 (相反する変異が互いを打ち消すため全 106 は揃わない) |
| ウィザード | `^A M` の一覧が共通テーブルから描かれ、`g`/`l` で ID 4 を指定すると テレポート の獲得/喪失メッセージが出る |

- **検証上の注意 1**: `lib/edit` を編集したら**ヘッドレス用の `lib` へコピーし直すこと**。
- **検証上の注意 2**: 生体研究所への移動はウィザードの **`D` (次元の扉) → `+`** が速い。
  `+` は施設の一覧から選べる (`select_building_pos()`)。**建物に入り直すには一度隣へ
  降りてから踏み直す** (建物のマスに立ったまま `>` は効かない)。
- **検証上の注意 3**: `^A e` (能力値変更) → `y` で全ステータス最大 + 所持金
  999999999 になるが、**レベルが跳ね上がるので「どの能力値を上げますか？」の
  プロンプトが ESC で抜けられないループで何度も出る** (a〜f のいずれかを選ぶしかない)。
  所持金を用意するときは先にこれを消化すること。
- **検証上の注意 4**: 数値入力プロンプトの既定値は **`\x7f` (DEL)** で消える。
  **`\x08` (BS) はプロンプトによってはカーソルを左へ動かすだけで消えない**ので、
  既定値に数字が連結される (本書「システムリカバー」節の検証上の注意 2 参照)。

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

#### 既知の仕様: 到着時の階段は帯の外に出る

**新規生成したフロアでは、プレイヤーの到着地点は `new_player_spot()` の
無作為抽選で決まり、`set_stairs()` がそのマスを戻り階段 (下りて来たなら上り階段) に
変える。** したがって上り階段は常に 1 個だけ帯の外に生まれる。既存の連結階段の
仕組みそのままなので手を付けていないが、

- 「上り階段は必ず 1 辺に集まる」は**到着した 1 個を除く**、
- 下りて来た直後の位置は帯の中ではなく**フロアのどこか**になる

という 2 点は仕様として残る。到着地点も上り階段側の帯へ寄せたい場合は
`new_player_spot()` に同じ辺の指定を通す必要があるが、同関数は全ダンジョン共通の
共有コードなので本対応の範囲外とした。

### ワームホール地形 (`WORMHOLE`) — 同一フロアの別地点へ相互に繋がる近道

地形 **ワームホール** (`TerrainTag::WORMHOLE` / `TerrainCharacteristics::WORMHOLE`、
`lib/edit/TerrainDefinitions.jsonc` の id 345) は、**階段と同じ `<` / `>` で乗れて、
同じフロアの対となるワームホールへ相互に移動する**地形。フロアの移動は伴わない。
実装は `src/floor/wormhole.{h,cpp}` に集約してある。

```jsonc
{
  "id": 345,
  "key": "WORMHOLE",
  "name": { "ja": "ワームホール", "en": "wormhole" },
  "symbol": { "character": "+", "color": "Violet", "lit": true },
  "map_priority": 35,
  "flags": [ "LOS", "PROJECTION", "MOVE", "PLACE", "NOTICE", "REMEMBER",
             "STAIRS", "PERMANENT", "CAN_FLY", "SPECIAL", "TELEPORTABLE", "WORMHOLE" ],
}
```

#### フラグの選び方

| フラグ | 理由 |
|---|---|
| `STAIRS` | 階段感知 (`detect_stairs`) の対象になり、`find_ignore_stairs` の走行も階段と同じ扱いになる |
| **`UP_STAIRS` / `DOWN_STAIRS` を付けない** | 階層移動の意味論を一切持ち込まないため。`alloc_stairs()` も `grid-selector.cpp` の `<` / `>` ジャンプ先もこの 2 フラグで判定するので、付けないことで「上り/下り階段としては扱われない」が自動的に成立する |
| `PERMANENT` | **原則破壊不能**の実体。`destroy_area()` (*破壊*) が `PERMANENT` を飛ばし、地震は `FloorType::is_grid_changeable()` が false を返す。フロア生成中の 4% 地形入れ替えも `PERMANENT` を避ける |
| `TUNNEL` / `CAN_DIG` / `HURT_ROCK` を付けない | 掘削・岩石溶解でも消えない (`T` は「そこは掘れない。」) |
| `SPECIAL` | 保存フロアの階段連結機構 (`floor-leaver.cpp` の 3 箇所) から除外される。`Grid::special` を使わないので実害は無いが、ENTRANCE / PORTAL と同じ扱いにしておく |
| `MOVE` / `PLACE` / `LOS` / `PROJECTION` / `CAN_FLY` | 床として普通に通れて、モンスターも置ける |
| `NOTICE` / `REMEMBER` | 走行中に止まる目印になり、記憶喪失でも忘れない |
| `TELEPORTABLE` | テレポート先として選ばれてよい |

- 表示は **紫 (`Violet`) の `+`**。**ゲートの一環**という位置づけで、`PORTAL`
  (他ダンジョンへのポータル) / `ARENA_GATE` (入場門) / `BUILDING_2` / `BUILDING_10`
  と同じ見た目に揃えてある。`map_priority` 35 は階段 (30 前後) より少し高く、アイテム (20) /
  死体 (25) より手前に出る。

  **印字可能 ASCII 94 文字は地形・アイテム・モンスターのいずれかで全て使用済み**なので、
  「どこにも重複しない字」は存在しない。重複の形は字と色の組で見る。

  | 組 | 他の地形 | 同一フロアで出るか |
  |---|---|---|
  | **紫の `+` (採用)** | 他ダンジョンへのポータル | **出る** (**同じゲート系なので一目で区別できなくて構わない**) |
  | 同上 | 入場門 / 建物 2 種 | 出ない (いずれも街・闘技場専用) |
  | 他の色の `+` | 扉 60 種以上 | **出る** (ダンジョンの扉) |

  - **紫という色が識別子**になる。字だけ見れば `+` はダンジョンでありふれた扉なので、
    **白黒端末やタイル無しの環境では扉と見分けが付かない**点は承知のうえでの選択
    (ゲートらしさを優先した)。紛らわしければ `character` を変えるだけで直る。
  - 当初は `;` (守りのルーン・爆発のルーン・培養カプセル・癒しのルーンと共用の
    「床に何か印がある」字) だったが、**他の地形と共用では識別できない**ため変更した。
    その後 `0` (博物館と同じ字だが街専用なので同一フロアには出ない) を経て、
    **ゲート系に揃える**方針で現在の紫の `+` になっている。
  - **今後ゲート類似の地形 (別地点・別フロア・別領域へ通じる「門」の類) を追加する
    際も、同じく紫 (`Violet`) の `+` に揃えること。** 専用の字を 1 つずつ割り振るのでは
    なく、**ゲート系という一群であることを字と色で示す**のが本リポジトリの方針
    (印字可能 ASCII は全て使用済みなので、どうせ専用の字は確保できない)。
  - **他ダンジョンへのポータル (282) も本方針で `;` から紫の `+` へ移した。**
    元から色は `Violet` だったので**変わるのは字だけ**で、これにより
    「別の場所へ通じる門」が一群として同じ見た目になる。残る `;` は床の印
    (守りのルーン / 爆発のルーン / 癒しのルーン / 培養カプセル) だけになり、
    **`;` の意味も「床に何か印がある」に純化した**。
  - **ポータルとワームホールは同一フロアに並ぶ**。ポータルは
    `allocate_dungeon_data()` / 迷宮経路の双方で **1/3 の確率で 1〜2 個**
    ダンジョンフロアへ置かれる (`cave-generator.cpp`) ので、ワームホールと
    **字・色・`map_priority` (どちらも 35) まで一致し、一目では区別が付かない**。
    乗った結果は別物 (ポータルは他ダンジョンへ、ワームホールは同一フロアの対へ) だが、
    **どちらも「乗ると別の場所へ移る門」なので一群として同じ見た目で構わない**という
    判断。区別が必要なら `l` (look) で覗けばよく、ワームホールは
    「あなたはワームホールの上にいる」、ポータルは**行き先のダンジョン名**で
    「あなたは荒野(0階相当)の入口にいる」のように出る (実測)。字を分けたくなった場合は
    ワームホール側の `character` を変えるだけで直る。

- **enum への追加は末尾 (`MAX` の直前) に行う**。`TerrainTag` はテーブルの添字、
  `TerrainCharacteristics` は明示値付き (`WORMHOLE = 123`) なので中間挿入は危険。
  トークンは `f_info_flags` / `terrain_tags` (`src/info-reader/feature-info-tokens-table.cpp`) に
  登録済で、**未知のトークンは読込時エラー**なので起動できること自体が検証になる。
- 地形定義は JSON 由来でセーブデータに載らないため、**セーブデータバージョンの更新は不要**。
  スキーマ `schema/TerrainDefinitions.schema.json` の `flags` は enum を持たないので
  **スキーマ変更も不要**。

#### 対は保存せず座標順から毎回導出する

**どのワームホールとどのワームホールが繋がっているかは、どこにも保存しない。**
フロア上のワームホールを座標順 (y, x の昇順) に並べ、

```
partner(i) = (i + count/2) % ((count/2) * 2)
```

で導出する (`calc_wormhole_partner_index()`)。前半 i 番目と後半 i 番目を結ぶ規則なので、
`partner(partner(i)) == i` が必ず成り立つ (= 相互に繋がる)。

- **`Grid::special` を使わなかった理由**: ENTRANCE / QUEST / BLDG が既に使っている上、
  `floor-changer.cpp:343` がプレイヤーの到着グリッドに対し無条件で
  `grid.special = creature.floor_id` を書き込み、`floor-leaver.cpp:212` で 0 に戻ることも
  ある。さらに `int16_t` なので (y, x) を詰めると 242 幅の街・荒野グリッドで溢れる。
- **利点**: セーブデータの拡張が不要 (地形配置自体は既に保存されている) / 既存用途と
  衝突しない / ロード後も必ず同じ対になる。
- **代償**: 対は幾何的に決まる (北半分の個体が南半分の個体と結ばれる) が、
  **フロアを縦断する近道**になるのでワームホールとしてはむしろ望ましい。
- 規則が成立するのは**個体数が偶数のときだけ**なので、生成は必ず対単位で行う
  (`alloc_wormholes()` が候補を先に全て集めてから 2 個ずつ書き込む)。デバッグの
  地形生成等で奇数個になった場合は座標順で最後の 1 個が相手を持たず、乗っても
  「ワームホールは何の反応も示さなかった。」と出るだけで何も起きない。

#### 生成 (広いフロアほど出やすく、多い)

`alloc_wormholes_by_floor_area()` を `make_one_floor()` と `switch_making_floor()` の
MAZE 分岐 (いずれも通常のダンジョン生成経路) から呼ぶ。街・荒野・固定クエストマップには
生成されない。

| 項目 | 式 |
|---|---|
| 出現率 [%] | `WORMHOLE_MAX_AREA_CHANCE_PERCENT` (50) × 面積 ÷ `MAX_DUNGEON_HGT * MAX_DUNGEON_WID` (17424)、0〜100 にクランプ |
| 対の数 | `1 + 面積 / WORMHOLE_AREA_PER_PAIR` (9000) |
| 配置先 | `can_place_stair_at()` (階段と共用の候補判定)。隣接外壁数は `WORMHOLE_REQUIRED_WALLS` (3) から足りなければ 0 まで緩める |

- 面積が増えると**出現率も対の数も増える**ので、「広いフロア程生成されやすく」を
  両面から満たす。調整は `src/floor/wormhole.h` の 3 定数で行う。
- **`alloc_stairs()` は使えない**。同関数は `UP_STAIRS` / `DOWN_STAIRS` を持たない地形には
  false を返し、さらにクエスト・`maxdepth`・坑道のゲートを課すが、どれも同一フロア内の
  地形には意味を持たない。共用するのは候補判定 `can_place_stair_at()` だけで、
  これは元 `static` の `alloc_stairs_aux()` を非 static 化して
  `object-allocator.h` から公開したもの。
- ワームホールは階段と違い**フロア生成の成否には関わらない**。置けなかった場合は
  ウィザードメッセージ (`CHEAT_DUNGEON`) を出すだけでフロア生成は続行する。
- **候補の書き込みが他の候補を無効化しない**ことが偶数保証の前提。候補は既に
  `is_floor()` であり、ワームホールは壁ではないので `next_to_walls` の数は増えない。

| 面積 (代表) | 出現率 | 対の数 |
|---|---|---|
| 45×45 = 2025 (下限) | 5% | 1 |
| 63×60 = 3780 (中央値付近) | 10% | 1 |
| 87×87 = 7569 | 21% | 1 |
| 132×132 = 17424 (上限) | 50% | 2 |

#### 乗る操作 (`<` / `>` のどちらでも)

`do_cmd_enter_wormhole()` (`src/floor/wormhole.cpp`) を `do_cmd_go_up()` /
`do_cmd_go_down()` の両方から、PORTAL の分岐の直後に呼ぶ。**ワームホールは上下の
区別を持たないので `<` でも `>` でも同じ**。

- 移動は `move_player_effect(creature, y, x, MPE_FORGET_FLOW | MPE_HANDLE_STUFF |
  MPE_DONT_PICKUP)`。`teleport_player_to()` は `rand_spread` で散らすので使えない
  (対の地点へ**正確に**移動させる必要がある)。
- 無双の構えを崩し、`PlayerEnergy::set_player_turn_energy(100)` で 1 手番消費し、
  `disturb(creature, false, true)` でトラベルを止める (階段と同じ扱い)。
- 効果音は `SoundKind::TELEPORT`。メッセージは「ワームホールに潜り込んだ。」。

#### 検証

純粋関数の境界は `src/test/floor/test-wormhole.cpp` で検証している
(対の相互性と個体数 2/4/6/8/20 での全単射・奇数個では最後の 1 個だけ相手を持たないこと・
範囲外と個体数 1 以下で nullopt・出現率の単調性と上限での 50% 到達と
`[0, 100]` クランプ・対の数の単調性と下限 1)。

実機 (ヘッドレス) では以下を確認済み。

| 項目 | 結果 |
|---|---|
| 自然生成 | 鉄獄で 69×78 のフロアに 2 個、132×132 のフロアに 4 個。地形 ID は 345 |
| 面積比例 | 鉄獄のフロアを 133 回生成して**14 回出現** (確率の総和から期待される 15.7 回とほぼ一致)。面積帯別の出現率は 0-2999 で 6/39・3000-5999 で 6/77・6000-8999 で 1/10・12000-14999 で 1/2 |
| 出現率の式 | 実測した算出値が面積 2025→5% / 2835→8% / 3564→10% / 6786→19% / 13986→40% / 17424→50% と面積に比例 |
| 対の数 | 面積 13986 のフロアで 2 対 (4 個)、9000 未満のフロアはすべて 1 対 (2 個) |
| フラグ | 実機のグリッドで `LOS` / `MOVE` / `PERMANENT` / `STAIRS` が立ち、**`UP_STAIRS` / `DOWN_STAIRS` / `WALL` / `TUNNEL` / `CAN_DIG` は立たない** |
| 表示字と色 | 画面上で `char='+'` / `attr=0x0a` (= `TERM_VIOLET`) |
| ポータルとの同一視 | 隣に並べると両者とも `char='+'` / `attr=0x0a` で**一目では区別が付かない**。`l` で覗けば地形名 (ポータルは行き先のダンジョン名) で判別できる |
| 相互移動 | (21,44) に乗って `>` で (21,45) へ、`<` で (21,44) へ戻る。「ワームホールに潜り込んだ。」が出る |
| *破壊* 耐性 | ＊破壊＊の罠 (地形 340) を踏んで「罠が発動した！周囲が崩壊していく！」が出た後もワームホール 2 個が健在 |
| 掘削耐性 | `T` + 方向で「そこは掘れない。」 |
| 階段感知 | 感知前は未知 (grid_map に出ない) → 全感知後に 2 個とも判明 (ドア・罠・アイテムではないので階段感知の経路しかない) |
| セーブ往復 | セーブ → 再起動ロード後も座標・対・相互移動が一致 |

- **検証上の注意 1**: `lib/edit` を編集したら**ヘッドレス用の `lib` へコピーし直すこと**
  (スクラッチパッド側は実体のコピーなので、そのままでは反映されず「ワームホールが
  出ない」と誤認する)。
- **検証上の注意 2**: フロア全域を見るにはウィザードの **`u`** (全グリッドに
  `CAVE_GLOW | CAVE_MARK`) を使う。`m` (魔法の地図) は半径が限られ、`d` (全感知) は
  地形を判明させない。ただし `u` はフロア全体を照らすのでモンスターに囲まれて
  低レベルキャラが死ぬ。統計を取るときは `u` を使わず、ウィザードの `a` (全快) を
  挟みながら `j` でフロアを作り続けるほうが安全。
- **検証上の注意 3**: 任意の地点にワームホールを置くにはウィザードの **`F`**
  (地形生成) が使える。カーソルは**自分のマスを選べない**ので、方向キーで 1 歩
  動かしてからスペースで確定し、実地形 ID / 偽装地形 ID に 345 を入れる。
  対を自分の隣に 2 個作れるので、相互移動の検証はこれが最も確実。
- **検証上の注意 4**: ヘッドレスのキャラクタ作成で**種族・職業・性格はカーソル
  メニュー**なので、文字キーだけでは進まず**文字キー + Enter** が必要
  (性別は文字キーのみで進む)。
- **検証上の注意 5**: 表示色は制御 API の `screen` に `attrs: true` を渡すと
  1 セル 16 進 2 桁で得られるが、**`attrs` の添字は端末のセル座標で、
  `lines` の文字列添字とは一致しない** (左の日本語ステータス欄の全角文字が
  1 文字で 2 セルを占めるため)。`lines[y].find('@')` の値をそのまま使うと
  別のセルの色を読んでしまう (実際に踏んで `TERM_WHITE` と誤認した)。
  全角を 2 と数えてセル座標へ直してから引くこと。なお未知の色トークンは
  読込時エラー (`INVALID_FLAG`、`json-reader-util.cpp`) なので、
  起動できること自体も色指定の検証になる。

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
| 上限 240 / 分母 MAX (縮小前相当) | 0.2% | 0.9% | 0.8% | 2.7% | 5.3% | 33.3% | 37.9% | 18.9% |
| 上限 132 / 分母 MAX | **0%** | **0%** | **0%** | **0%** | 1.1% | 5.7% | 42.6% | 50.7% |
| 上限 132 / 分母 MAX_DUNGEON (現行) | 0.4% | 1.5% | 1.2% | 7.5% | 33.3% | 56.1% | 0% | 0% |

(3 行とも後述の段階分布 + 下限クランプ込みの数え上げ。上位 3 段が稀なのは
段階分布がクソデカフロアを 1/10 に絞っているためで、分母の問題とは別。
**下限クランプで最小面積が 45×45 = 2,025 グリッドに上がるため、下 2 段
(「少し狭そうな」「狭そうな」) は現行では出ない。**)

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
   段階分布を復活させた現行の理論平均は 3,833 グリッドと**上流より狭い**
   (上限 162 なら 4,685 でほぼ同等になる)。歩く量を減らすのが目的なので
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
  `src/info-reader/party-reader.cpp` で、`id` は**非減少順**でなければ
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
2. **パーティ名を UTF-8 のまま保持していた** (`src/info-reader/party-reader.cpp`)。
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
  `set_party_alliance()` (`src/info-reader/party-reader.cpp`) が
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

### セーブ/ロードの統合 (CreatureEntity 共通シリアライズ) — フェーズ 1〜4

旧 PlayerType / 旧 MonsterEntity に分かれていたセーブ/ロード処理を、
`CreatureEntity` 基底フィールド単位で 1 箇所に統合していく方針。
**本統合のフェーズは v54 まで** (フェーズ1=50 / 2=51 / 3=52 / 4=53 /
E3=54)。**現在の `SAVEFILE_VERSION` は 60** で、v54 以降は本統合とは別件の
拡張が占める (v57 = `ItemEntity::rightful_owner`、v58 = ターゲット/ペット攻撃対象の
保存 (hengband#6069 相当)、v59 = モンスターのパーティ所属、v60 = 時限効果ダンプの
件数前置。いずれも本書の該当節を参照)。v54 で `prace` / `pclass` を共通ブロック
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
- **残タスク (後続フェーズ)**: 共通化の対象はほぼ完了。残るプレイヤー固有
  シリアライズ (スキル経験値・職業固有データ・徳・インシデント・領域・
  突然変異/特性のフラグ群等) は本質的にプレイヤー専用であり、共通基底には
  含めない方針。今後モンスターにも持たせたいフィールドが出てきた場合に
  個別に `wr_creature_common()` へ移行する。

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
sh .github/scripts/ci-build-test.sh --cxx clang++-15 --cxxflags "-pipe -O3 -Werror -Wall -Wextra -stdlib=libc++"

# 英語版ビルド
sh .github/scripts/ci-build-test.sh --configure-opts "--disable-pch --disable-japanese"
```

- 依存パッケージ: `sudo apt-get install libncursesw5-dev libcurl4-openssl-dev nkf libc++-15-dev libc++abi-15-dev`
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
ロードする。autotools / MSVC の端末版ビルドとは**独立**しており、CI には
組み込んでいない。ビルドシステムはリポジトリルートの `SConstruct` (SCons)。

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
- `USE_GODOT` / `GODOT_RICH_UI` マクロで端末ステータス描画を抑制し Godot 側の
  StatusPanel に委ねる分岐が入る (通常ビルドではマクロ未定義で無効)。
- 詳細な設計・移植改変点・既知の制限は
  [`docs/godot-interface.md`](docs/godot-interface.md) を参照。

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
| `monster.get_monster_profile().transform_r_idx = X` / `.transform_hp_threshold = X` / `.has_transformed = X` / `.death_count = X` | `set_transform_r_idx(X)` / `set_transform_hp_threshold(X)` / `set_has_transformed(X)` / `set_death_count(X)`、減算は `decrement_death_count()`、読取は `get_transform_r_idx()` / `get_transform_hp_threshold()` / `has_transformed()` / `get_death_count()` (提案 19) |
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

