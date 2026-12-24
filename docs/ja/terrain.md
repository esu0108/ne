# terrain — 地形(ハイトマップ、CDLOD)

地形(ハイトマップ)。高さの格子をゲームスレッドで作って書き換え、描画スレッドの GPU のバッファへ変わったタイルだけを送る。描くのは CDLOD(Strugar 2010)。

- **作る・書き換える**: `height_field` がセルの角ごとの地面の高さと水面の高さ(海・湖・川。水面が地面より高い所が水の中)を持つ。`modify()` で書き換えると、変わったタイル(32 × 32 セル)を記録する。
- **LOD**: `lod_tree` がノードごとの高さの最小・最大を持ち、視点からの距離で LOD を選ぶ(`select()`)。どの LOD のノードも同じ 32 × 32 の格子で描き、LOD の範囲の終わりで次の LOD の形に寄せる(継ぎ目に隙間ができない)。
- **調べる・編集する**: `raycast()` で地形を指す(描くのと同じ三角形)。`apply_brush()` で盛る・掘る・平らにする・ならす、`level_area()` で長方形を決まった高さにして縁をなじませる(建物の敷地など)。
- **塗る**: `terrain_material` のレイヤー(テクスチャと、高さ・傾き・水辺のルール)。重みの大きい 2 つを読んで混ぜる。`app::terrain_module::set_material()` で渡す。
- **描く**: 描画の機能 `ne.terrain`(opaque。GBuffer に描き足す)、`ne.terrain_grass`(opaque。草)、`ne.terrain_shadows`(after_opaque。平行光源のカスケードに描き足す)、`ne.terrain_water`(after_lighting。水面)、`ne.terrain_waterfalls`(after_lighting。滝)、`ne.terrain_canopy`(after_opaque。森の中の空の光を減らす)。ゲームが `register_features()` で登録し、レンダーパイプライン(.nrp)に並べる。
- アプリでは `app::terrain_module` が `height_field` と `gpu_terrain` を持ち、変更を描画スレッドへ渡す(描かないフレームがあっても失わない)。
- **植物**: `foliage_set` に木などを全部並べ(1 本ごとのエンティティは作らない)、`ne.foliage`(opaque)・`ne.foliage_shadows`(after_opaque)が毎フレーム GPU でカリングして、種類・LOD ごとに間接描画する。アプリでは `app::foliage_module`。
- 地形はシーンのファイルに入らない(ゲームが作る)。保存の形式と物理の形(Jolt の HeightFieldShape)は後で足す。

```cpp
// ゲームの runtime_desc
desc.features = []( ne::render::feature_registry& registry ) {
    ne::app::register_builtin_features( registry );
    ne::terrain::register_features( registry );
};
desc.modules.push_back( &ne::app::terrain_module::type );

// プレイを始めるとき
ne::terrain::height_field& field = rt.module<ne::app::terrain_module>().field();
field = ne::terrain::height_field( { .cells_x = 5120, .cells_z = 5120, .spacing = 2.0f } );   // 10 km 四方
field.modify( field.bounds(), []( ne::u32 x, ne::u32 z, float& h ) { h = /* 高さ */; } );
```

```
# .nrp
opaque         terrain         ne.terrain             # ne.gbuffer の後
opaque         grass           ne.terrain_grass       # ne.terrain の後(grass_look の enabled で生やす)
after_opaque   terrain_shadows ne.terrain_shadows     # ne.directional_shadows の後
after_opaque   canopy          ne.terrain_canopy      # ne.gtao の後、ne.lighting の前
after_lighting water           ne.terrain_water       # ne.atmosphere の前(水面にも空気遠近が掛かる)
after_lighting waterfalls      ne.terrain_waterfalls  # ne.terrain_water の後、ne.atmosphere の前
opaque         foliage         ne.foliage             # ne.gbuffer の後(植物)
after_opaque   foliage_shadows ne.foliage_shadows     # ne.directional_shadows の後
```

## ヘッダー

