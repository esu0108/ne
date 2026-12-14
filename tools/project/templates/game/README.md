# {{name}}

ne(ゲームエンジン)のゲーム。

## ビルドと実行

Visual Studio 2022 以降(「C++ によるデスクトップ開発」)が要る。フォルダを Visual Studio で開き、構成「Windows: Debug」でビルドする。
コマンドでは開発者コマンドプロンプトから:

```bat
cmake --preset windows-debug
cmake --build --preset windows-debug
out\build\windows-debug\bin\Debug\{{name}}.exe          rem ゲーム
out\build\windows-debug\bin\Debug\{{name}}_editor.exe   rem エディタ
```

または ne のランチャーの「ゲームを実行」と「エディタを開く」。Visual Studio を探して、同じことをする。初めての構成では ne と依存のライブラリを取ってくるので、数分かかる。

## フォルダ

```
src/game.h       ゲームの中身(game::runtime_desc()、プレイを始める game::start())。ゲームとエディタが同じものを使う
src/game.cpp
src/main.cpp     ゲームの実行ファイル(ne::app::run())
editor/main.cpp  エディタ(ne::editor::run_editor()。同じゲームを編集する画面で開き、▶ でプレイできる。ゲームの実行ファイルには入らない)
assets/          元ファイル(glTF・音・フォントなど)。ビルドのときに変換される。隣のメタファイル .nmeta もバージョン管理に含める
assets/fonts/    Noto Sans の系統(OFL。<名前>.OFL.txt がライセンス)
assets/ui/       画面の UI(main.nui が要素の木、main.nss が見た目)
assets/input/game.ninput  入力の割り当て(アクションの名前にキー・マウス・ゲームパッドを割り当てる)
assets/pipelines/game.nrp  どう描くか(レンダーパイプライン)
assets/runtime.nrs  ランタイム設定(ゲームが使うレンダーパイプラインと入力の割り当て。エディタのランタイム設定のワークスペースで替える)
assets/scenes/main.nscene  シーン(床の上の箱・太陽・カメラ・空と大気。ゲームが始めに読み、エディタで編集・保存する)
icon/app.ico     ゲームのアイコン(実行ファイルに埋め込む。ランチャーの一覧にも出る)
CMakeLists.txt   ne を FetchContent で入れる
```

## 画面の UI

`assets/ui/main.nui`(要素の木)と `main.nss`(見た目)を、`src/game.cpp` の `hud` が `ne::app::ui_screen` で読んで画面に出す。
C++ は id で要素を引き、`<slot>` にウィジェットを置く(`hud` は `content` に言語の名前を置く)。

- 1 フレームは `process()`(読み直しと入力)→ 押されたものを聞く(`clicked( "spin" )`)→ `draw()`(並べて描く)。
  乗っている・押している要素には `:hover`・`:pressed` が付くので、見た目は `.nss` で変える。UI の上のポインタはゲームに渡らない
  (ゲームの操作は `frame.focus.game_input()` で読む)。
- キーボード・ゲームパッドで選ぶ: `set_navigation( true, "spin" )` で矢印キー・十字キー・左スティックで focusable の要素を移り、
  Enter・A で押す。選んでいる間はキーとゲームパッドを UI が取る(ゲームは `frame.focus.game_gamepads()` で読む)。
  雛形は Tab か Start で始め、Esc か B(`cancelled()`)でやめる。

## 入力

`assets/input/game.ninput` に、アクションの名前とキー・マウス・ゲームパッドの割り当てを書く(`quit key.escape`、`menu pad.start`、
`move key.w +y`、`move pad.left_stick` など。書き方は `ne/platform/input_map.h`)。`src/game.cpp` は `ne::app::game_input` で読み(どのファイルかはランタイム設定 `assets/runtime.nrs` の `input`)、
`pressed( "menu" )`・`axis2( "move" )` のように名前で聞く。画面の UI が取ったキー・ゲームパッドはアクションに入らない
(画面の UI の `process()` の後で `update()` する)。エディタからプレイしている間は、保存するとすぐ読み直す。

- エディタの UI レイアウトのワークスペースで開いて直せる。エディタから ▶ でプレイしている間は、保存するとすぐ読み直す
  (`.nss` は見た目だけ、`.nui` は要素を作り直して `ui_screen::on_rebuild()` の関数を呼ぶ)。
- ゲームの実行ファイルは、変換済みのファイルを起動のときに 1 回読むだけ(読み直しはエディタにしかない)。

## フォントと言語

ゲームが対応する言語は {{languages}}(`project.nproj` の `languages`)。`assets/fonts/` には、作ったときに
その字を出すのに要るフォント(Noto Sans と、要る CJK のフォント)を入れた。`src/game.cpp` の `hud` の `ne::app::ui_fonts` が、ne の言語とフォントの表
(`ne/core/language_catalog.h`)のうち `assets/fonts/` にあるものを、`ui::font_library` の系統 `body` に足す。

- 自分で選んだフォントを使うなら、`assets/` に置いて系統 `body` に足すか、別の系統(`m_fonts.library().add( "title", … )`)を作る。
  文字の要素は `text_content::family`、スタイルシートの `font-family: title;`、リッチテキストの `<font=title>`、
  即時型の UI の `push_font( "title" )` で系統を選ぶ。
- 言語は `ui_fonts::set_language( "ja" )`。言語を付けたフォントは、その言語のときに先に使う(漢字は同じ文字でも
  日本語・中国語・韓国語で字形が違うので、言語ごとのフォントを先に置いて選び分ける)。
- 言語を足すなら、`src/game.cpp` の `languages` と `project.nproj` に足し、要るフォント(ビルドすると
  `out/build/<プリセット>/_deps/ne-build/_deps/noto_fonts/` に全部ある)を `assets/fonts/` にライセンスと一緒にコピーする。CJK のフォントは 1 つ 10〜18 MB あるので、
  Git で管理するなら Git LFS を勧める(`git lfs track "*.ttf"`)。

## アイコン

`icon/app.ico` がゲームの実行ファイルとウィンドウのアイコンになる(`CMakeLists.txt` の `ne_add_icon()`)。ファイルを差し替えれば変わる
(16〜256 ピクセルの大きさを持つ .ico がよい。ランチャーで作るときに選んだ PNG などの画像から作ったもの)。
