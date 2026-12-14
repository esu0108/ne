# ne_launcher: プロジェクトを作り、開き、ビルドして、ゲームとエディタを起動する(ne_project の GUI。Windows だけ)
add_executable( ne_launcher main.cpp
    build_log.cpp build_log.h
    build_output.cpp build_output.h
    create_page.cpp create_page.h
    icon_textures.cpp icon_textures.h
    language_picker.cpp language_picker.h
    launcher_style.cpp
    launcher_texts.cpp launcher_texts.h
    launcher_view.cpp launcher_view.h
    projects_page.cpp projects_page.h
    settings_page.cpp settings_page.h )
target_link_libraries( ne_launcher PRIVATE ne ne_editor ne_project )
ne_hide_console( ne_launcher )     # 起動してもコンソールを出さない
ne_engine_code( ne_launcher )
ne_deploy_runtime( ne_launcher )   # シェーダーの隣に置き、Agility SDK を配置する
ne_deploy_editor( ne_launcher )    # UI のフォント(Noto Sans の系統)と、ne のアイコン(ne_add_icon())
set_target_properties( ne_launcher PROPERTIES FOLDER "tools" )
