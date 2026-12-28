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

| ファイル | 入手元 | 作者 | ライセンス | 取得日 | 加工 |
|---|---|---|---|---|---|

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