- [`ne/terrain/height_field.h`](#ne-terrain-height_field-h) — 高さの格子と、変わったタイルの記録
- [`ne/terrain/lod_tree.h`](#ne-terrain-lod_tree-h) — LOD(CDLOD)の木と LOD の選び方
- [`ne/terrain/material.h`](#ne-terrain-material-h) — マテリアルのレイヤーと塗り分けのルール
- [`ne/terrain/cell_paint.h`](#ne-terrain-cell_paint-h) — マスごとの塗り(道など)
- [`ne/terrain/raycast.h`](#ne-terrain-raycast-h) — 地形へのレイキャスト
- [`ne/terrain/brush.h`](#ne-terrain-brush-h) — 編集のブラシと、範囲を決まった高さにする操作
- [`ne/terrain/gpu_terrain.h`](#ne-terrain-gpu_terrain-h) — 描画スレッドの地形(GPU の高さのバッファ)と、ビューに入れる terrain_view
- [`ne/terrain/far_layer.h`](#ne-terrain-far_layer-h) — 遠景の層のデータ(高さと水、森などの覆い)
- [`ne/terrain/foliage.h`](#ne-terrain-foliage-h) — 植物(木など)の並び、GPU のバッファ、ビューに入れる foliage_view
- [`ne/terrain/render_features.h`](#ne-terrain-render_features-h) — 描画の機能 ne.terrain・ne.terrain_shadows・ne.foliage など
- [`ne/app/terrain_module.h`](app.md) — 地形のモジュール
- [`ne/app/foliage_module.h`](app.md) — 植物のモジュール

<a id="ne-terrain-height_field-h"></a>

## `ne/terrain/height_field.h`

- `height_field_desc`: セルの数(x, z)、サンプルの間隔(メートル)、サンプル (0, 0) のワールドの位置、岸の作り方 `shore`。サンプルの数はセルの数 + 1。
- `height_field`: 高さ(float。x が先)。`sample()`(範囲の外は端の値)、`height_at()`(双線形)、`normal_at()`、`modify( rect, fn )`、`set()`、`assign()`。
  `take_changes()` は前に呼んでから変わったもの(`reset` = 作り直した、`tiles` = 変わったタイル)。タイルの境目のサンプルは両隣のタイルに入る。
- `tile_cells` = 32(変更を記録し、描画が転送する単位。LOD の一番細かいノードの大きさ)。
- 水面: `water()`・`water_sample()`・`wet()`、`modify_water()`・`assign_water()`・`assign( heights, water )`(両方を入れ替える。描く水面を 1 回で作る)。
  水面が地面より高いサンプルが水の中。書くのは水の中のサンプルだけでよい(水が無い所は `no_water`。地面より低ければどの値でも水は無い)。
- 描く水面: `surface()`・`surface_sample()`、`water_at()`(双線形)、`water_depth_at()`。書いた水面からエンジンが作る、どのサンプルにも値のある水面。
  水の中は書いた水面のまま、水の外は一番近い水の中のサンプルの水面を、地面の下へ沈めながら `shore_settings::range`(既定 24 m)まで延ばす
  (すぐ外で `min_depth` 0.5 m 下、range で `max_depth` 4 m 下。その先も max_depth 下)。水面と地面の交わりが岸の線になり、サンプルの格子の段々が出ない。
  地面か水面を書き換えると周り range までを作り直し、値の変わったタイルも記録する。描画(`ne.terrain_water`、水辺のレイヤー)はこれをそのまま双線形で読む。
- `shape_water( ground, water, out, samples_x, samples_z, spacing, settings, rect )`: 描く水面を作る関数(height_field が使う)。粗い格子で地形を作るとき、細かい格子へ水面を補間する前にも使える。

<a id="ne-terrain-lod_tree-h"></a>

## `ne/terrain/lod_tree.h`

- `lod_settings`: `detail_distance`(LOD 0 を使う距離。LOD が 1 つ粗くなるごとに 2 倍。既定 256 m)、`morph_ratio`(範囲の終わりの、次の LOD の形に寄せる幅の割合。既定 0.35)。
- `lod_range_of( settings, level )`: LOD の寄せ始める距離と寄せ終わる距離。
- `lod_tree`: `rebuild( field )`、`update( field, tiles )`(変わったタイルとその先祖だけ)、`select( query, out )`。`copy_tops( out )` は全部のノードの一番高い所を LOD 0 から順に並べ、`first_node( level )` はその中の LOD ごとの最初の番号。
  `lod_query` は LOD を選ぶ位置(メインのカメラ)と視錐台。影のパスは位置をメインのカメラのまま、視錐台だけをカスケードにする。
- `lod_node`: ワールドの x, z の角、一辺(メートル)、LOD。
- 水: `has_water()` はノードに水の中のサンプルがあるか。`height_range()` の最大には描く水面も入る。`lod_query::water` なら水のあるノードだけを選ぶ(水面を描く)。
- 穴: `lod_query::hole_min`・`hole_max`(遠景の層で、内側の層が描く長方形)。穴の縁より内側に収まるノードは選ばない。縁に触れるノードは選ぶ(縁の内側の三角形がスカートになる)。

<a id="ne-terrain-material-h"></a>

## `ne/terrain/material.h`

- `material_layer`: テクスチャ(albedo = base_color、normal = BC5、orm = AO・roughness・metallic。無いものは tint の色・平ら・roughness の値)、`tile_size`(1 回繰り返す長さ)、`normal_strength`、`specular`(反射率。0.5 で F0 = 4%。orm には無いのでレイヤーごと。苔や落ち葉のような面は低く。斜めの照り返しも一緒に下がる)、ルール(`height_min`〜`height_max` と `height_blend`、`slope_min`〜`slope_max` と `slope_blend`、`shore_height`(描く水面からこの高さまで。負ならなし。`shore_settings::max_depth` より小さく切る))、`strength`、`patches`(0〜1。重みを 9 m の模様のまだらにする割合。傾きの決まりだけだと、どの丘も同じ幅の帯で取り巻く)、`regular`(石畳・板など並びのある模様。繰り返しを崩す読み方をやめて、そのまま読む)、`triplanar`(急な所で軸から投影。法線の向きの 4 乗の割合のうち大きい 2 方向だけを、一番小さい割合を引いてつなぎ目なく読む。biplanar)。 草・土・岩の塗り分け(レイヤーの傾きの決まり・覆い・草の地面の色・草)は同じ傾き(`terrain_rule_slope`: 周り半径 3 m の高さの差の傾きに `slope_noise` の揺らし)を使う。その点の法線を使うと、角ばった急な面の角で境目が多角形になる。ただし崖の面そのもの(周りでならすと緩く出る)のため、レイヤーはその点の傾き − 0.1 も見て、草の地面と草はその点の傾き 0.45〜0.6 で消える。草の地面は下のレイヤーの法線の凹凸と岩の模様(`rock_look`)も消す。
- `terrain_material`: レイヤー(`max_material_layers` = 12 まで。0 番目は下地)、`variation_scale`・`variation`(境目を大きな模様で揺らす)、`sharpness`(2 つを混ぜる重みの鋭さ)、`slope_noise`(傾きを場所ごとに ± この値だけ揺らす。23 m から 6 m の模様と、縁をぎざぎざにする 4 m からの模様)、`covers`(覆いごとのレイヤーと空の光を減らす割合。`cover_layer`)、`wet`(`wet_look`: 水の中と描く水面から `height` メートル上までの地面を、どのレイヤーも濡れた色にする。基本色に `darkening` × `tint`、粗さを `roughness` へ。水面の近くほど強い)、`shore_noise`(水辺のレイヤーの `shore_height` を場所ごとに ± この割合だけ揺らす。7 m と 2.6 m の模様で、どのレイヤーも同じ模様。帯の幅が不ぞろいになる)。
- シェーダー(`terrain_material.hlsli`): ピクセルごとに全レイヤーの重みを求め、大きい 2 つだけを読む。繰り返しが目立たないよう、約 4 分の 1 の大きさの模様と混ぜ、さらに繰り返しの格子を崩す(`ne/texture_untile.hlsli`: 六角形のタイルごとに uv を乱数でずらし、点を囲む 3 つの六角形の読み方を真ん中ほど強く混ぜる。割合の小さい読み方は読まない。triplanar は割合の小さい投影も読まない)。どのレイヤーを読むかはピクセルごとに違うので、ミップは `SampleGrad`(ワールドの位置の ddx・ddy)で決める。法線はテクスチャの法線を地形の法線に足す(UDN)。
- レイヤーが 0 なら `terrain_look` の色で塗る。

<a id="ne-terrain-raycast-h"></a>

## `ne/terrain/raycast.h`

- `raycast( field, tree, origin, direction, max_distance )` → `std::optional<terrain_hit>`(位置、上向きの法線、距離、セル)。描くときと同じ三角形(セルごとに 2 つ、LOD 0 の形)に当てる。下から当たる面も数える。
- `lod_tree` の高さの最小・最大で当たらないノードを飛ばし、近いノードから順に調べ、タイルの中はセルを DDA でたどる。
- `tree` は `field` の変更を反映していること。`app::terrain_module::tree()` は、前に呼んでから書き換えたタイルだけを反映して返す。
- 画面の点からの光線は `scene::screen_ray()`(`ne/scene/camera.h`)。

<a id="ne-terrain-brush-h"></a>

## `ne/terrain/brush.h`

- `brush`: 中心、半径、`falloff`(縁から内側へ強さを上げる幅の割合)、強さ、`brush_mode`(raise・lower はメートル / 秒、flatten・smooth は 1 秒あたりに近づく割合)、flatten の高さ。
- `apply_brush( field, brush, delta_time )`: delta_time 秒ぶん当てる。smooth は書き換える前の値の 3 × 3 の平均に近づける。`brush::mask` は場所ごとに強さに掛ける値(0〜1。0 の所は変えない。建物の敷地を守るのに使う)。
- `level_area( field, min, max, height, blend )`: ワールドの長方形を height にし、外側 blend メートルで元の高さへ滑らかにつなぐ。
- どれも `height_field::modify()` で書くので、変わったタイルが描画と LOD の木に届く。書き換えた範囲(サンプル)を返す。

<a id="ne-terrain-cell_paint-h"></a>

## `ne/terrain/cell_paint.h`

- `cell_paint`: マスの格子(`cell_paint_desc`: マスの数、一辺 `cell_size`、原点 `origin`)の各マスに 1 バイトの値を持つ。0 は塗らない、1 以上は `terrain_material` のレイヤーの番号 + 1(`ne.terrain` がそのマスをそのレイヤーだけで塗る。マスの縁ではっきり分かれる)。道・畑・区画などに使う。
- `get( x, z )`・`set( x, z, value )`(範囲の外は 0・何もしない)。行は 4 バイトの倍数に詰める(`row_pitch()`。GPU のバッファと同じ並び)。
- `take_changes()`: 前に呼んでから変わった行(作り直したなら `reset`)。`app::terrain_module` が描画へ送る。塗るレイヤーはルールの重みを 0 にしておく(`strength = 0`)と、塗ったマスにだけ出る。

<a id="ne-terrain-gpu_terrain-h"></a>

## `ne/terrain/gpu_terrain.h`

- `gpu_terrain`(描画スレッド): `reset()`(全部を入れ替える。copy キューで転送)、`update( patches, tree )`(書き換えたタイル。次に `import()` したグラフの最初のパスで送る。1 フレームに 256 タイルまで)、`import( graph )`。
  マスの塗りは `reset_cells()`(全部)・`update_cells()`(変わった行)・`import_cells( graph )`。`reset()` は高さだけを入れ替え、`clear()` は両方を消す。
- `changes()`(`change_log`): 地面の見た目が読むもの(高さ・マスの塗り・覆い)の、GPU へ送った書き換え(ワールドの x, z の長方形)と入れ替えの記録。読む側がそれぞれ番号を持ち、`since( cursor, out )` で前に読んだ後の分を受け取る(全部入れ替えた・読まない間に 4096 件を越えたときは false = 全部)。`ne.terrain` の見た目をためたページが、変わった所だけを作り直すのに使う。
- `import_node_tops( graph )`: LOD の木のノードごとの一番高い所(`lod_tree::copy_tops()` の並びの float)。木が変われば、変わった所だけを送る。水面の反射が、何も無い所を飛ばすのに使う。
- 高さのバッファはサンプルごとに float2(地面、描く水面)。`copy_patch()` で field の長方形をコピーする。
- 覆い(`reset_cover( index, … )`・`update_cover( index, … )`・`import_cover( graph, index )`。`max_covers` = 6 枚): マスごとの 0〜255 の重み(森の地面・苔など)。格子がマスの格子と同じときだけ使う(`has_cover( index )`)。`ne.terrain` は覆い 0・1・2 の順に `terrain_material::covers[ i ]` のレイヤーを、マスの真ん中の値を双線形で混ぜた重みで重ね(急な所は覆わない。`cover_layer::rules` なら代わりにそのレイヤーの決まり(高さ・傾き・水辺)の重みを掛ける。川の近くのマスの水辺だけの河原など)、`occlusion` の割合だけ空の光(AO)を減らす(森の中の暗さ)。`ne.terrain_grass` は覆い 0 の所の草を茂みの模様(大きさ `grass_look::cover_patch_size`、茂る面積はおよそ `cover_density`)の中だけに生やし、覆い i(1 以降)の所は重み × `grass_look::bare[ i ]` の割合で生やさない(苔の森など)。`ne.foliage` は `foliage_look::shade_cover`・`moss_cover` の覆いを読む。 覆いのレイヤー(`cover_layer`)の `far_color`・`far_amount` を使うと、`ne.terrain` はカメラからの距離 `far_start` から `far_end` までで、覆いの所をその色に寄せる(遠くの森は木の間から地面が見えず、樹冠の色の面に見える。60 m の模様で明るさを揺らす)。
- マスの格子(`set_cell_grid()`・`cell_grid()`): 塗り・覆い・樹冠は、この格子と同じ格子のときだけ使う。`app::terrain_module` は、本体の地形は塗りの格子、遠景の層は覆い 0 の格子にする。
- 樹冠の高さ(`reset_canopy( … )`・`update_canopy( … )`・`import_canopy( graph )`): マスごとの樹冠の上端の、地面からの高さ(`canopy_unit` = 0.25 m 単位。0 は樹冠が無い)。格子がマスの格子と同じときだけ使う(`has_canopy()`)。`ne.terrain_canopy` が読む。ゲームは `terrain_module::canopy()` に入れる。
- `terrain_view`: ビューの parameters に入れる(`app::terrain_module` が入れる)。`gpu_terrain`、`lod_settings`、`terrain_look`(仮の見た目: 海面の高さ、雪の高さ、岩にする傾き、色)、`water_look`(吸収、散乱、粗さ、波の高さ・波長・速さ、屈折のずれ)、`grass_look`(草を生やすか、根元と先の色、高さ、幅、一番内側の輪の格子の間隔と半径、輪の数、消す範囲、密度、生やす傾き・水面からの高さ・高さの上限、風、株の葉の数と広がり、曲がり、風下へ寝かせる強さ、突風、色と背丈のムラ、枯れ葉、草の生える所の地面を草の色にする強さ)、`terrain_overlay`。
- 遠景の層(`terrain_view::far`・`far_count`、`terrain_far_layer`。`max_far_layers` = 4): 本体の地形の外を粗い格子で描く層(内側から)。層ごとに `gpu_terrain`、穴(`hole_min`・`hole_max`: 1 つ内側の層の範囲)、`lod_scale`(LOD の距離の倍率。層の間隔 / 本体の地形の間隔。画面での三角形の大きさがそろう)。`ne.terrain` が地面を、`ne.terrain_water` が水面(height_field の描く水面)を、本体の地形の後に同じパスで描く。穴の縁と中の頂点は内側の層の高さのバッファから高さを読み(層の格子の原点を頂点の間隔の倍数にそろえれば、縁の頂点は内側の層の頂点と同じ位置・同じ高さになり、境目に隙間ができない)、中の頂点はさらに頂点の間隔 × `terrain_view::skirt_slope`(既定 0.02)だけ沈める(縁から内側へわずかに下がるスカート。カメラのすぐ近くなどで残る隙間を、地面とほぼ同じ高さの面でふさぐ。カメラは穴の中にいる前提)。頂点が全部穴の中の三角形は描かない。水面は穴の中を描かない。覆い 0(`far_layer_source::cover`。森の密度など)があれば、本体の地形と同じく覆いのレイヤーと遠くの色(`far_color`)で塗る。遠景の層のマスの格子は覆い 0 の格子(塗りは無い)。影・草・マスの塗り・覆い 1・2・水の計算は無い。植物(`ne.foliage`)は、高さのある範囲(本体の地形)の外では地面に沿わせない。
- `terrain_overlay`: 地形に重ねて描くもの(`ne.terrain` が地面の色に、`ne.terrain_grass` が草の色に混ぜる。水の中には描かない)。線は描く点の x, z で決めるので、長い草の上にも同じ線が見える(草を縦に切る面として)。
  - `grid`: マスの一辺・線の通る点・色・濃さ・線の太さ(画面のピクセル。遠くでも細くならない)、描く範囲(focus から radius まで。0 ならどこでも。内側 fade の割合で薄くする)、`min_cell_pixels`(マスが画面でこれより小さく見える所では消え、その 2 倍で元の濃さ。既定 12)。
  - `highlights`: 4 つまでの長方形(ワールドの x, z)・色・中を塗る濃さ・縁の線の濃さと太さ(ピクセル)。`visible` のものを描く。カーソルのマス、敷地、引く道(L 字なら 2 つ)に使う。

<a id="ne-terrain-far_layer-h"></a>

## `ne/terrain/far_layer.h`

- `far_layer_source`: 遠景の層のデータ(`app::terrain_module::set_far_layers()` に内側から渡す)。`field`(高さと水。描く水面は `surface()`)と `cover`(覆い 0。森の密度など。無ければ空。格子は自由)。描き方は `gpu_terrain.h` の遠景の層。
- `far_layer_aligned_spacing( inner, layer )`: 遠景の層の頂点が、内側の層の範囲の縁(層の境目)で内側の層の頂点と同じ位置に来る一番大きな頂点の間隔(層の間隔の 2 の累乗倍。そろわなければ 0)。条件は、間隔の比が 2 の累乗で、縁と原点の差・内側の層の大きさが頂点の間隔の 2 倍の倍数(形を寄せる偶数・奇数もそろう)。`set_far_layers()` は、カメラが本体の地形にいるときに境目で使う LOD の頂点の間隔(内側の層の対角線の距離まで。カメラの高さは数えない)までそろっていなければ、ログに警告を出す。

<a id="ne-terrain-foliage-h"></a>

## `ne/terrain/foliage.h`

- `foliage_instance`: 1 本(根元の位置、y 軸の回転、一様な倍率(1/32 刻み、8 まで。0 なら描かない)、種類)。GPU の形は 16 バイト(`pack_foliage()`)。800 万本まで。
- `foliage_set`(ゲームスレッド): `assign( instances, chunk_starts )` で全部を入れ替え、塊(地図のタイルなど)ごとに `modify_chunk()` で書き換える(数は変えない。消すのは倍率 0)。`take_changes()` が全部の入れ替えか、書き換えた塊を返す。
- `foliage_kind`: LOD(`foliage_lod`: メッシュと使い始める距離、スロットごとのマテリアル。マテリアルが空ならメッシュの既定)、描く距離の上限、その手前で消す幅の割合、影を落とすか。LOD が 1 つならメッシュの LOD(誤差と `lod_settings::pixel_error`)、2 つ以上なら LOD ごとのメッシュ(近くは枝と葉の板、遠くは絵の板など)を距離(倍率に比例)で選ぶ。合わせて 8 つまで。`ground_follow`(メートル。0 なら使わない)は根・倒木・岩など地面をはうものを斜面に沿わせる: 頂点を、その真下の地面と根元の地面の高さの差だけ上下させる(根元の高さで全部、`ground_follow` × 倍率の高さで 0。法線と接線も斜面に合わせて曲げる。地形が無ければ沿わせない)。境界球の半径は min( 半径, 3 × `ground_follow` ) × `ground_slope` だけ大きくする(沿わせる部分が根元から横に 3 × `ground_follow` くらいまで、傾き `ground_slope`(既定 1)までなら収まる。崖に置くものは大きく)。`triplanar`(メートル。0 ならメッシュの UV)を正にすると、テクスチャをワールドの位置の軸からの投影(割合の大きい 2 方向)で読み、法線の向きで混ぜる(地形の triplanar のレイヤーと同じ読み方なので、同じテクスチャなら地形とつながって見える。斜面に沿わせて伸びた面もテクスチャが伸びない)。`terrain_overlay` を true にすると、地形の重ねて描くもの(グリッドと強調)も描く(斜面を覆う崖の岩などで、地形が隠れてもグリッドが見える)。
- マテリアルがアルファで抜くか両面のサブメッシュ(葉の板)は、裏も描くパイプラインでアルファで抜き(影も)、風で震わせる。
- `foliage_look`: LOD を混ぜる幅、影、1 本ごとの色のばらつき(`color_variation`。番号の乱数で明るさと黄み・青みを変える)、風(`wind`・`wind_direction`。木全体を高さの 2 乗でしならせ、葉の板を細かく震わせる。前のフレームの時刻でも形を求めてモーションベクトルにする)、地形の覆い(`shade_cover`・`shade`: その覆いが 1 の所では根元ほど空の光を減らし、樹冠の上は減らさない。`moss_cover`・`moss_color`・`moss_height`: その覆いの重みで、葉の板でない面(幹・岩など)の根元から `moss_height` × 倍率まで、上向きの面ほどまだらに苔の色にする)。 遠くの木は `far_grow` で大きくする(カメラからの距離 `grow_start` から `grow_end` までで 1 + far_grow 倍まで。遠景の板どうしが重なり、間から地面が見えない。カリングの境界の球と影も同じ)。
- `gpu_foliage`(描画スレッド): `reset( instances, chunk_starts )`・`update( patch )`(次の `import()` で送る)。`foliage_view` をビューの parameters に入れる(`app::foliage_module` が入れる。マテリアルの無い LOD はメッシュの既定をモジュールが読む)。`kinds_revision` は種類か読み込みの具合が変わるたびに進み、描画の機能はそのときだけ種類の表を作り直して GPU のバッファに残す。

<a id="ne-terrain-render_features-h"></a>

## `ne/terrain/render_features.h`

- `ne.terrain`(opaque): `ne.gbuffer` の後に、GBuffer・scene_depth・scene_color・motion_vectors へ地形を描き足す(`ne/render/slots.h` の「描き足し」)。パラメータ `show_lod`(LOD ごとの色)、`depth_prepass`(既定でオン)、`virtual_texture`(既定でオン)・`show_vt`・`vt_budget`・`vt_refresh`・`vt_slots`(アトラスの一辺の枠の数。既定 0 で画面の大きさから決める: ピクセルの 3.5 倍のテクセル。4K で 43 × 43 枠)。 見た目をためたページ(RVT。プリパスの後の GBuffer だけ): 地面の見た目のうち位置だけで決まる部分(マテリアル・岩・塗り分け・覆いの重み・草地の材料。`terrain_ground_texel.hlsli`)を、カメラを中心にしたクリップマップのページ(レベル 0 のテクセル 4 mm から 2 倍ずつ 14 レベル、レベルごとに 64 × 64 ページの表、ページは 128 テクセル、アトラスの枠の数は画面の大きさから)にためて使い回す。GBuffer は 1 ピクセルの大きさでレベルを選んでページを読み(隣の 2 レベルを混ぜる)、見る向き・距離・時間で変わる部分(草原の見え方・突風・地面の絵・遠くの森の色)だけを毎フレーム足す。置いていないページは粗いレベルで代わりに描き、どのレベルも無ければ毎ピクセル求める。要るページは、読む 2 つのレベルは全ピクセルが毎フレーム(同じ wave の同じページは 1 つにまとめる)要求し、その上の粗いレベルは GBuffer の後に `terrain_vt.parents` が親をたどって要求し(粗いレベルをいつも置いておき、カメラを急に引いても 2〜4 倍粗いだけのページで代わりに描く)、`terrain_vt.mark`・`victims`・`assign` が使われなくなった枠を当て(粗いレベルから、1 フレーム `vt_budget` ページまで)、`terrain_vt.bake` が作る(CPU に読み戻さない)。ためる値の決まりが変わったときと、高さ・覆いを全部入れ替えたときは全部作り直す。高さ・マスの塗り・覆いを送った所(`gpu_terrain::changes()`)にかかるページは、すぐ同じ枠のまま作り直し(作るまでは前の中身を読む)、水際が見た目に出るだけ動いた水のタイル(前に知らせてから水面が 2 mm か、水際までの距離が 10 cm。`gpu_shallow_water::shore_moved_since()`)にかかるページは、1 フレーム `vt_refresh`(既定 8)ページずつ順に作り直す(`terrain_vt.invalidate`。書き換えた所は 32 m のタイルで測り、周りも読むので 16 m 広げる)。決まりは `interop/terrain_virtual_texture.h`。 デプスプリパス(`ne.terrain`・`ne.foliage` のパラメータ `depth_prepass`): opaque のどの GBuffer のパスよりも先に、同じ頂点シェーダーで深度だけを描き(gpu.depth・foliage.depth)、GBuffer は深度が等しいピクセルだけを描く。木に隠れた地面と草、手前の地面に隠れた奥の地面をシェーディングしない。草はプリパスを描かない(カリングが、プリパスの深度に隠れた株を捨てる)。 草の生える所(`grass_look` の決まりと同じ。傾きだけは max_slope の 1.6 倍まで薄れながら続く)の地面は、`grass_look::ground` の強さで草の平均の色にする(草と同じ色のムラと突風の明るさ。草の下の隙間と、草の輪が終わった先の遠くも草原に見える)。色は葉の間の陰も含めた平均(草より暗い)。 急な所は `terrain_material::rock`(`rock_look`)で、地形の形から色を変える(周りの高さとの差で、尾根は明るく、谷筋は暗く。高さに沿った地層の縞。傾き slope_start〜slope_end で効かせる)。`detail_amount` を使うと、近くの岩肌も作る(花崗岩の崖のように、空間に固定した節理(縦の 2 組と斜めの 1 組の平らな割れ目)で岩を細長い板に割る。板ごとに奥行きと面の向きが違い、高い板の縁は丸く落ち、低い板は陰になる。縦の割れ目の間隔 joint_spacing の板と、その 3 倍の大きな板。面の上はゆるい凹凸(細かいざらつきはテクスチャの法線)、色は縦の雨の筋。画面で細かすぎる所では消す)。
- `ne.terrain_grass`(opaque): `ne.terrain` の後に、カメラの周りの輪ごとに草の株を GBuffer に描き足す。輪 k は格子(株)の間隔 spacing × 2^k、範囲は radius × 2^( k − 1 ) から radius × 2^k まで、外の輪ほど葉の形を簡単にして数を増やす(`engine/src/terrain/grass_rings.cpp`。決まりは `interop/terrain.h` の `terrain_grass_ring_*`): 葉 1 枚の節は輪ごとに半分(4 → 2)、節が 1 つになる輪から先は葉の束(根元から扇に開く三角形 1 つを、ピクセルシェーダーが根元から伸びる何本かの細い葉に切り抜く。1 ピクセルの 2 倍より細い葉は作らない)。株 1 つの頂点の数は輪 2 つで半分で、形を簡単にして浮いた頂点は葉の数に回す。葉の幅は、葉の量(葉の面積 ÷ 地面の面積)が輪 1 つごとに 2 の `terrain_grass_amount_power` 乗(約 0.71 倍)になるように決める(高い視点でも地面が葉で覆われて見える)。輪の外側の半分で株を乱数で間引き(消さずに縮める)、外の端で次の輪の葉の量にそろえる(輪の境目が段に見えない)。画面の上で葉が覆う割合は `tools/scripts/grass_coverage.py` で確かめる。輪の境目は半径の ±10%(`terrain_grass_ring_overlap`)重ね、内の輪の株が縮み外の輪の株が育つ(カメラが動いてもポッピングしない)。外の輪は株の葉を散らす範囲も間隔に合わせて広げる(葉が房に固まらず、遠くが点々にならない)。格子は間隔の倍数にそろえるので、カメラが動いても草は動かない。まずカリング(gpu.grass_cull。`terrain_grass_cull_cs`)が格子の点(株)ごとに 1 回だけ生やすかを判定し(マスの塗り(道など)・描く水面の近く・急な所・高い所と、点ごとの乱数で density を越えた点には生やさない)、画面の外の株と、先に描いた深度(デプスプリパスの木と地形)に隠れた株を捨て(株の葉が届く球を囲む箱の一番手前の深度を、scene_depth の一番奥の深度のピラミッド gpu.grass_occlusion と比べる。パラメータ `occlusion`、既定でオン)、残った株を詰めて書き、輪ごとの間接描画の数を数える。頂点シェーダーは SV_InstanceID(選んだ株)と SV_VertexID(株の中の葉と、葉 1 枚の頂点。`terrain_grass::leaf_vertices()`)から葉を作るだけ(株を判定し直さない)。葉は株の中(clump_radius)に散らした根元から、葉ごとの乱数の向きへ倒れる細長い弧(節は輪ごと。根元で傾き、先へ curl だけ弓なりに曲がる)。lodging でいつもの風下へ寝かせ、風下へ gust_speed で流れる、風に直角に長い帯の突風の模様(大きさ gust_size)の所は gust だけさらに倒れ、小さく揺れる。背丈と色は大きさ patch_size の模様でムラにし(patch_color を patch_amount の強さで)、dry の割合の葉は枯れ葉の色。カメラからの距離が一番内側の輪の 2 倍(2 × radius)より遠い株は、描く範囲の 3/4 までで、遠いほど低くし、地面の草原の色(`ne.terrain` と同じ)に寄せ、根元の暗さを消す(疎らで太い株が点々と浮かない)。葉の法線は radius の半分から 2.5 倍までで地面の向きにそろえ、根元の暗い色も消す(寝た葉の面が日を背にして暗い筋に見えない)。地面になじませた葉は地面(葉の間の陰を含めた平均)より明るい。一番外の輪の fade から先で低くして消す。シェーディングは subsurface(`terrain_grass.hlsl`)。影は落とさない。どの距離でも葉は地面を覆いきれない(半分ほど)ので、草の生える所の地面(`ne.terrain`。`grass_look::ground`)には上から見た葉の絵(`grass_look::ground_texture`)を掛ける: 色は草原の色のまま、絵の「平均の色に対する明暗と色合いの違い」だけを、`ground_texture_size` とその約 3 倍・8 倍の大きさで向きを変えて重ねる(1 つの大きさだと、離れたときに mip で平らな色になる。`terrain_ground.hlsli` の `grass_ground_picture()`)。`grass_look::vigor_cover` に覆いの番号を入れると、その覆いを草の育ち具合(0 = 乾いてやせた所、128 = ふつう、255 = 湿って肥えた所)として読み、葉の背丈(`vigor_height`)、葉と地面の色(`vigor_dry_tint`・`vigor_wet_tint`)、枯れ葉の割合(`vigor_dry_leaves`)を変える。覆いの無い層はふつうの所として描く。
- `ne.terrain_shadows`(after_opaque): `ne.directional_shadows` の後に、`slots::directional_shadow_views`(カスケードの行列とバイアス。CPU の値のスロット)を読んで、カスケードごとに深度を描き足す。
- `ne.terrain_canopy`(after_opaque): 樹冠による空の遮り。植物は環境マップ・DDGI・レイの反射に入らないので、そのままでは森の中も開けた空に照らされ、明るい空が映り込む。森の密度の覆い(`terrain_module::cover( cover )`)と、マスごとの樹冠の上端の高さ(`terrain_module::canopy()`。無ければ height で一定)から、点の上にある葉の中を通る長さ = clamp(樹冠の上端 − 点の地面からの高さ, 0, depth) を求め、遮り = strength × (1 − e^(−density × 森の密度 × 長さ))(Beer-Lambert)を `ambient_occlusion` に (1 − 遮り) として掛ける(無ければ作る。大きさは ambient_occlusion と同じ)。樹冠の上の葉はほとんど遮られず、中に入るほど、地面に近いほど暗い。ライティングは AO を環境光のディフューズとスペキュラに掛けるので、両方が減る。パラメータ: strength(既定 0.8)・density(0.25 /m)・depth(10 m)・height(22 m)・fade_start・fade_end(カメラからの距離。遠くは遮りを弱めて 0 に。遠くからは日の当たる樹冠の上の面が見えるので。既定は 0 で弱めない)・cover(0)。木を切ったマスの覆いを 0 にすれば、そこは空が見える。
- `ne.terrain_water`(after_lighting): 水のあるノードだけを、同じ格子で描く水面の高さで描く(水の外の描く水面は地面の下なので、深度テストで隠れる)。水の計算(`terrain_view::simulation`)があれば、描く水面は計算の水深から作り(`terrain_common.hlsli`。水の中は地面 + 水深、水の外は周り 8 サンプルの水面を地面の下へ下げて延ばす)、計算が持つタイルのノードも描く。水を描く前の scene_color をコピーして読み、水の中の景色(通る長さで吸収し、散った光を足し、波でずらす)と、映り込み(環境光。`ne.atmosphere` の sky_lighting があれば空)・太陽の照り返し(GGX)を Fresnel で混ぜて scene_color に書く。深度とモーションベクトルも書く。水の計算があれば、波の模様を計算の流れ(東・南の面の流量 ÷ 水深)に乗せて流す。流し方はフローマップの方法で、1.6 秒ずらしては戻す 2 つの組を半周期ずらして重ねる(時刻 × 速さでずらし続けると、速さが場所で違う所ほど模様が伸び縮みし続ける)。波の育ち: 波の表は広い水で風の波が育ちきった形で、場所ごとに減らす。風の波は水際までの距離の覆い(`water_look::fetch_cover`。吹送距離の目安)で長い波から消し(一番育つ波長 ∝ 距離^0.66。JONSWAP。`fetch_full` で全部。細い川・池は細かいさざ波だけ)、流れの乱れのさざ波は流れが摩擦で失う力(ρ g n² |v|³ / h^(1/3))が `ripple_power_start`〜`ripple_power_end` で短い波(波長 2π v² / g まで)を立てる(淵の遅い所は静かで空が映り、速い所は細かく波立つ)。瀬: 同じ力が `foam_power_start`〜`foam_power_end` で 0 から `rapids` へ、波を荒くし、流れに乗せた泡を `foam_color` で出す。水の計算が無ければ泡は描かない。ほぼ垂直な水面(滝の上端の急な所)は描かない(`ne.terrain_waterfalls` が覆う)。映り込み(パラメータ reflections。既定でオン): 水面の深度を半分の解像度で描き、平らな鏡の反射を半分の解像度で求めて時間方向にためる(`terrain_water_reflections.hlsl`)。画面内(水を描く前の scene_color と深度のピラミッド `ne/render/depth_pyramid.h`)で探し、見つからなければ地形の高さ(本体と遠景の層。森は `water_look::reflection_canopy_cover` の密度 × `reflection_canopy_height` だけ高い面)を `reflection_distance` までたどり(LOD の木のノードごとの一番高い所より上は、ノードごと飛ばす。`interop/height_trace.h`)、当たった地面はマテリアルのレイヤーの平均の色と覆いの色に太陽と空の光を当てる。外れた所は空の映り込み。水面のシェーダーは、波で曲がった反射の向きの先(当たった距離)を水面で折り返した点の画面の位置で読む。粗い水面ほど空の映り込みへ寄せる。反射と時間方向の結果はジッターなしの画面のレイで持つ(TAA のジッターで像が震えない)。水面のモーションベクトルは、そのピクセルの明るさのうち映り込みと照り返しの割合だけ、像(視線を当たった距離だけ延ばした鏡の向こうの点)の動きに寄せる(カメラを動かしても TAA が映り込みを正しい所から読む)。パラメータ debug(調べるための表示): off・normal(法線)・depth(深さ。1 m で白、0 は赤)・below(水の中の景色だけ)・reflection(映り込みと照り返しだけ)・flow(計算の流れの向きと速さ。赤緑、4 m/s で全部。青は瀬の泡)。
- `ne.terrain_waterfalls`(after_lighting): 水の計算(`terrain_view::simulation`)が見つけた滝(`gpu_shallow_water::falls()`。`waterfall`: 滝の上端の水面の真ん中・落ちる向き・幅・落差・`run`)を、scene_color に不透明度を掛けた色で重ねて描く(深度は読むだけ。頂点のバッファなし。水の計算が無ければ描かない)。落差が `large_height` 以上の滝は細かく(12 × 32 の四角の幕を奥と手前に 2 枚、滝つぼの泡の四角、しぶきの板 16 枚)、それより低い落ち込み(沢の淵の間など)は粗く(6 × 8 の幕 1 枚、しぶき 4 枚)、2 回のドローで描く。落差 / カメラからの距離が `min_angle` より小さい滝は描かない(低い落ち込みは数が多いので近くだけになる)。低いほど膨らみ・滝つぼの泡・しぶきを小さく薄くする。幕は、`run` が正なら急な岩肌を滑り落ちる滝で、上端から run メートル先の落ちた所まで岩肌に沿ってまっすぐ下り、膨らみは小さく、法線は斜面に垂直。`run` が 0 なら宙を落ち、上端から放物線で前へ飛び(落差 × `throw_distance`、0.5〜4 m)、真ん中が膨らみ、下ほど広がって揺れる。模様は上端からの時間で流す(下ほど加速して見える): 縦に長い筋・太い房・尾を引く白い泡のかたまり。上端のすぐ下は滑らかに透けた水(映り込み)、その下で白く砕け、下ほど房に分かれて隙間が開き、縁はぎざぎざ。筋から法線を作り、濡れたつやと日を透かす光。日の光は平行光源のカスケードの影(slots::directional_shadow・shadow_cascades。無ければ影なし)を受ける。滝つぼは外へ広がる泡の輪と下流へ流れる泡のレース、しぶきは落ちた所の低く濃いしぶきと高く上る薄い霧(もこもこした縁)。地形の水面のほぼ垂直な所(滝の段)は ne.terrain_water が描かない。光は太陽(回り込む)と空の光。見た目は `terrain_view::falls`(`waterfall_look`)。
- `ne.foliage`(opaque): 植物を、塊(`gpu_foliage::chunks()`。根元を囲む球)ごとに CPU で距離・視錐台からふるい、残った塊の植物だけを compute でカリングする(`foliage_cull.hlsl`。1 本ずつ距離・視錐台・隠れているか・LOD を決め、種類と LOD の組ごとに数える → 組ごとの可視リストの先頭と間接描画の引数 → 可視リストに書く)。LOD は「メッシュの誤差 × 画面の倍率(lod_settings::pixel_error)× 倍率」の距離から使い、次の LOD の手前 `lod_band` の幅で 2 つの LOD を、`max_distance` の手前で消える所をディザで混ぜる(ポッピングしない)。不透明のサブメッシュと葉の板(アルファで抜く・両面)をパイプラインを分け、インデックスバッファごとに、LOD とサブメッシュごとのコマンドを ExecuteIndirect で描く(`foliage.hlsl`。マテリアルはスロットごとの `shader::material`)。先に描いた深度(地形と、シーンの建物など)に隠れた物は描かない: デプスプリパスの前に、境界球を囲む箱の一番手前の深度を、その時点の scene_depth の一番奥の深度のピラミッド(foliage.occlusion)と比べる(`ne/occlusion.hlsli`。パラメータ `occlusion`、既定でオン。影には使わない)。
- `ne.foliage_shadows`(after_opaque): 同じカリングをカスケードごとに(影がカメラに見えている所へ届かない物も捨てる。`render::shadow_cascade::receivers`。LOD はメインのカメラで選び `lod_settings::shadow_offset` を足す。ディザなし)して深度を描き足す。
- 1 つのノードは 32 × 32 の四角(6144 頂点)。頂点シェーダーが SV_VertexID から格子を作り、高さのバッファを読む(`terrain.hlsl`・`terrain_water.hlsl`。共通は `terrain_common.hlsli`、地面の見た目(塗り分けの傾き・草の地面の色・ノイズと、その調整の値)は `terrain_ground.hlsli`、急な所の岩は `terrain_rock.hlsli`、位置だけで決まる部分と見る向き・距離・時間で変わる部分の分け方は `terrain_ground_texel.hlsli`)。法線はピクセルごとに高さから求める。
