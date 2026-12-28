# Godot 3D: 地形とダンジョンの棚卸し

<!-- tools/godot/terrain-inventory.py が生成する。手で書き換えないこと -->

[#10051](https://github.com/deskull-m/bakabakaband/issues/10051) の段階 0。3D 表示で地形とダンジョンごとの見た目を作るときの目安にする表。
定義を変えたら `python3 tools/godot/terrain-inventory.py` で作り直す。

## ダンジョン

ダンジョンは 34 個。★ は #10051 で最初に作るダンジョン。
「雰囲気のフラグ」は Godot に届くもの (`get_dungeon_catalog()` の traits)。
タグの無いダンジョンは `visuals.jsonc` の `by_dungeon` で個別の見た目を書けない (全体の定義で描く)。

| ID | タグ | 名前 | 床の地形 | 壁の地形 | 外壁 / 内壁 | 川・湖 | 雰囲気のフラグ |
|---|---|---|---|---|---|---|---|
| 0 | `WILDERNESS` | 荒野 | `FLOOR` 100.0% | `FLOOR` 100.0% | `FLOOR` / `FLOOR` |  |  |
| 1 | ★ `ANGBAND` | 鉄獄 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `LAVA_RIVER` `ACID_RIVER` `POISONOUS_RIVER` `LAKE_WATER` `LAKE_LAVA` `LAKE_RUBBLE` `LAKE_TREE` `LAKE_ACID` `LAKE_POISONOUS` | `CAVERN` `ARENA` `DESTROY` `GLASS_ROOM` `CURTAIN` |
| 2 | `YEEK_CAVE` | イークの洞穴 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` |  |  |
| 3 | `MORIA` | モリア | `DIRT` 70.0% / `GRASS` 30.0% | `GRANITE` 70.0% / `MOUNTAIN_WALL` 30.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `LAKE_TREE` | `CAVE` `CAVERN` `DESTROY` |
| 4 | (タグなし) | 迷宮 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` |  | `ARTIFICIAL` `MAZE` |
| 5 | `DRAGONS_LAIR` | 竜の住みか | `DIRT` 100.0% | `GRANITE` 90.0% / `DARK_PIT` 10.0% | `GRANITE` / `GRANITE` | `LAVA_RIVER` `ACID_RIVER` `POISONOUS_RIVER` `LAKE_LAVA` `LAKE_RUBBLE` `LAKE_TREE` `LAKE_ACID` `LAKE_POISONOUS` | `CAVE` `CAVERN` `DESTROY` |
| 6 | `GRAVEYARD` | 墓地 | `FLOOR` 85.0% / `SHALLOW_WATER` 15.0% | `GRANITE` 75.0% / `DARK_PIT` 25.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `POISONOUS_RIVER` `LAKE_WATER` `LAKE_RUBBLE` `LAKE_POISONOUS` | `ARENA` `DESTROY` |
| 7 | ★ `FOREST` | 森 | `GRASS` 85.0% / `FLOWER` 5.0% / `SHALLOW_WATER` 10.0% | `TREE` 80.0% / `GRANITE` 1.0% / `LARGE_TREE` 19.0% | `BRAKE` / `TREE` | `WATER_RIVER` | `NO_DOORS` |
| 8 | ★ `VOLCANO` | 火山 | `DIRT` 40.0% / `SHALLOW_LAVA` 40.0% / `DEEP_LAVA` 20.0% | `GRANITE` 90.0% / `DARK_PIT` 10.0% | `GRANITE` / `GRANITE` | `LAVA_RIVER` `LAKE_LAVA` | `CAVE` `CAVERN` `DESTROY` |
| 9 | `HELL` | 地獄 | `SHALLOW_LAVA` 80.0% / `DEEP_LAVA` 20.0% | `DEEP_LAVA` 80.0% / `DARK_PIT` 20.0% | `GRANITE` / `DEEP_LAVA` | `LAVA_RIVER` `LAKE_LAVA` | `CAVERN` |
| 10 | `HEAVEN` | 天界 | `FLOOR` 100.0% | `SKY` 80.0% / `CLOUD` 20.0% | `PERMANENT` / `GRANITE` | `WATER_RIVER` | `GLASS_ROOM` |
| 11 | `NUMENOR` | ヌメノール | `FLOOR` 80.0% / `SHALLOW_WATER` 20.0% | `DEEP_WATER` 80.0% / `SHALLOW_WATER` 10.0% / `GRANITE` 10.0% | `GRANITE` / `DEEP_WATER` | `WATER_RIVER` `LAKE_WATER` | `DESTROY` |
| 12 | `CASTLE` | 城 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` | `ARTIFICIAL` `ARENA` `NO_CAVE` `GLASS_ROOM` `CURTAIN` |
| 13 | `RLYEH` | ルルイエ | `FLOOR` 50.0% / `SHALLOW_WATER` 30.0% / `DEEP_WATER` 20.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `ACID_RIVER` `POISONOUS_RIVER` `LAKE_WATER` `LAKE_ACID` `LAKE_POISONOUS` | `ARENA` |
| 14 | `MOUNTAIN` | 山 | `GRASS` 100.0% | `MOUNTAIN_WALL` 100.0% | `MOUNTAIN_WALL` / `GRANITE` | `WATER_RIVER` | `CAVE` `CAVERN` `NO_DOORS` |
| 15 | `MINE` | 金鉱 | `FLOOR` 100.0% | `GRANITE` 60.0% / `MAGMA_TREASURE` 20.0% / `QUARTZ_TREASURE` 20.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `LAVA_RIVER` `ACID_RIVER` `LAKE_ACID` | `CAVE` `CAVERN` `DESTROY` |
| 16 | `ANTI_MAGIC_CAVE` | 反魔法の洞窟 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `LAVA_RIVER` `LAKE_WATER` `LAKE_LAVA` `LAKE_RUBBLE` `LAKE_TREE` | `CAVERN` `ARENA` `DESTROY` `NO_MAGIC` |
| 17 | `ANTI_MELEE_CAVE` | 反攻撃の洞窟 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `LAVA_RIVER` `LAKE_WATER` `LAKE_LAVA` `LAKE_RUBBLE` `LAKE_TREE` | `CAVERN` `ARENA` `DESTROY` `GLASS_ROOM` `NO_MELEE` |
| 18 | `CHAMELEON_CAVE` | カメレオン洞 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `LAVA_RIVER` `LAKE_WATER` `LAKE_LAVA` `LAKE_RUBBLE` `LAKE_TREE` | `CAVERN` `ARENA` `DESTROY` |
| 19 | `DARK_CAVE` | 暗闇の洞窟 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `LAVA_RIVER` `ACID_RIVER` `POISONOUS_RIVER` `LAKE_WATER` `LAKE_LAVA` `LAKE_RUBBLE` `LAKE_TREE` `LAKE_ACID` `LAKE_POISONOUS` | `DARKNESS` `CAVERN` `ARENA` `DESTROY` `GLASS_ROOM` |
| 20 | ★ `GLASS_CASTLE` | ガラスの城 | `GLASS_FLOOR` 100.0% | `GLASS_WALL` 100.0% | `GLASS_WALL` / `GLASS_WALL` | `WATER_RIVER` | `ARTIFICIAL` `ARENA` `NO_CAVE` `GLASS_ROOM` `GLASS_DOOR` `CURTAIN` |
| 21 | `SHIMOKITAZAWA` | 下北沢 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` |  | `ARTIFICIAL` `NO_CAVE` `GLASS_ROOM` `CURTAIN` |
| 22 | `YURI_HEAVEN` | 百合天国☆ | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` |  | `ARTIFICIAL` `ARENA` `NO_CAVE` `GLASS_ROOM` `CURTAIN` |
| 23 | `VOID_TERRITORY` | 虚空領域 | `FLOOR` 90.9% / `ANTI_MAGIC_FLOOR` 4.5% / `ANTI_MELEE_FLOOR` 4.5% | `VOID_ZONE` 100.0% | `VOID_ZONE` / `VOID_ZONE` |  | `CAVERN` `NO_ROOM` `DESTROY` |
| 24 | `HOLY_GRAIL_DUNGEON` | 聖杯の迷宮 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` |  | `ARTIFICIAL` `ARENA` `NO_CAVE` `GLASS_ROOM` `CURTAIN` |
| 25 | `STP_FARM` | ソープロ農場 | `DIRT` 100.0% | `VEGITABLE_FIELD` 100.0% | `VEGITABLE_FIELD` / `VEGITABLE_FIELD` | `WATER_RIVER` `LAVA_RIVER` `LAKE_WATER` `LAKE_LAVA` `LAKE_RUBBLE` `LAKE_TREE` | `ALWAYS_LIGHT` `CAVERN` `ARENA` `NO_ROOM` `DESTROY` `NO_MAGIC` `NO_MELEE` |
| 26 | `DARK_RING` | ア ナ ル 鉄獄 | `ORGANIC_FLOOR` 97.1% / `TENTACLE_BATH` 2.9% | `ORGANIC_WALL` 100.0% | `ORGANIC_WALL` / `ORGANIC_WALL` | `ACID_RIVER` `POISONOUS_RIVER` `LAKE_ACID` `LAKE_POISONOUS` | `DARKNESS` `CAVERN` `ARENA` `DESTROY` |
| 27 | `DESERT` | 砂漠 | `DIRT` 100.0% | `DIRT` 100.0% | `DIRT` / `DIRT` | `WATER_RIVER` | `ALWAYS_LIGHT` `NO_ROOM` `NO_DOORS` |
| 28 | ★ `SNOW_FIELD` | 雪原 | `SNOW_FIELD` 100.0% | `SNOW_MOUNTAIN` 20.0% / `ICE_PILLAR` 40.0% / `ICE_WALL` 40.0% | `SNOW_FIELD` / `SNOW_FIELD` | `WATER_RIVER` | `ALWAYS_LIGHT` `NO_ROOM` `NO_DOORS` |
| 29 | `GOLAN_HQ` | GOLAN本部 | `ASPHALT` 100.0% | `CONCRETE` 100.0% | `CONCRETE` / `CONCRETE` | `WATER_RIVER` | `ALWAYS_LIGHT` `ARTIFICIAL` `ARENA` `NO_CAVE` `GLASS_ROOM` `CURTAIN` |
| 30 | `TOWER_OF_DRUAGA` | ドルアーガの塔 | `FLOOR` 100.0% | `GRANITE` 100.0% | `GRANITE` / `GRANITE` |  | `ARTIFICIAL` `MAZE` |
| 31 | `MINE_OF_MORIYA` | モリヤの鉱山 | `FLOOR` 100.0% | `GRANITE` 84.0% / `MAGMA_TREASURE` 8.0% / `QUARTZ_TREASURE` 8.0% | `GRANITE` / `GRANITE` | `WATER_RIVER` `LAVA_RIVER` `ACID_RIVER` `LAKE_ACID` | `CAVE` `CAVERN` `DESTROY` |
| 32 | `PUYOPUYO_HELL` | ぷよぷよ地獄 | `FLOOR` 100.0% | `GRANITE` 90.0% / `MAGMA_TREASURE` 5.0% / `QUARTZ_TREASURE` 5.0% | `GRANITE` / `GRANITE` |  | `CAVE` `CAVERN` |
| 33 | `VOD` | 腐れ谷 | `SHALLOW_POISONOUS_PUDDLE` 27.3% / `DEEP_POISONOUS_PUDDLE` 9.1% / `FLOOR` 63.6% | `GRANITE` 80.0% / `DARK_PIT` 20.0% | `GRANITE` / `DEEP_POISONOUS_PUDDLE` | `POISONOUS_RIVER` `LAKE_POISONOUS` | `CAVERN` |

## 地形

地形は 293 種類。形状は `classify_observed_terrain()` と同じ規則で決めている。
「見た目の出どころ」は `godot_project/data/visuals.jsonc` の全体の定義 (場面の無いとき) のどれで決まるか。
見た目に関わる地形フラグのうち、ほとんどの地形が持つ `LOS` / `MOVE` / `PROJECTION` / `TUNNEL` は表から省いた。

### 分類ごとの数

| 分類 | 地形の数 | by_tag | by_flag | by_shape | 文字 |
|---|---|---|---|---|---|
| 壁 | 47 | 10 | 10 | 27 | 0 |
| 床 | 35 | 3 | 2 | 30 | 0 |
| 液体 | 17 | 0 | 17 | 0 | 0 |
| 植物 | 8 | 2 | 0 | 6 | 0 |
| 扉 | 82 | 0 | 0 | 82 | 0 |
| 階段 | 12 | 0 | 0 | 12 | 0 |
| 店・入口 | 0 | 0 | 0 | 0 | 0 |
| 罠 | 29 | 0 | 0 | 29 | 0 |
| その他 | 63 | 1 | 4 | 58 | 0 |
| 計 | 293 | 16 | 33 | 244 | 0 |

### 見た目に関わる地形フラグの数

| フラグ | 地形の数 |
|---|---|
| `LOS` | 199 |
| `MOVE` | 178 |
| `PROJECTION` | 178 |
| `TUNNEL` | 108 |
| `STONE` | 90 |
| `DOOR` | 82 |
| `PERMANENT` | 74 |
| `GLOW` | 53 |
| `WALL` | 47 |
| `FLOOR` | 45 |
| `BLDG` | 33 |
| `TRAP` | 30 |
| `GLASS` | 28 |
| `HAS_ITEM` | 22 |
| `DEEP` | 14 |
| `SHALLOW` | 13 |
| `STAIRS` | 11 |
| `STORE` | 10 |
| `WATER` | 10 |
| `PATTERN` | 9 |
| `HAS_GOLD` | 8 |
| `PLANT` | 8 |
| `MAY_HAVE_GOLD` | 6 |
| `LAVA` | 5 |
| `TREE` | 4 |
| `DUNG_POOL` | 3 |
| `ACID_PUDDLE` | 2 |
| `COLD_PUDDLE` | 2 |
| `ELEC_PUDDLE` | 2 |
| `ENTRANCE` | 2 |
| `ICE` | 2 |
| `MOUNTAIN` | 2 |
| `POISON_PUDDLE` | 2 |
| `SHAFT` | 2 |
| `ANTI_MAGIC` | 1 |
| `ANTI_MELEE` | 1 |
| `CHAOS_TAINTED` | 1 |
| `MIRROR` | 1 |
| `PLASMA` | 1 |
| `PORTAL` | 1 |
| `QUEST_ENTER` | 1 |
| `QUEST_EXIT` | 1 |
| `RAILWAY` | 1 |
| `SPIDER_SILK_NET` | 1 |
| `TENTACLE` | 1 |
| `THORN` | 1 |
| `TOWN` | 1 |
| `VOID` | 1 |

### 壁 (47)

| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |
|---|---|---|---|---|---|
| 50 | `MAGMA_VEIN` | 溶岩の鉱脈 | WALL | `WALL` `STONE` `MAY_HAVE_GOLD` | by_tag |
| 51 | `QUARTZ_VEIN` | 石英の鉱脈 | WALL | `WALL` `STONE` `MAY_HAVE_GOLD` | by_tag |
| 52 | `MAGMA_HIDDEN` | 溶岩の鉱脈(隠された財宝を含有) | WALL | `WALL` `STONE` `HAS_GOLD` | by_shape |
| 53 | `QUARTZ_HIDDEN` | 石英の鉱脈(隠された財宝を含有) | WALL | `WALL` `STONE` `HAS_GOLD` | by_shape |
| 54 | `MAGMA_TREASURE` | 財宝を含有した溶岩の鉱脈 | WALL | `WALL` `STONE` `HAS_GOLD` | by_tag |
| 55 | `QUARTZ_TREASURE` | 財宝を含有した石英の鉱脈 | WALL | `WALL` `STONE` `HAS_GOLD` | by_tag |
| 56 | `GRANITE` | 花崗岩の壁 | WALL | `WALL` `STONE` | by_shape |
| 57 | `GRANITE_INNER` | 花崗岩の壁 | WALL | `WALL` `STONE` | by_shape |
| 58 | `GRANITE_OUTER` | 花崗岩の壁 | WALL | `WALL` `STONE` | by_shape |
| 59 | `GRANITE_SOLID` | 花崗岩の壁 | WALL | `WALL` `STONE` | by_shape |
| 60 | `PERMANENT` | 永久岩の壁 | WALL | `WALL` `PERMANENT` | by_tag |
| 61 | `PERMANENT_INNER` | 永久岩の壁 | WALL | `WALL` `PERMANENT` | by_tag |
| 62 | `PERMANENT_OUTER` | 永久岩の壁 | WALL | `WALL` `PERMANENT` | by_tag |
| 63 | `PERMANENT_SOLID` | 永久岩の壁 | WALL | `WALL` `PERMANENT` | by_tag |
| 97 | `MOUNTAIN` | 山脈 | WALL | `WALL` `PERMANENT` `MOUNTAIN` | by_flag (MOUNTAIN) |
| 98 | `MOUNTAIN_WALL` | 山脈(壁) | WALL | `WALL` `PERMANENT` | by_shape |
| 218 | `GLASS_WALL` | ガラスの壁 | WALL | `WALL` `GLASS` `STONE` | by_flag (GLASS+WALL) |
| 219 | `PERMANENT_GLASS_WALL` | 永久ガラスの壁 | WALL | `WALL` `PERMANENT` `GLASS` | by_flag (GLASS+WALL) |
| 223 | `MAGMA_VEIN_ON_SHALLOW_WATER` | 溶岩の鉱脈 | WALL | `WALL` `STONE` `MAY_HAVE_GOLD` | by_shape |
| 224 | `QUARTZ_VEIN_ON_SHALLOW_WATER` | 石英の鉱脈 | WALL | `WALL` `STONE` `MAY_HAVE_GOLD` | by_shape |
| 225 | `GRANITE_ON_SHALLOW_WATER` | 花崗岩の壁 | WALL | `WALL` `STONE` | by_shape |
| 226 | `GLASS_WALL_ON_SHALLOW_WATER` | ガラスの壁 | WALL | `WALL` `GLASS` `STONE` | by_flag (GLASS+WALL) |
| 244 | `MARBLE_PILLER` | 大理石の柱 | WALL | `WALL` `STONE` | by_shape |
| 249 | `STEEL_WALL` | 鋼鉄の壁 | WALL | `WALL` `STONE` | by_shape |
| 250 | `ORGANIC_WALL` | 生体壁 | WALL | `WALL` | by_shape |
| 253 | `IRON_BARS` | 鉄格子 | WALL | `WALL` `STONE` | by_shape |
| 264 | `STEEL_COLUMN` | 鉄骨柱 | WALL | `WALL` `STONE` | by_shape |
| 265 | `BLICK_MANSONRY_WALL` | レンガの壁 | WALL | `WALL` `STONE` | by_tag |
| 271 | `WOOD_FENCE` | 木の柵 | WALL | `WALL` `STONE` | by_shape |
| 273 | `GLASS_PILLER` | ガラスの柱 | WALL | `WALL` `GLASS` `STONE` | by_flag (GLASS+WALL) |
| 291 | `WIRE_MESH_FENCE` | 金網の柵 | WALL | `WALL` `STONE` | by_shape |
| 305 | `WOOD_WALL` | 木板の壁 | WALL | `WALL` `STONE` | by_tag |
| 306 | `CONCRETE` | コンクリートの壁 | WALL | `WALL` `STONE` | by_shape |
| 315 | `CRYSTAL_WALL` | 水晶の壁 | WALL | `WALL` `GLASS` `STONE` | by_flag (GLASS+WALL) |
| 316 | `CRYSTAL_PILLAR` | 水晶の柱 | WALL | `WALL` `GLASS` `STONE` | by_flag (GLASS+WALL) |
| 317 | `TORII_PILLAR` | 鳥居の柱 | WALL | `WALL` `STONE` | by_shape |
| 326 | `STAINED_GLASS` | ステンドグラス | WALL | `WALL` `GLASS` `STONE` | by_flag (GLASS+WALL) |
| 328 | `DARKSTEEL_WALL` | ダークスティールの壁 | WALL | `WALL` | by_shape |
| 331 | `SNOW_MOUNTAIN` | 雪山 | WALL | `WALL` `PERMANENT` `MOUNTAIN` | by_flag (MOUNTAIN) |
| 333 | `MAGMA_VEIN_ON_DEEP_WATER` | 溶岩の鉱脈 | WALL | `WALL` `STONE` `MAY_HAVE_GOLD` | by_shape |
| 334 | `QUARTZ_VEIN_ON_DEEP_WATER` | 石英の鉱脈 | WALL | `WALL` `STONE` `MAY_HAVE_GOLD` | by_shape |
| 335 | `GRANITE_ON_DEEP_WATER` | 花崗岩の壁 | WALL | `WALL` `STONE` | by_shape |
| 336 | `GLASS_WALL_ON_DEEP_WATER` | ガラスの壁 | WALL | `WALL` `GLASS` `STONE` | by_flag (GLASS+WALL) |
| 341 | `QUARTZ_TREASURE_2` | 豊かな財宝を含有した石英の鉱脈 | WALL | `WALL` `STONE` `HAS_GOLD` | by_shape |
| 342 | `QUARTZ_TREASURE_3` | 莫大な財宝を含有した石英の鉱脈 | WALL | `WALL` `STONE` `HAS_GOLD` | by_shape |
| 343 | `QUARTZ_HIDDEN_2` | 石英の鉱脈(隠された豊かな財宝を含有) | WALL | `WALL` `STONE` `HAS_GOLD` | by_shape |
| 344 | `QUARTZ_HIDDEN_3` | 石英の鉱脈(隠された莫大な財宝を含有) | WALL | `WALL` `STONE` `HAS_GOLD` | by_shape |

### 床 (35)

| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |
|---|---|---|---|---|---|
| 1 | `FLOOR` | 床 | FLOOR | `FLOOR` | by_shape |
| 88 | `DIRT` | 砂地 | FLOOR | `FLOOR` | by_tag |
| 199 | `GLASS_FLOOR` | ガラスの床 | FLOOR | `FLOOR` `GLASS` | by_flag (GLASS+FLOOR) |
| 245 | `FLAGSTONE` | 敷石 | FLOOR | `FLOOR` | by_tag |
| 256 | `PARK_BENCH` | 公園のベンチ | FLOOR | `FLOOR` | by_shape |
| 257 | `URINAL` | 小便器 | FLOOR | `FLOOR` | by_shape |
| 258 | `JAPANESE_TOILET_BOWL` | 和式大便器 | FLOOR | `FLOOR` | by_shape |
| 259 | `WESTERN_TOILET_BOWL` | 洋式大便器 | FLOOR | `FLOOR` | by_shape |
| 266 | `THRONE` | 玉座 | FLOOR | `FLOOR` | by_shape |
| 274 | `TATAMI` | 畳 | FLOOR | `FLOOR` | by_shape |
| 277 | `BED` | 寝台 | FLOOR | `FLOOR` | by_shape |
| 283 | `TENT` | テント | FLOOR | `FLOOR` | by_shape |
| 284 | `STOPPED_BELT_CONVEYOR` | 止まったベルトコンベア | FLOOR | `FLOOR` | by_shape |
| 285 | `TABLE` | テーブル | FLOOR | `FLOOR` | by_shape |
| 287 | `RACK` | 拷問台 | FLOOR | `FLOOR` | by_shape |
| 289 | `RAIL` | レール | FLOOR | `FLOOR` | by_shape |
| 290 | `LONGMAI` | 龍脈 | FLOOR | `FLOOR` | by_shape |
| 292 | `ASH_PILE` | 灰の山 | FLOOR | `FLOOR` | by_shape |
| 293 | `VEGITABLE_FIELD` | 野菜畑 | FLOOR | `FLOOR` | by_shape |
| 295 | `THORN_FIELD` | 棘の山 | FLOOR | `FLOOR` `THORN` | by_shape |
| 299 | `PERMANENT_FLOOR` | 永久床 | FLOOR | `FLOOR` `PERMANENT` | by_shape |
| 300 | `WOOD_BRIDGE` | 木橋 | FLOOR | `FLOOR` | by_shape |
| 301 | `STONE_BRIDGE` | 石橋 | FLOOR | `FLOOR` | by_shape |
| 304 | `TENTACLE_BATH` | 触手風呂 | FLOOR | `FLOOR` `DEEP` `TENTACLE` | by_shape |
| 307 | `ASPHALT` | アスファルトの地面 | FLOOR | `FLOOR` | by_shape |
| 308 | `CORPSE_CARPET` | 屍の床 | FLOOR | `FLOOR` | by_shape |
| 309 | `SNOW_FIELD` | 雪原 | FLOOR | `FLOOR` | by_tag |
| 312 | `IRON_BRIDGE` | 鉄橋 | FLOOR | `FLOOR` | by_shape |
| 314 | `CRYSTAL_FLOOR` | 水晶の床 | FLOOR | `FLOOR` `GLASS` | by_flag (GLASS+FLOOR) |
| 323 | `RAILWAY` | 線路 | FLOOR | `FLOOR` `RAILWAY` | by_shape |
| 325 | `GAMING_DICK` | ゲーミングちんぽ | FLOOR | `FLOOR` `GLOW` `DEEP` | by_shape |
| 329 | `SKELTAL_WASTE` | 白骨めいた荒れ地 | FLOOR | `FLOOR` | by_shape |
| 330 | `BISMUTH_CRYSTAL_WASTE` | ビスマス結晶のような荒れ地 | FLOOR | `FLOOR` | by_shape |
| 345 | `ANTI_MAGIC_FLOOR` | 反魔法の床 | FLOOR | `FLOOR` `ANTI_MAGIC` | by_shape |
| 346 | `ANTI_MELEE_FLOOR` | 反攻撃の床 | FLOOR | `FLOOR` `ANTI_MELEE` | by_shape |

### 液体 (17)

| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |
|---|---|---|---|---|---|
| 83 | `DEEP_WATER` | 深い水 | LIQUID | `WATER` `DEEP` | by_flag (WATER+DEEP) |
| 84 | `SHALLOW_WATER` | 浅い水の流れ | LIQUID | `FLOOR` `WATER` `SHALLOW` | by_flag (WATER) |
| 85 | `DEEP_LAVA` | 深い溶岩溜り | LIQUID | `GLOW` `LAVA` `DEEP` | by_flag (LAVA+DEEP) |
| 86 | `SHALLOW_LAVA` | 浅い溶岩の流れ | LIQUID | `LAVA` `SHALLOW` | by_flag (LAVA) |
| 194 | `SWAMP` | 沼地 | LIQUID | `FLOOR` `WATER` `SHALLOW` | by_flag (WATER) |
| 233 | `DEEP_POISONOUS_PUDDLE` | 深い毒の沼 | LIQUID | `DEEP` `POISON_PUDDLE` | by_flag (POISON_PUDDLE) |
| 234 | `SHALLOW_POISONOUS_PUDDLE` | 浅い毒の沼 | LIQUID | `SHALLOW` `POISON_PUDDLE` | by_flag (POISON_PUDDLE) |
| 260 | `DEEP_SEWAGE_PUDDLE` | 深い下水溜まり | LIQUID | `WATER` `DEEP` | by_flag (WATER+DEEP) |
| 261 | `SHALLOW_SEWAGE_PUDDLE` | 浅い下水溜まり | LIQUID | `FLOOR` `WATER` `SHALLOW` | by_flag (WATER) |
| 268 | `BATHTUB` | バスタブ | LIQUID | `FLOOR` `WATER` `SHALLOW` | by_flag (WATER) |
| 269 | `FIREPLACE_ON_FIRE` | 火のついた暖炉 | LIQUID | `LAVA` `SHALLOW` | by_flag (LAVA) |
| 276 | `WELL` | 井戸 | LIQUID | `WATER` `DEEP` | by_flag (WATER+DEEP) |
| 280 | `BLAST_FURNACE` | 溶鉱炉 | LIQUID | `GLOW` `LAVA` `DEEP` | by_flag (LAVA+DEEP) |
| 294 | `PADDY_FIELD` | 水田 | LIQUID | `FLOOR` `WATER` `SHALLOW` | by_flag (WATER) |
| 296 | `DEEP_BLOOD_POND` | 深い血溜まり | LIQUID | `WATER` `DEEP` | by_flag (WATER+DEEP) |
| 297 | `SHALLOW_BLOOD_POND` | 浅い血溜まり | LIQUID | `FLOOR` `WATER` `SHALLOW` | by_flag (WATER) |
| 337 | `VOLCANIC_CRATER` | 噴火口 | LIQUID | `LAVA` | by_flag (LAVA) |

### 植物 (8)

| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |
|---|---|---|---|---|---|
| 89 | `GRASS` | 草地 | TREE | `FLOOR` `PLANT` | by_tag |
| 93 | `FLOWER` | 花 | TREE | `FLOOR` `PLANT` | by_tag |
| 94 | `BRAKE` | 草むら | TREE | `FLOOR` `PLANT` | by_shape |
| 96 | `TREE` | 木 | TREE | `TREE` `PLANT` | by_shape |
| 254 | `ORGANIC_FLOOR` | 生体の床 | TREE | `FLOOR` `PLANT` | by_shape |
| 262 | `LARGE_TREE` | 大木 | TREE | `TREE` `PLANT` | by_shape |
| 267 | `LARGE_MUSHROOM` | 巨大キノコ | TREE | `TREE` `PLANT` | by_shape |
| 275 | `PALM_TREE` | ヤシの木 | TREE | `TREE` `PLANT` | by_shape |

### 扉 (82)

| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |
|---|---|---|---|---|---|
| 4 | `OPEN_DOOR` | 開いたドア | DOOR_OPEN | `DOOR` | by_shape |
| 5 | `BROKEN_DOOR` | 壊れたドア | DOOR_OPEN | `DOOR` | by_shape |
| 32 | `CLOSED_DOOR` | ドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 33 | `LOCKED_DOOR_1` | 鍵のかかったドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 34 | `LOCKED_DOOR_2` | 鍵のかかったドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 35 | `LOCKED_DOOR_3` | 鍵のかかったドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 36 | `LOCKED_DOOR_4` | 鍵のかかったドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 37 | `LOCKED_DOOR_5` | 鍵のかかったドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 38 | `LOCKED_DOOR_6` | 鍵のかかったドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 39 | `LOCKED_DOOR_7` | 鍵のかかったドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 40 | `JAMMED_DOOR_0` | くさびが打たれたドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 41 | `JAMMED_DOOR_1` | くさびが打たれたドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 42 | `JAMMED_DOOR_2` | くさびが打たれたドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 43 | `JAMMED_DOOR_3` | くさびが打たれたドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 44 | `JAMMED_DOOR_4` | くさびが打たれたドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 45 | `JAMMED_DOOR_5` | くさびが打たれたドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 46 | `JAMMED_DOOR_6` | くさびが打たれたドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 47 | `JAMMED_DOOR_7` | くさびが打たれたドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 48 | `SECRET_DOOR` | 隠しドア | DOOR_CLOSED | `STONE` `DOOR` | by_shape |
| 74 | `GENERAL_STORE` | 雑貨屋 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 75 | `ARMOURY` | 防具屋 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 76 | `WEAPON_SMITHS` | 武器専門店 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 77 | `TEMPLE` | 寺院 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 78 | `ALCHEMY_SHOP` | 錬金術の店 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 79 | `MAGIC_SHOP` | 魔法の店 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 80 | `BLACK_MARKET` | ブラック・マーケット | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 81 | `HOME` | 我が家 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 82 | `BOOKSTORE` | 書店 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 95 | `MUSEUM` | 博物館 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `STORE` | by_shape |
| 128 | `BUILDING_0` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 129 | `BUILDING_1` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 130 | `BUILDING_2` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 131 | `BUILDING_3` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 132 | `BUILDING_4` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 133 | `BUILDING_5` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 134 | `BUILDING_6` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 135 | `BUILDING_7` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 136 | `BUILDING_8` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 137 | `BUILDING_9` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 138 | `BUILDING_10` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 139 | `BUILDING_11` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 140 | `BUILDING_12` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 141 | `BUILDING_13` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 142 | `BUILDING_14` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 143 | `BUILDING_15` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 144 | `BUILDING_16` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 145 | `BUILDING_17` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 146 | `BUILDING_18` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 147 | `BUILDING_19` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 148 | `BUILDING_20` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 149 | `BUILDING_21` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 150 | `BUILDING_22` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 151 | `BUILDING_23` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 152 | `BUILDING_24` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 153 | `BUILDING_25` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 154 | `BUILDING_26` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 155 | `BUILDING_27` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 156 | `BUILDING_28` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 157 | `BUILDING_29` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 158 | `BUILDING_30` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 159 | `BUILDING_31` | 建物 | DOOR_OPEN | `PERMANENT` `GLOW` `DOOR` `BLDG` | by_shape |
| 191 | `ARENA_GATE` | 入場門 | DOOR_OPEN | `PERMANENT` `DOOR` `BLDG` | by_shape |
| 200 | `OPEN_GLASS_DOOR` | 開いたガラスのドア | DOOR_OPEN | `GLASS` `DOOR` | by_shape |
| 201 | `BROKEN_GLASS_DOOR` | 壊れたガラスのドア | DOOR_OPEN | `GLASS` `DOOR` | by_shape |
| 202 | `CLOSED_GLASS_DOOR` | ガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 203 | `LOCKED_GLASS_DOOR_1` | 鍵のかかったガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 204 | `LOCKED_GLASS_DOOR_2` | 鍵のかかったガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 205 | `LOCKED_GLASS_DOOR_3` | 鍵のかかったガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 206 | `LOCKED_GLASS_DOOR_4` | 鍵のかかったガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 207 | `LOCKED_GLASS_DOOR_5` | 鍵のかかったガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 208 | `LOCKED_GLASS_DOOR_6` | 鍵のかかったガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 209 | `LOCKED_GLASS_DOOR_7` | 鍵のかかったガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 210 | `JAMMED_GLASS_DOOR_0` | くさびが打たれたガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 211 | `JAMMED_GLASS_DOOR_1` | くさびが打たれたガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 212 | `JAMMED_GLASS_DOOR_2` | くさびが打たれたガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 213 | `JAMMED_GLASS_DOOR_3` | くさびが打たれたガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 214 | `JAMMED_GLASS_DOOR_4` | くさびが打たれたガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 215 | `JAMMED_GLASS_DOOR_5` | くさびが打たれたガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 216 | `JAMMED_GLASS_DOOR_6` | くさびが打たれたガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 217 | `JAMMED_GLASS_DOOR_7` | くさびが打たれたガラスのドア | DOOR_CLOSED | `GLASS` `STONE` `DOOR` | by_shape |
| 220 | `OPEN_CURTAIN` | 開いたカーテン | DOOR_OPEN | `DOOR` | by_shape |
| 221 | `CLOSED_CURTAIN` | カーテン | DOOR_OPEN | `DOOR` | by_shape |

### 階段 (12)

| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |
|---|---|---|---|---|---|
| 6 | `UP_STAIR` | 上り階段 | STAIRS_UP | `PERMANENT` `STAIRS` | by_shape |
| 7 | `DOWN_STAIR` | 下り階段 | STAIRS_DOWN | `PERMANENT` `STAIRS` | by_shape |
| 8 | `QUEST_ENTER` | クエスト入口 | STAIRS_DOWN | `PERMANENT` `STAIRS` `QUEST_ENTER` | by_shape |
| 9 | `QUEST_EXIT` | クエスト出口 | STAIRS_UP | `PERMANENT` `STAIRS` `QUEST_EXIT` | by_shape |
| 10 | `QUEST_DOWN` | クエスト下り階段 | STAIRS_DOWN | `PERMANENT` `STAIRS` | by_shape |
| 11 | `QUEST_UP` | クエスト上がり階段 | STAIRS_UP | `PERMANENT` `STAIRS` | by_shape |
| 12 | `TOWN_EXIT` | 街の出口 | STAIRS_DOWN | `PERMANENT` `STAIRS` | by_shape |
| 13 | `SHAFT_UP` | 上り坑道 | STAIRS_UP | `PERMANENT` `STAIRS` `SHAFT` | by_shape |
| 14 | `SHAFT_DOWN` | 下り坑道 | STAIRS_DOWN | `PERMANENT` `STAIRS` `SHAFT` | by_shape |
| 16 | `TRAP_TRAPDOOR` | トラップ・ドア | STAIRS_DOWN | `TRAP` | by_shape |
| 193 | `ENTRANCE` | ダンジョンへの入口 | STAIRS_DOWN | `PERMANENT` `STAIRS` `ENTRANCE` | by_shape |
| 282 | `PORTAL` | 他ダンジョンへのポータル | STAIRS_DOWN | `PERMANENT` `STAIRS` `ENTRANCE` `PORTAL` | by_shape |

### 店・入口 (0)

| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |
|---|---|---|---|---|---|

### 罠 (29)

| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |
|---|---|---|---|---|---|
| 2 | `INVIS` | 隠れたトラップ | TRAP | `TRAP` | by_shape |
| 17 | `TRAP_PIT` | 落とし穴 | TRAP | `TRAP` | by_shape |
| 18 | `TRAP_SPIKED_PIT` | 落とし穴 | TRAP | `TRAP` | by_shape |
| 19 | `TRAP_POISON_PIT` | 落とし穴 | TRAP | `TRAP` | by_shape |
| 20 | `TRAP_TY_CURSE` | 邪悪なルーン | TRAP | `TRAP` | by_shape |
| 21 | `TRAP_TELEPORT` | 奇妙なルーン | TRAP | `TRAP` | by_shape |
| 22 | `TRAP_FIRE` | 焦げた場所 | TRAP | `TRAP` | by_shape |
| 23 | `TRAP_ACID` | 焦げた場所 | TRAP | `TRAP` | by_shape |
| 24 | `TRAP_SLOW` | ダーツ・トラップ | TRAP | `TRAP` | by_shape |
| 25 | `TRAP_LOSE_STR` | ダーツ・トラップ | TRAP | `TRAP` | by_shape |
| 26 | `TRAP_LOSE_DEX` | ダーツ・トラップ | TRAP | `TRAP` | by_shape |
| 27 | `TRAP_LOSE_CON` | ダーツ・トラップ | TRAP | `TRAP` | by_shape |
| 28 | `TRAP_BLIND` | ガス・トラップ | TRAP | `TRAP` | by_shape |
| 29 | `TRAP_CONFUSE` | ガス・トラップ | TRAP | `TRAP` | by_shape |
| 30 | `TRAP_POISON` | ガス・トラップ | TRAP | `TRAP` | by_shape |
| 31 | `TRAP_SLEEP` | ガス・トラップ | TRAP | `TRAP` | by_shape |
| 90 | `TRAP_TRAPS` | コンパクトルーン | TRAP | `TRAP` | by_shape |
| 91 | `TRAP_ALARM` | 警報装置 | TRAP | `TRAP` | by_shape |
| 92 | `TRAP_OPEN` | 開門スイッチ | TRAP | `TRAP` | by_shape |
| 197 | `TRAP_ARMAGEDDON` | ハルマゲドン・トラップ | TRAP | `TRAP` | by_shape |
| 198 | `TRAP_PIRANHA` | ピラニア・トラップ | TRAP | `TRAP` | by_shape |
| 239 | `TRAP_LAVA` | 溶岩トラップ | TRAP | `TRAP` | by_shape |
| 240 | `TRAP_DUNG_POOL` | 糞便トラップ | TRAP | `TRAP` | by_shape |
| 241 | `TRAP_FIRE_STORM` | 火炎嵐の罠 | TRAP | `TRAP` | by_shape |
| 242 | `TRAP_ICE_STORM` | 極寒嵐の罠 | TRAP | `TRAP` | by_shape |
| 243 | `TRAP_CHAOS_STORM` | 混沌嵐の罠 | TRAP | `TRAP` | by_shape |
| 298 | `TRAP_JUMP_VOID` | 虚空領域送りの罠 | TRAP | `TRAP` | by_shape |
| 327 | `TRAP_LAND_MINE` | 地雷 | TRAP | `TRAP` | by_shape |
| 340 | `TRAP_DESTRUCTION` | ＊破壊＊の罠 | TRAP | `TRAP` | by_shape |

### その他 (63)

| ID | タグ | 名前 | 形状 | 見た目に関わるフラグ | 見た目の出どころ |
|---|---|---|---|---|---|
| 0 | `NONE` | 未知の地形 | OTHER_OBSTACLE |  | by_shape |
| 3 | `RUNE_PROTECTION` | 守りのルーン | OTHER_PASSABLE |  | by_shape |
| 49 | `RUBBLE` | 岩石 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_tag |
| 64 | `RUNE_EXPLOSION` | 爆発ルーン | OTHER_PASSABLE |  | by_shape |
| 65 | `PATTERN_START` | パターン出発点 | OTHER_PASSABLE | `PERMANENT` `PATTERN` | by_shape |
| 66 | `PATTERN_1` | パターンの一部 | OTHER_PASSABLE | `PERMANENT` `PATTERN` | by_shape |
| 67 | `PATTERN_2` | パターンの一部 | OTHER_PASSABLE | `PERMANENT` `PATTERN` | by_shape |
| 68 | `PATTERN_3` | パターンの一部 | OTHER_PASSABLE | `PERMANENT` `PATTERN` | by_shape |
| 69 | `PATTERN_4` | パターンの一部 | OTHER_PASSABLE | `PERMANENT` `PATTERN` | by_shape |
| 70 | `PATTERN_END` | パターンの一部 | OTHER_PASSABLE | `PERMANENT` `PATTERN` | by_shape |
| 71 | `PATTERN_OLD` | パターンの一部(discharged) | OTHER_PASSABLE | `PERMANENT` `PATTERN` | by_shape |
| 72 | `PATTERN_EXIT` | パターン出口 | OTHER_PASSABLE | `PERMANENT` `PATTERN` | by_shape |
| 73 | `PATTERN_CORRUPTED` | 壊れたパターンの一部 | OTHER_PASSABLE | `PERMANENT` `PATTERN` | by_shape |
| 87 | `DARK_PIT` | 暗い穴 | OTHER_OBSTACLE |  | by_shape |
| 160 | `*FLOOR*` |  | OTHER_OBSTACLE |  | by_shape |
| 161 | `*WALL*` |  | OTHER_OBSTACLE |  | by_shape |
| 162 | `*INNER*` |  | OTHER_OBSTACLE |  | by_shape |
| 163 | `*OUTER*` |  | OTHER_OBSTACLE |  | by_shape |
| 164 | `*SOLID*` |  | OTHER_OBSTACLE |  | by_shape |
| 165 | `*STREAM1*` |  | OTHER_OBSTACLE |  | by_shape |
| 166 | `*STREAM2*` |  | OTHER_OBSTACLE |  | by_shape |
| 192 | `TOWN` | 街 | OTHER_PASSABLE | `PERMANENT` `TOWN` | by_shape |
| 195 | `MIRROR` | 鏡 | OTHER_PASSABLE | `MIRROR` | by_shape |
| 196 | `UNDETECTED` | 未知の地形 (未感知) | OTHER_OBSTACLE |  | by_shape |
| 222 | `RUBBLE_ON_SHALLOW_WATER` | 岩石 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 227 | `HEAVY_COLD_ZONE` | 極低温帯 | OTHER_PASSABLE | `DEEP` `COLD_PUDDLE` | by_shape |
| 228 | `COLD_ZONE` | 低温帯 | OTHER_PASSABLE | `SHALLOW` `COLD_PUDDLE` | by_shape |
| 229 | `HEAVY_ELECTRICAL_ZONE` | 高圧帯電帯 | OTHER_PASSABLE | `GLOW` `DEEP` `ELEC_PUDDLE` | by_shape |
| 230 | `ELECTRICAL_ZONE` | 帯電帯 | OTHER_PASSABLE | `SHALLOW` `ELEC_PUDDLE` | by_shape |
| 231 | `DEEP_ACID_PUDDLE` | 深い酸の沼 | OTHER_PASSABLE | `DEEP` `ACID_PUDDLE` | by_flag (ACID_PUDDLE) |
| 232 | `SHALLOW_ACID_PUDDLE` | 浅い酸の沼 | OTHER_PASSABLE | `SHALLOW` `ACID_PUDDLE` | by_flag (ACID_PUDDLE) |
| 235 | `CHAOS_TAINTED_ZONE` | 混沌汚染帯 | OTHER_PASSABLE | `CHAOS_TAINTED` | by_shape |
| 236 | `VOID_ZONE` | 虚空 | OTHER_PASSABLE | `VOID` | by_shape |
| 237 | `DEEP_DUNG_POOL` | 深い糞溜め | OTHER_PASSABLE | `DEEP` `DUNG_POOL` | by_shape |
| 238 | `SHALLOW_DUNG_POOL` | 浅い糞溜め | OTHER_PASSABLE | `SHALLOW` `DUNG_POOL` | by_shape |
| 246 | `GRAVESTONE` | 墓石 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 247 | `SKY` | 空中 | OTHER_OBSTACLE | `GLOW` | by_shape |
| 248 | `CLOUD` | 雲 | OTHER_OBSTACLE | `GLOW` | by_shape |
| 251 | `BAEBED_WIRE` | 有刺鉄線 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 252 | `ORCISH_TOTEM_POLE` | オークのトーテム柱 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 255 | `SPIDER_SILK_NET` | 蜘蛛糸の網 | OTHER_PASSABLE | `STONE` `HAS_ITEM` `SPIDER_SILK_NET` | by_shape |
| 263 | `INCUBATING_CAPSULE` | 培養カプセル | OTHER_PASSABLE |  | by_shape |
| 270 | `BIG_BARREL` | 大樽 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 272 | `DRUM_CAN` | ドラム缶 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 278 | `STRAW_BUNDLE` | 藁束 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 279 | `STONE_LANTERN` | 石灯篭 | OTHER_OBSTACLE | `GLOW` `STONE` `HAS_ITEM` | by_shape |
| 281 | `PLASMA_FLOW` | プラズマ流 | OTHER_PASSABLE | `GLOW` `PLASMA` | by_shape |
| 286 | `HEAP_OF_WRECKAGE` | 瓦礫の山 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 288 | `RUNE_HEALING` | 癒しのルーン | OTHER_PASSABLE |  | by_shape |
| 302 | `DESK` | 机 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 303 | `STERCORARY` | 肥溜め | OTHER_PASSABLE | `DEEP` `DUNG_POOL` | by_shape |
| 310 | `ICE_PILLAR` | 氷柱 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` `ICE` | by_flag (ICE) |
| 311 | `ICE_WALL` | 氷壁 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` `ICE` | by_flag (ICE) |
| 313 | `HUMAN_FACE_WALL` | 人面壁 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 318 | `OFFERTORY_BOX` | 賽銭箱 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 319 | `SNOW_MAN` | ゆきだるま | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 320 | `BONFIRE` | かがり火 | OTHER_OBSTACLE | `GLOW` `HAS_ITEM` | by_shape |
| 321 | `CAMP_ENCLOSURE` | 陣幕 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 322 | `COLORLESS_FOG` | 色のない霧 | OTHER_PASSABLE | `PERMANENT` | by_shape |
| 324 | `LAMPPOST` | 街灯 | OTHER_OBSTACLE | `GLOW` `HAS_ITEM` | by_shape |
| 332 | `RUBBLE_ON_DEEP_WATER` | 岩石 | OTHER_OBSTACLE | `STONE` `HAS_ITEM` | by_shape |
| 338 | `SUMMONING_CIRCLE` | 召喚陣 | OTHER_PASSABLE | `GLOW` | by_shape |
| 339 | `COLLAPSED_ORGANIC_WALL` | 崩れた生体壁 | OTHER_PASSABLE | `STONE` `HAS_ITEM` | by_shape |
