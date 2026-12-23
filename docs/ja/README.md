# ne リファレンス

[English](../en/README.md)

ne(C++20・Direct3D 12 のゲームエンジン)の公開ヘッダーの、クラスと関数のリファレンス。対象は次の公開ヘッダー。

- `engine/include/ne`
- `tools/cook/include/ne/cook`
- `tools/project/include/ne/project`

## モジュール

下の表は、依存の少ない順に並べている。

| モジュール | 内容 | ヘッダーのライブラリ |
| --- | --- | --- |
| [core](core.md) | 基本の型、`result<T>`、ハンドルとプール、UTF-8、ファイル、ログ | ne_core |
| [job](job.md) | ジョブシステム(enkiTS) | ne_base |
| [platform](platform.md) | ウィンドウ、入力、クリップボード、ファイルのダイアログ(Win32) | ne_base |
| [rhi](rhi.md) | GPU(Direct3D 12) | ne_render |
| [render](render.md) | レンダーグラフ、描画の機能、レンダーパイプライン、常駐描画シーン | ne_render |
| [scene](scene.md) | シーン(EnTT)、標準のコンポーネント、フレームのステージ、シーンのファイル、プレハブ | ne_scene |
| [anim](anim.md) | スケルトンのアニメーション、揺れもの、ジョイントアタッチメント | ne_anim |
| [physics](physics.md) | 物理(Jolt Physics) | ne_physics |
| [nav](nav.md) | ナビゲーション(Recast / Detour)、群衆 | ne_nav |
| [terrain](terrain.md) | 地形(ハイトマップ、CDLOD) | ne_terrain |
| [audio](audio.md) | 音、BGM、位置を持つ音 | ne_audio |
| [ui](ui.md) | 保持型の UI(document・.nui・.nss)、ウィジェット、文字、3D の中の UI | ne_ui |
| [asset](asset.md) | アセットの形式、メタファイル、読み込みの土台 | ne_core(`asset_loader.h`・`file_assets.h` は ne_base) |
| [app](app.md) | runtime、モジュール、フレームパイプライン、ゲームの画面の UI | ne_app |
| [editor](editor.md) | エディタのうちゲームから使う部分 | ne_editor |
| [cook](cook.md) | アセットの変換(ne_cook) | ne_cook / ne_cook_gpu |
| [project](project.md) | プロジェクトの作成・ビルド・起動(ランチャー) | ne_project |

ゲームは `ne::ne`(D3D12・Win32・XAudio2 の実装とシェーダー。ne_app を含む)をリンクする。anim・physics・nav・audio・terrain のヘッダーを使うときは、`ne::anim`・`ne::physics`・`ne::nav`・`ne::audio`・`ne::terrain` も足す。エディタの実行ファイルは `ne::editor` をリンクする(ランチャーの雛形 `tools/project/templates/game/CMakeLists.txt` のとおり)。

ゲームのテストには、`FetchContent_MakeAvailable( ne )` の前に `NE_TEST_FRAMEWORK` を `ON` にして、`ne::doctest`(ne のテストと同じ doctest のヘッダー)をリンクする。

## おすすめの読み方

1. **全体の流れ**: [app](app.md) の `runtime` と `app::run()`。
2. **ゲームのロジック**: [scene](scene.md) のコンポーネントとフレームのステージ。
3. **アセット**: [asset](asset.md) の `asset<T>` と `asset_loader`。
4. **描画を足す**: [render](render.md) の `render_feature` と `render_graph`。
5. **画面の UI**: [ui](ui.md) の `document`・`.nui`・`.nss`。

## 規約

- **名前**: 型・関数・変数は snake_case、メンバー変数は `m_` で始める。名前空間は `ne::<モジュール>`(core は `ne`)。
- **失敗**: 例外は使わない。失敗しうる関数は `result<T>` を返し、失敗の内容は `error::message`(日本語)に入れる。前提の誤りは `NE_ASSERT`(Debug だけ)で止める。
- **文字列**: UTF-8 の `std::string` / `std::string_view`。パスとの行き来は `path_to_utf8()` / `utf8_to_path()` を使う。
- **ハンドル**: GPU のリソースや UI の要素は、世代付きのハンドル(番号と世代)で指す。消した後のハンドルは無効になり、別の物を指さない。
- **スレッド**: アプリの中には、メインスレッド・ゲームスレッド・描画スレッドがある。どの型をどのスレッドから使えるかは、各ヘッダーの冒頭に書いてある(全体の表は [app](app.md#ne-app-runtime-h))。
- **ウィジェット(UI)**: 作るときに `document` と `interaction` を受け取り、毎フレーム `process()` を呼び、デストラクタで作った要素を消す。

## ファイルの拡張子

ne のファイルは、どれも `.n` で始まる小文字の拡張子(`ne/asset/extensions.h`)。

| 拡張子 | 中身 | 拡張子 | 中身 |
| --- | --- | --- | --- |
| `.nmeta` | メタファイル(GUID と変換の設定) | `.nmesh` | メッシュ(変換済み) |
| `.nscene` | シーン・プレハブ(JSON) | `.nskel` | スケルトン(変換済み) |
| `.nmat` | マテリアル | `.nanim` | アニメーションのクリップ(変換済み) |
| `.nui` | UI の要素の木 | `.ntex` | テクスチャ(変換済み) |
| `.nss` | UI のスタイルシート | `.nsound` | 音(変換済み) |
| `.ntxt` | UI の文字の表 | `.nfont` | フォント(変換済み) |
| `.ninput` | 入力の割り当て | `.nibl` | 環境光(変換済み) |
| `.nrp` | レンダーパイプライン | `.nddgi` / `.nddgibrick` | DDGI のインデックス / ブリック |
| `.nrs` | ランタイム設定 | `.nlmap` | ライトマップ |
| `.nirvol` | 照度のボリューム | `.nnav` | NavMesh |

## このリファレンスの構成

各ページは「概要 → ヘッダーの一覧 → ヘッダーごとの節」の順。ヘッダーの節の説明は、ヘッダーのコメントと同じ内容。
