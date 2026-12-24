ne launcher v0.4.0
==================

The ne launcher creates game projects for the ne game engine, builds them,
and opens the game or the editor.

  https://github.com/esu0108/ne

(日本語の説明は下にあります)


Requirements
------------

- Windows 10 1909 or later
- Visual Studio 2022 or later with "Desktop development with C++"
  (the launcher finds it with vswhere and builds in its developer environment)
- A GPU with Feature Level 12_0, Shader Model 6.0 and Resource Binding Tier 2
  or higher. Ray-traced features (reflections, lightmap baking) need DXR 1.1.
- An internet connection for the first build of each project
  (ne and its libraries are downloaded from GitHub and other sites)


Files
-----

  ne_launcher.exe   The launcher
  D3D12\            DirectX 12 Agility SDK runtime
  editor\fonts\     UI fonts (Noto Sans) and their licenses (*.OFL.txt).
                    Fonts for new projects are also copied from here.
  shaders\          Compiled shaders

Keep these together in the same folder. No installation is needed.


Getting started
---------------

1. Run ne_launcher.exe.
   Windows may show a SmartScreen warning because the executable is not
   signed. Choose "More info" and "Run anyway" if you trust the download.

2. Open "New project" and fill in:
   - Name: starts with a letter; letters, digits, _ and - only
   - Location: the folder that the project folder is created in
   - Languages the game supports: fonts for these languages are copied into
     the project (CJK fonts are 10 to 18 MB each)
   - Icon: PNG, JPEG, BMP, TGA, GIF or ICO (optional)
   - Optional modules: Animation, Physics, Navigation, Audio
   Then press "Create".

3. In "Projects", use the buttons on the project card:
   - Build:        builds the project (Release). Output appears at the bottom.
   - Run game:     builds, then starts the game
   - Open editor:  builds, then starts the editor for the game
   - Open in ...:  opens the project folder in Visual Studio or VS Code

The first build downloads ne and its dependencies and takes several minutes.
Later builds only rebuild what changed.

A new project contains:
  src\game.cpp       Your game code (scene setup and gameplay)
  editor\main.cpp    The editor for your game
  assets\            Models, scenes, UI, fonts and other source assets
  CMakeLists.txt     Pulls in ne with FetchContent and cooks assets/
  CMakePresets.json  Build presets (windows-debug, windows-release, ...)

You can also build a project without the launcher, from a developer command
prompt in the project folder:

  cmake --preset windows-debug
  cmake --build --preset windows-debug


Settings
--------

"Settings" changes the display language and UI scale (shared with the editor),
the default location for new projects, and the code editor used by
"Open in ...". Changes are saved automatically.

Settings and the list of recent projects are stored in %LOCALAPPDATA%\ne.


Troubleshooting
---------------

- "Visual Studio was not found": install Visual Studio 2022 or later with
  "Desktop development with C++".
- The first build fails while downloading: check your internet connection
  and try "Build" again.
- If the launcher fails to start, a message box shows the reason (for example,
  a GPU that does not meet the requirements).


License
-------

ne is released under the MIT License. Third-party libraries and fonts keep
their own licenses; see LICENSE and THIRD_PARTY_NOTICES.md in the repository,
and the *.OFL.txt files in editor\fonts.


======================================================================

ne ランチャー v0.4.0
====================

ne ランチャーは、ゲームエンジン ne のゲームのプロジェクトを作り、ビルドし、
ゲームかエディタを開くツールです。

  https://github.com/esu0108/ne


必要なもの
----------

- Windows 10 1909 以降
- Visual Studio 2022 以降(「C++ によるデスクトップ開発」)
  (ランチャーが vswhere で探し、その開発者の環境でビルドします)
- Feature Level 12_0・Shader Model 6.0・Resource Binding Tier 2 以上の GPU。
  レイトレーシングを使う機能(反射、ライトマップのベイク)には DXR 1.1 が要ります。
- 各プロジェクトの初めてのビルドでは、インターネットへの接続
  (ne と外部のライブラリを GitHub などから取ってきます)


ファイル
--------

  ne_launcher.exe   ランチャー
  D3D12\            DirectX 12 Agility SDK のランタイム
  editor\fonts\     UI のフォント(Noto Sans)と、そのライセンス(*.OFL.txt)。
                    新しいプロジェクトのフォントも、ここからコピーします。
  shaders\          コンパイル済みのシェーダー

これらは同じフォルダに置いたままにしてください。インストールは要りません。


はじめかた
----------

1. ne_launcher.exe を起動します。
   実行ファイルに署名が無いため、Windows の SmartScreen が警告を出すことが
   あります。入手元を信頼できる場合は「詳細情報」→「実行」を選んでください。

2. 「新規プロジェクト」を開き、次を入れます。
   - プロジェクト名: 英字で始め、英数字・_・- だけを使います
   - プロジェクトフォルダ: プロジェクトのフォルダを作る場所
   - 対応言語: その言語の字を出すフォントをプロジェクトに入れます
     (CJK のフォントは 1 つ 10〜18 MB)
   - アイコン: PNG・JPEG・BMP・TGA・GIF・ICO(省略できます)
   - 追加モジュール: アニメーション・物理・ナビゲーション・音
   入れたら「作成」を押します。

3. 「プロジェクト一覧」のカードのボタンを使います。
   - ビルド:         プロジェクトをビルドします(Release)。出力は下に出ます。
   - ゲームを実行:   ビルドしてから、ゲームを起動します
   - エディタを開く: ビルドしてから、そのゲームのエディタを起動します
   - … で開く:      プロジェクトのフォルダを Visual Studio か VS Code で開きます

初めてのビルドは、ne と依存のライブラリを取ってくるので数分かかります。
2 回目からは、変わった所だけをビルドし直します。

新しいプロジェクトには、次のものが入っています。
  src\game.cpp       ゲームのコード(シーンの準備とゲームの処理)
  editor\main.cpp    そのゲームのエディタ
  assets\            モデル・シーン・UI・フォントなどの元のアセット
  CMakeLists.txt     FetchContent で ne を取り込み、assets\ を変換します
  CMakePresets.json  ビルドの構成(windows-debug、windows-release など)

ランチャーを使わずに、プロジェクトのフォルダで開発者コマンドプロンプトから
ビルドすることもできます。

  cmake --preset windows-debug
  cmake --build --preset windows-debug


設定
----

「設定」では、表示言語と UI の大きさ(エディタと共通)、新規プロジェクトを
置く場所の初めの値、「… で開く」で使うコードエディタを変えられます。
変更は自動で保存されます。

設定と最近のプロジェクトの一覧は %LOCALAPPDATA%\ne に保存されます。


困ったときは
------------

- 「Visual Studio が見つかりません」: Visual Studio 2022 以降を
  「C++ によるデスクトップ開発」付きで入れてください。
- 初めてのビルドが取得の途中で失敗する: インターネットへの接続を確かめて、
  もう一度「ビルド」を押してください。
- ランチャーが起動できないときは、理由がメッセージボックスに出ます
  (GPU が条件を満たさない、など)。


ライセンス
----------

ne は MIT License で公開しています。外部のライブラリとフォントは、それぞれの
ライセンスに従います。リポジトリの LICENSE と THIRD_PARTY_NOTICES.md、
editor\fonts の *.OFL.txt を見てください。
