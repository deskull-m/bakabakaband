# 素材の出典

`godot_project/assets/` の素材ファイルの出典です (#10051)。素材を足す・差し替える PR では、必ずこの表も更新してください。
表に載っていないファイルがあると CI (`tools/godot/check-asset-credits.py`) が失敗します。

## 決まり

- 入れてよいのは **CC0 (パブリックドメイン)** の素材と、このリポジトリのスクリプトで生成したものだけ。CC-BY など帰属表示が要るもの・ライセンスが分からないものは入れない。
- 入れる前に、素材ごとのページで CC0 であることを確かめる (サイト全体が CC0 でも、個別に条件が違う素材が混ざっていないか)。
- テクスチャは 1K (1024×1024) まで。512 で足りるものは 512 にし、PNG・WebP・JPEG のどれかにする。
- PBR の組は `textures/terrain/<材質名>/` に `albedo` / `normal` / `roughness` / `ao` の名前で置く。法線は OpenGL の向き (緑が上。ambientCG の `NormalGL`、Poly Haven の `nor_gl`)。
  置けば見た目の定義の同じ名前の材質で使われる (`godot_project/scripts/terrain_materials.gd`)。
- 1 ファイル 1 行で、ファイル (`godot_project/assets/` からの相対パス)・入手元の URL・作者・ライセンス・取得日・加工の有無を書く。

## CC0 の素材

Poly Haven の素材はすべて CC0 です (Poly Haven の利用規約)。各素材のページでも CC0 であることを確かめました。
同じ名前の生成テクスチャ (下の表) は、PBR の組が読めないときの予備として残しています。

| ファイル | 入手元 | 作者 | ライセンス | 取得日 | 加工 |
|---|---|---|---|---|---|
| `textures/terrain/wall/albedo.jpg` | [Poly Haven: Rock Wall 10](https://polyhaven.com/a/rock_wall_10) (diff 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/wall/normal.jpg` | [Poly Haven: Rock Wall 10](https://polyhaven.com/a/rock_wall_10) (nor_gl 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/wall/roughness.jpg` | [Poly Haven: Rock Wall 10](https://polyhaven.com/a/rock_wall_10) (rough 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/wall/ao.jpg` | [Poly Haven: Rock Wall 10](https://polyhaven.com/a/rock_wall_10) (ao 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/basalt/albedo.jpg` | [Poly Haven: Dark Rock 02](https://polyhaven.com/a/dark_rock_02) (diff 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/basalt/normal.jpg` | [Poly Haven: Dark Rock 02](https://polyhaven.com/a/dark_rock_02) (nor_gl 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/basalt/roughness.jpg` | [Poly Haven: Dark Rock 02](https://polyhaven.com/a/dark_rock_02) (rough 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/basalt/ao.jpg` | [Poly Haven: Dark Rock 02](https://polyhaven.com/a/dark_rock_02) (ao 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/floor/albedo.jpg` | [Poly Haven: Stone Tiles 02](https://polyhaven.com/a/stone_tiles_02) (diff 1k) | Charlotte Baglioni | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/floor/normal.jpg` | [Poly Haven: Stone Tiles 02](https://polyhaven.com/a/stone_tiles_02) (nor_gl 1k) | Charlotte Baglioni | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/floor/roughness.jpg` | [Poly Haven: Stone Tiles 02](https://polyhaven.com/a/stone_tiles_02) (rough 1k) | Charlotte Baglioni | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/floor/ao.jpg` | [Poly Haven: Stone Tiles 02](https://polyhaven.com/a/stone_tiles_02) (ao 1k) | Charlotte Baglioni | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/dirt/albedo.jpg` | [Poly Haven: Brown Mud](https://polyhaven.com/a/brown_mud) (diff 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/dirt/normal.jpg` | [Poly Haven: Brown Mud](https://polyhaven.com/a/brown_mud) (nor_gl 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/dirt/roughness.jpg` | [Poly Haven: Brown Mud](https://polyhaven.com/a/brown_mud) (rough 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/dirt/ao.jpg` | [Poly Haven: Brown Mud](https://polyhaven.com/a/brown_mud) (ao 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/ash/albedo.jpg` | [Poly Haven: Rock Ground](https://polyhaven.com/a/rock_ground) (diff 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/ash/normal.jpg` | [Poly Haven: Rock Ground](https://polyhaven.com/a/rock_ground) (nor_gl 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/ash/roughness.jpg` | [Poly Haven: Rock Ground](https://polyhaven.com/a/rock_ground) (rough 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/ash/ao.jpg` | [Poly Haven: Rock Ground](https://polyhaven.com/a/rock_ground) (ao 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/snow/albedo.jpg` | [Poly Haven: Snow 02](https://polyhaven.com/a/snow_02) (diff 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/snow/normal.jpg` | [Poly Haven: Snow 02](https://polyhaven.com/a/snow_02) (nor_gl 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/snow/roughness.jpg` | [Poly Haven: Snow 02](https://polyhaven.com/a/snow_02) (rough 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/snow/ao.jpg` | [Poly Haven: Snow 02](https://polyhaven.com/a/snow_02) (ao 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/sand/albedo.jpg` | [Poly Haven: Sand 01](https://polyhaven.com/a/sand_01) (diff 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/sand/normal.jpg` | [Poly Haven: Sand 01](https://polyhaven.com/a/sand_01) (nor_gl 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/sand/roughness.jpg` | [Poly Haven: Sand 01](https://polyhaven.com/a/sand_01) (rough 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/sand/ao.jpg` | [Poly Haven: Sand 01](https://polyhaven.com/a/sand_01) (ao 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/brick/albedo.jpg` | [Poly Haven: Brick Wall 02](https://polyhaven.com/a/brick_wall_02) (diff 1k) | Dimitrios Savva | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/brick/normal.jpg` | [Poly Haven: Brick Wall 02](https://polyhaven.com/a/brick_wall_02) (nor_gl 1k) | Dimitrios Savva | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/brick/roughness.jpg` | [Poly Haven: Brick Wall 02](https://polyhaven.com/a/brick_wall_02) (rough 1k) | Dimitrios Savva | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/brick/ao.jpg` | [Poly Haven: Brick Wall 02](https://polyhaven.com/a/brick_wall_02) (ao 1k) | Dimitrios Savva | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/wood_wall/albedo.jpg` | [Poly Haven: Brown Planks 03](https://polyhaven.com/a/brown_planks_03) (diff 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/wood_wall/normal.jpg` | [Poly Haven: Brown Planks 03](https://polyhaven.com/a/brown_planks_03) (nor_gl 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/wood_wall/roughness.jpg` | [Poly Haven: Brown Planks 03](https://polyhaven.com/a/brown_planks_03) (rough 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/wood_wall/ao.jpg` | [Poly Haven: Brown Planks 03](https://polyhaven.com/a/brown_planks_03) (ao 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/mossy_rock/albedo.jpg` | [Poly Haven: Mossy Rock](https://polyhaven.com/a/mossy_rock) (diff 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/mossy_rock/normal.jpg` | [Poly Haven: Mossy Rock](https://polyhaven.com/a/mossy_rock) (nor_gl 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/mossy_rock/roughness.jpg` | [Poly Haven: Mossy Rock](https://polyhaven.com/a/mossy_rock) (rough 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/mossy_rock/ao.jpg` | [Poly Haven: Mossy Rock](https://polyhaven.com/a/mossy_rock) (ao 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/grass/albedo.jpg` | [Poly Haven: Leafy Grass](https://polyhaven.com/a/leafy_grass) (diff 1k) | Charlotte Baglioni | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/grass/normal.jpg` | [Poly Haven: Leafy Grass](https://polyhaven.com/a/leafy_grass) (nor_gl 1k) | Charlotte Baglioni | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/grass/roughness.jpg` | [Poly Haven: Leafy Grass](https://polyhaven.com/a/leafy_grass) (rough 1k) | Charlotte Baglioni | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/grass/ao.jpg` | [Poly Haven: Leafy Grass](https://polyhaven.com/a/leafy_grass) (ao 1k) | Charlotte Baglioni | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/concrete/albedo.jpg` | [Poly Haven: Concrete Floor 02](https://polyhaven.com/a/concrete_floor_02) (diff 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/concrete/normal.jpg` | [Poly Haven: Concrete Floor 02](https://polyhaven.com/a/concrete_floor_02) (nor_gl 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/concrete/roughness.jpg` | [Poly Haven: Concrete Floor 02](https://polyhaven.com/a/concrete_floor_02) (rough 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/concrete/ao.jpg` | [Poly Haven: Concrete Floor 02](https://polyhaven.com/a/concrete_floor_02) (ao 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/asphalt/albedo.jpg` | [Poly Haven: Asphalt 02](https://polyhaven.com/a/asphalt_02) (diff 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/asphalt/normal.jpg` | [Poly Haven: Asphalt 02](https://polyhaven.com/a/asphalt_02) (nor_gl 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/asphalt/roughness.jpg` | [Poly Haven: Asphalt 02](https://polyhaven.com/a/asphalt_02) (rough 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/asphalt/ao.jpg` | [Poly Haven: Asphalt 02](https://polyhaven.com/a/asphalt_02) (ao 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/plaster/albedo.jpg` | [Poly Haven: Plastered Wall](https://polyhaven.com/a/plastered_wall) (diff 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/plaster/normal.jpg` | [Poly Haven: Plastered Wall](https://polyhaven.com/a/plastered_wall) (nor_gl 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/plaster/roughness.jpg` | [Poly Haven: Plastered Wall](https://polyhaven.com/a/plastered_wall) (rough 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/plaster/ao.jpg` | [Poly Haven: Plastered Wall](https://polyhaven.com/a/plastered_wall) (ao 1k) | Amal Kumar | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/permanent/albedo.jpg` | [Poly Haven: Castle Wall Slates](https://polyhaven.com/a/castle_wall_slates) (diff 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/permanent/normal.jpg` | [Poly Haven: Castle Wall Slates](https://polyhaven.com/a/castle_wall_slates) (nor_gl 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/permanent/roughness.jpg` | [Poly Haven: Castle Wall Slates](https://polyhaven.com/a/castle_wall_slates) (rough 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/permanent/ao.jpg` | [Poly Haven: Castle Wall Slates](https://polyhaven.com/a/castle_wall_slates) (ao 1k) | Rob Tuytel | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/rubble/albedo.jpg` | [Poly Haven: Gray Rocks](https://polyhaven.com/a/gray_rocks) (diff 1k) | Dimitrios Savva | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/rubble/normal.jpg` | [Poly Haven: Gray Rocks](https://polyhaven.com/a/gray_rocks) (nor_gl 1k) | Dimitrios Savva | CC0 | 2026-12-28 | 512×512 に縮小 |
| `textures/terrain/rubble/roughness.jpg` | [Poly Haven: Gray Rocks](https://polyhaven.com/a/gray_rocks) (rough 1k) | Dimitrios Savva | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |
| `textures/terrain/rubble/ao.jpg` | [Poly Haven: Gray Rocks](https://polyhaven.com/a/gray_rocks) (ao 1k) | Dimitrios Savva | CC0 | 2026-12-28 | 512×512 に縮小・グレースケール |

## 生成した素材

`tools/godot/gen-terrain-textures.py` が作る 128×128 の明暗の模様 (乱数の種は固定)。このリポジトリのほかのファイルと同じ扱い。

| ファイル |
|---|
| `textures/terrain/ash.png` |
| `textures/terrain/asphalt.png` |
| `textures/terrain/basalt.png` |
| `textures/terrain/brick.png` |
| `textures/terrain/concrete.png` |
| `textures/terrain/dirt.png` |
| `textures/terrain/door.png` |
| `textures/terrain/floor.png` |
| `textures/terrain/glass.png` |
| `textures/terrain/grass.png` |
| `textures/terrain/ice.png` |
| `textures/terrain/liquid.png` |
| `textures/terrain/mossy_rock.png` |
| `textures/terrain/organic.png` |
| `textures/terrain/permanent.png` |
| `textures/terrain/plaster.png` |
| `textures/terrain/rubble.png` |
| `textures/terrain/sand.png` |
| `textures/terrain/snow.png` |
| `textures/terrain/stairs_down.png` |
| `textures/terrain/stairs_up.png` |
| `textures/terrain/tree.png` |
| `textures/terrain/vein.png` |
| `textures/terrain/wall.png` |
| `textures/terrain/wood_wall.png` |
