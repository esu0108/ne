[English](README.md) | [日本語](README.ja.md)

# ne

**Windows と Direct3D 12 のための C++20 のゲームエンジン。エディタとランチャーがあり、レンダーパイプラインを自由に組み替えられる。**

[リファレンス](docs/ja/README.md)

![ne のエディタ](docs/images/editor.png)

ne は 3 つの考え方で作ったゲームエンジンです。

- **組み替えられるレンダーパイプライン。** 描画は機能(GBuffer・ライティング・GTAO・TAA・ブルームなど)に分かれ、機能どうしは名前の付いたスロットでリソースを受け渡します。パイプラインは「どの機能をどのフェーズで動かすか」を並べたテキストのファイル(`.nrp`)なので、エンジンに手を入れずに、機能の並べ替え・調整・差し替えや、自分の機能の追加ができます。
- **ECS で動くシーン。** シーンは [EnTT](https://github.com/skypjack/entt) の registry と、データだけのコンポーネントです。ゲームのロジック・アニメーション・物理・音・ナビゲーションが、同じエンティティの上で動きます。
- **エンジン自身の UI で作ったエディタ。** エディタは Dear ImGui などの UI のライブラリを使っていません。ドッキングするパネル、インスペクタ、各タブのすべてを、ゲームが使うのと同じ保持型の UI(Flexbox と Grid のレイアウト、`.nss` のスタイルシート)で作っています。エディタほどの規模の UI を作れる仕組みを、そのままゲームで使えます。

> ne はまだ初期のバージョン(v0.4.0)です。API とファイルの形式は、バージョンの間で変わることがあります。

## 機能

### 描画(Direct3D 12)

- **レンダーグラフ**: パスが読み書きするものを宣言すると、使われないパスの除去、一時リソースの確保、バリアの挿入を自動で行います。グラフィックスのキューと並んで compute のキューでも処理できます。
- **GPU 駆動の描画**: 変わった所だけを GPU に送る常駐描画シーン、視錐台カリングと `ExecuteIndirect`。LOD はアセットの変換のときに作ります。
- **ライティング**: ディファードシェーディングとクラスタに分けた点光源・スポットライト、太陽のカスケードシャドウ、変わった所だけを描き直す点光源・スポットライトの影のアトラス。
- **大域照明**: 環境光(IBL)、DDGI、エディタで DXR を使ってベイクするライトマップ。
- **反射**: DXR 1.1 のインラインのレイトレーシング(画面内のトレースとの組み合わせも選べる)で求め、時間方向と空間方向でノイズを除きます。
- **空**: 物理ベースの空と大気(Hillaire 2020)。
- **ポストプロセス**: GTAO、TAA、モーションブラー、被写界深度、ブルーム、自動露出、トーンマッピング。SDR と HDR10 で出力できます。
- **GPU パーティクル**: 生成・更新・描画をすべて GPU で行います。
- **地形・水・植物**: 視点からの距離で細かさがなめらかに変わるハイトマップの地形(CDLOD)。高さ・傾き・水辺のルールで塗り分けるマテリアルのレイヤーと、ランタイムバーチャルテクスチャ(RVT)。川・湖・滝の水は浅水方程式を GPU で計算し、屈折・反射・コースティクスも描きます。草と木は GPU でカリングします。地形はゲームがコードで作ります(シーンのファイルには入りません)。

### エンジン

- **アニメーション**: スキニング、ブレンドシェイプ、レイヤーでのクリップの混ぜ合わせ、ジョイントアタッチメント、VRM 1.0 と同じ計算とパラメータの揺れもの。
- **物理**: [Jolt Physics](https://github.com/jrouwe/JoltPhysics) の剛体、キャラクターコントローラー、センサー、レイキャストと形の問い合わせ。固定ステップで進め、描画では補間します。
- **ナビゲーション**: [Recast & Detour](https://github.com/recastnavigation/recastnavigation) で、シーンから焼く NavMesh、お互いを避ける群衆、NavMesh に穴を開ける動く障害物。
- **音**: XAudio2 での 3D の位置を持つ音、Ogg Vorbis のストリーミングの音楽とクロスフェード。
- **UI**: Flexbox と Grid のレイアウトを持つ保持型の UI。マークアップ(`.nui`)とスタイルシート(`.nss`)で書き、入力のウィジェット(スライダー・ドロップダウン・タブ・文字の入力など)、キーボードとゲームパッドでの操作、トランジション、HarfBuzz での文字の並べ方、ローカライズ、3D 空間に置く UI の板があります。デバッグ用に即時型の UI もあります。
- **ジョブ**: [enkiTS](https://github.com/dougbinks/enkiTS) を使ったジョブシステム。
- **シーンとプレハブ**: シーンは JSON で保存します。プレハブのインスタンスはプレハブとのつながりを保ち、上書きした所だけを持ちます。

### エディタ

- ドッキングできるパネル: ヒエラルキー、インスペクタ、コンソール、アセット、シーンとゲームのビュー。
- ギズモでの移動・回転・拡大縮小、3D の画面でクリックして選ぶ、元に戻す・やり直す。
- エディタの中でゲームをプレイでき、直したファイルはその場で読み直します(ホットリロード)。
- レンダーパイプライン、UI のレイアウト、ローカライズの表、音、モデル、マテリアル、入力の割り当て、ランタイム設定のための専用のタブ。
- ライトマップ・DDGI・NavMesh・環境マップを作るツール。
- エディタの表示は英語と日本語に対応しています。

ゲームとエディタは同じゲームのライブラリから作る別の実行ファイルなので、配布するゲームにエディタのコードは入りません。

### アセット

- glTF と FBX のモデル(メッシュ・マテリアル・スケルトン・アニメーション)、画像(BC7・BC5・BC6H に圧縮)、HDR のパノラマ(GPU で環境光にベイク)、WAV・FLAC・MP3・Ogg Vorbis の音、フォントを取り込めます。
- 元ファイルごとに GUID と変換の設定を持つメタファイル(`.nmeta`)を作るので、名前を変えたり動かしたりしても参照は切れません。
- アセットはビルドのときに `ne_cook` が変換し、変わったファイルだけを変換し直します。

### ランチャー

`ne_launcher` で新しいゲームのプロジェクトを作り(名前・フォルダ・アイコン・対応する言語)、ビルドし、ゲームかエディタを開けます。新しいプロジェクトは CMake の FetchContent で ne を取り込むので、エンジンをプロジェクトにコピーする必要はありません。

## 必要なもの

- Windows 10 1909 以降
- Visual Studio 2022 以降(「C++ によるデスクトップ開発」)
- CMake 3.25 以降(Visual Studio に付いているものでよい)
- Feature Level 12_0・Shader Model 6.0・Resource Binding Tier 2 以上の GPU。レイトレーシングを使う機能(反射、ライトマップのベイク)には DXR 1.1 に対応した GPU が要ります。

外部のライブラリは、初めて CMake で構成するときに自動で取ってきます(URL と SHA256 で固定)。Git は要りません。

## はじめかた

### ne をビルドしてランチャーを開く

Visual Studio でフォルダを開き、「Windows: Debug」などの構成を選んでビルドします。開発者コマンドプロンプトからは:

```bat
cmake --preset windows-debug
cmake --build --preset windows-debug
out\build\windows-debug\bin\Debug\ne_launcher.exe
```

ランチャーでプロジェクトを作り、ビルドします。初めてのビルドは ne の依存のライブラリを取ってくるので、数分かかります。新しいプロジェクトには、小さなシーンと、ゲームのコードを書く `src/game.cpp`、エディタの `editor/main.cpp` が入っています。

### 自分の CMake のプロジェクトから使う

```cmake
include( FetchContent )
FetchContent_Declare( ne GIT_REPOSITORY https://github.com/esu0108/ne.git GIT_TAG v0.4.0 GIT_SHALLOW TRUE )
FetchContent_MakeAvailable( ne )

ne_add_assets( my_game_assets SOURCE_ROOT assets DIRECTORY )   # assets/ の下を全部変換する
add_executable( my_game main.cpp )
target_link_libraries( my_game PRIVATE ne::ne ne::anim )        # 使うモジュールだけをリンクする
ne_deploy_runtime( my_game )                                    # 実行ファイル・シェーダー・Agility SDK を同じ所に置く
add_dependencies( my_game my_game_assets )
```

- ライブラリ: `ne::ne`(描画・UI・アプリの骨組みと、D3D12・Win32・XAudio2 の実装)、`ne::anim`、`ne::audio`、`ne::physics`、`ne::nav`、`ne::terrain`、`ne::editor`。リンクしないモジュールは実行ファイルに入りません。
- ゲームのテスト: `FetchContent_MakeAvailable( ne )` の前に `NE_TEST_FRAMEWORK` を `ON` にして、`ne::doctest`(ne のテストと同じ doctest のヘッダー)をリンクします。
- ne の中は例外なしでコンパイルしますが、使う側は例外を使えます。ne の中を通して例外を投げないでください(ne に渡したコールバックから投げるなど)。
- FetchContent で入れた ne は、使う側の構成の一覧やコンパイラの設定を変えず、ライブラリとアセットの変換ツールだけをビルドします。
- 構成: `Debug`、`Release`、`Profile`。

ランチャーが使う雛形 `tools/project/templates/game/` が、そのまま使える例です。

### 日本語などの Visual Studio

Visual Studio の英語の言語パックを入れてください(Visual Studio Installer →「変更」→「言語パック」→「英語」)。Visual Studio の表示は日本語のままで構いません。Ninja はコンパイラのインクルードの行を読んでヘッダーの依存を記録しますが、英語以外ではこの行を読めないため、ヘッダーだけを変えたときに、それを読む .cpp がコンパイルし直されません。`windows-*` の構成は `VSLANG=1033` でコンパイラを英語にするので、言語パックが要ります。この状態のときは、CMake が構成のときに警告を出します。

## ドキュメント

- [リファレンス](docs/ja/README.md): すべての公開ヘッダーと、モジュールごとの概要([English](docs/en/README.md))。
- どのヘッダーも、冒頭に説明と例、どのスレッドから使えるかが書いてあります。

## フォルダ構成

```
cmake/            依存ライブラリの取得、シェーダーのビルド、アセットの変換
docs/             リファレンス(en/ 英語、ja/ 日本語)
engine/include/   公開ヘッダー(ne/<モジュール>/...)
engine/src/       実装(D3D12 のヘッダーはここでだけ読む)
engine/shaders/   エンジンのシェーダー(ne/*.hlsli は自分のシェーダーからも読める)
tools/cook/       アセットの変換のライブラリ(エディタも使う)とそのシェーダー
tools/cook_cli/   ne_cook.exe
tools/project/    プロジェクトの作成とビルド(ne_project)、ゲームの雛形
tools/launcher/   ne_launcher.exe
tests/            テスト(doctest)
```

## テスト

テストではエンジンを偽の GPU のデバイスとプラットフォームの上で動かすので、ほとんどの部分は Linux でも、AddressSanitizer と ThreadSanitizer を付けて確認しています(`cmake --workflow --preset linux-asan` / `linux-tsan`)。本物の GPU が要るテストは Windows で動き、GPU を使えなければ飛ばします。

```bat
ctest --test-dir out\build\windows-debug -C Debug
```

テストのモデルと音は、テストを構成するときに取ってきます。このリポジトリには入っていません。

## ライセンス

ne は [MIT License](LICENSE) で公開しています。外部のライブラリとアセットは、それぞれのライセンスに従います([THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md))。
