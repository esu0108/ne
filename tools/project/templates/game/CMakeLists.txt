# {{name}}(ne のゲーム。ne のランチャーで作った)
#
#   cmake --preset windows-debug
#   cmake --build --preset windows-debug
#   out\build\windows-debug\bin\Debug\{{name}}.exe          ゲーム
#   out\build\windows-debug\bin\Debug\{{name}}_editor.exe   エディタ
#
# または ne のランチャー(ビルド・ゲームを実行・エディタを開く)。

cmake_minimum_required( VERSION 3.25 )
project( {{name}} LANGUAGES CXX )

# ne(ゲームエンジン)を入れる。初めての構成では ne と依存のライブラリを取ってくるので、数分かかる。
# 手元の ne を使うときは、構成のときに -DFETCHCONTENT_SOURCE_DIR_NE=<ne のフォルダ> を付ける
include( FetchContent )
{{engine}}
FetchContent_MakeAvailable( ne )

# アセット: assets/ の下の元ファイルを全部変換する(元ファイルの隣にできるメタファイル .nmeta はバージョン管理に含める)
# CODE: src/ の中の "models/cube.gltf" のような名前が assets/ に無ければ、ビルドで警告する
ne_add_assets( {{name}}_assets SOURCE_ROOT assets DIRECTORY CODE src )

# ゲームの中身(src/game.h。ゲームとエディタが同じものを使う)
add_library( {{name}}_game STATIC src/game.cpp src/game.h )
target_include_directories( {{name}}_game PUBLIC src )
target_link_libraries( {{name}}_game PUBLIC ne::ne{{module_libraries}} )   # 選んだ追加モジュールのヘッダーを使うライブラリ(ne::anim・ne::physics・ne::nav・ne::audio)
add_dependencies( {{name}}_game {{name}}_assets )

# ゲームの実行ファイル(ne::editor をリンクしないので、エディタのコードは入らない)
add_executable( {{name}} src/main.cpp )
target_link_libraries( {{name}} PRIVATE {{name}}_game )
ne_hide_console( {{name}} )                      # 起動してもコンソールを出さない(ログは Visual Studio の出力ウィンドウに出る)
ne_add_icon( {{name}} icon/app.ico )             # ゲームのアイコン(作ったときに選んだもの。差し替えてよい)
ne_deploy_runtime( {{name}} )                    # 実行ファイルをシェーダーとアセットの隣に置き、Agility SDK を配置する
ne_project_executable( {{name}} )                # ランチャーの「ゲームを実行」が起動する実行ファイル

# エディタ(同じゲームを、編集する画面で開く)
add_executable( {{name}}_editor editor/main.cpp )
target_link_libraries( {{name}}_editor PRIVATE {{name}}_game ne::editor )
ne_deploy_runtime( {{name}}_editor )
ne_deploy_editor( {{name}}_editor SOURCE_ASSETS assets CODE src )   # エディタの UI のフォント(ゲームのフォントとは別)、シーンを保存する所、
                                                                    # 名前を変えたアセットを探すコード
ne_project_executable( {{name}}_editor EDITOR )  # ランチャーの「エディタを開く」が起動する実行ファイル
