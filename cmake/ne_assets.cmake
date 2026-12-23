# アセットの変換(cook)をビルドに組み込む
#
# ne_add_assets( <ターゲット名>
#     SOURCE_ROOT <元ファイルのフォルダ>
#     ASSETS <SOURCE_ROOT からの相対パス>...      # 1 つずつ書く
#     | DIRECTORY [EXCLUDE <正規表現>...]          # SOURCE_ROOT の下の、変換できる元ファイルを全部(再帰)
#     [CODE <コードのフォルダ>...] )               # コードの中のアセットの名前を毎回のビルドで確認する
#
# 出力: <NE_OUTPUT_DIRECTORY>/assets/<GUID>.<拡張子> と asset_manifest.txt(実行ファイルのフォルダ)
# 元ファイルの隣にメタファイル(.nmeta)が無ければ作成される。メタファイルはバージョン管理に含めること。
# 使う側では add_dependencies( <実行ファイル> <ターゲット名> ) とする。
#
# DIRECTORY: 拡張子が ne_asset_extensions() のファイルだけを変換する(.nmeta と glTF の .bin は、元ファイルの変換が読むので
# 単独では変換しない)。ファイルを足す・消すと、次のビルドで CMake が探し直す(CONFIGURE_DEPENDS)。EXCLUDE は SOURCE_ROOT からの
# 相対パスに当てる正規表現(例: "^drafts/")。
#
# CODE: そのフォルダの下のコードの文字列のうちアセットの名前らしいもの("models/cube.gltf" など。ne/asset/asset_references.h)が
# SOURCE_ROOT に無ければ、警告 NE1001 を出す(ビルドは止めない。<ターゲット名>_references が毎回のビルドで動く)。

# ne_cook が変換できる元ファイルの拡張子(ne/asset/source_types.h の表と同じ。テストが確認する)
function( ne_asset_extensions out_var )
    set( ${out_var}
        .gltf .glb .fbx                 # モデル
        .wav .flac .mp3 .ogg            # 音
        .ttf .otf .ttc .otc             # フォント
        .hdr .exr                       # 環境(HDR のパノラマ)
        .png .jpg .jpeg .tga .bmp       # テクスチャ(モデルの画像も取り込みで単体のテクスチャになる)
        .nss .nui                       # UI のスタイルシートとマークアップ
        .nscene                        # シーン・プレハブ
        .nddgi                         # DDGI
        .nrp                            # レンダーパイプライン
        .nrs                            # ランタイム設定(runtime.nrs)
        .ninput                         # 入力の割り当て
        .nmat                           # マテリアル
        .ntxt                           # 文字の表(ローカライズ)
        .nnav                          # NavMesh(エディタが焼く)
        .nlmap                     # ライトマップ(エディタがベイクする)
        .nirvol                    # 照度のボリューム(エディタがライトマップと一緒にベイクする)
        PARENT_SCOPE )
endfunction()

# SOURCE_ROOT の下の変換できる元ファイル(SOURCE_ROOT からの相対パス。名前の順)を out_var に入れる
function( ne_collect_assets out_var source_root )
    cmake_parse_arguments( PARSE_ARGV 2 arg "" "" "EXCLUDE" )
    ne_asset_extensions( extensions )
    set( patterns "" )
    foreach( extension IN LISTS extensions )
        list( APPEND patterns "${source_root}/*${extension}" )
    endforeach()
    if( CMAKE_SCRIPT_MODE_FILE )
        file( GLOB_RECURSE found RELATIVE "${source_root}" ${patterns} )   # cmake -P(テスト)では CONFIGURE_DEPENDS を使えない
    else()
        file( GLOB_RECURSE found CONFIGURE_DEPENDS RELATIVE "${source_root}" ${patterns} )
    endif()
    foreach( pattern IN LISTS arg_EXCLUDE )
        list( FILTER found EXCLUDE REGEX "${pattern}" )
    endforeach()
    list( SORT found )
    set( ${out_var} "${found}" PARENT_SCOPE )
endfunction()

function( ne_add_assets target )
    cmake_parse_arguments( PARSE_ARGV 1 arg "DIRECTORY" "SOURCE_ROOT" "ASSETS;EXCLUDE;CODE" )

    if( NOT TARGET ne_cook_cli )
        message( FATAL_ERROR "ne_add_assets: ne_cook が無効です(NE_BUILD_TOOLS=ON にしてください)" )
    endif()
    if( arg_DIRECTORY AND arg_ASSETS )
        message( FATAL_ERROR "ne_add_assets: ASSETS と DIRECTORY は一緒に使えません" )
    endif()
    if( arg_EXCLUDE AND NOT arg_DIRECTORY )
        message( FATAL_ERROR "ne_add_assets: EXCLUDE は DIRECTORY と一緒に使います" )
    endif()

    cmake_path( ABSOLUTE_PATH arg_SOURCE_ROOT BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE )
    set( assets ${arg_ASSETS} )
    if( arg_DIRECTORY )
        ne_collect_assets( assets "${arg_SOURCE_ROOT}" EXCLUDE ${arg_EXCLUDE} )
        if( NOT assets )
            message( WARNING "ne_add_assets: ${arg_SOURCE_ROOT} に変換できる元ファイルがありません" )
        endif()
    endif()

    set( output_dir "${NE_OUTPUT_DIRECTORY}/assets" )
    set( manifest "${output_dir}/asset_manifest.txt" )

    set( sources "" )
    set( depends "" )
    foreach( asset IN LISTS assets )
        set( source "${arg_SOURCE_ROOT}/${asset}" )
        list( APPEND sources "${source}" )
        list( APPEND depends "${source}" )
        # メタファイル(変換設定)の変更でも変換し直す。構成時に存在するもの(ほかは depfile が足す)
        if( EXISTS "${source}.nmeta" )
            list( APPEND depends "${source}.nmeta" )
        endif()
    endforeach()

    # 元ファイルは一覧のファイルで渡す(引数に並べると、数百個で Windows のコマンドラインの長さの上限 32767 文字を越え、
    # ne_cook を起動できない: "The system cannot execute the specified program")。一覧は中身が変わったときだけ書き直される
    set( source_list "${CMAKE_CURRENT_BINARY_DIR}/${target}_sources.txt" )
    list( JOIN sources "\n" source_lines )
    file( GENERATE OUTPUT "${source_list}" CONTENT "${source_lines}\n" )

    # 依存の全体(後から作ったメタファイル・glTF の .bin など)は ne_cook が depfile に書く。DEPENDS は初めのビルドの分
    add_custom_command(
        OUTPUT "${manifest}"
        COMMAND ne_cook_cli --depfile "${manifest}.d" --source-root "${arg_SOURCE_ROOT}" --output "${output_dir}" --list "${source_list}"
        DEPENDS ${depends} "${source_list}" ne_cook_cli
        DEPFILE "${manifest}.d"
        COMMENT "[ne] アセットを変換中 (${target})"
        VERBATIM )

    add_custom_target( ${target} ALL DEPENDS "${manifest}" )
    set_target_properties( ${target} PROPERTIES FOLDER "assets" )

    if( arg_CODE )
        set( code_folders "" )
        foreach( folder IN LISTS arg_CODE )
            cmake_path( ABSOLUTE_PATH folder BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE )
            list( APPEND code_folders "${folder}" )
        endforeach()
        # 出力を作らないので毎回動く(コードを直したら次のビルドで警告が消える)
        add_custom_target( ${target}_references ALL
            COMMAND ne_cook_cli --source-root "${arg_SOURCE_ROOT}" --check-references ${code_folders}
            COMMENT "[ne] コードの中のアセットの名前を確認中 (${target})"
            VERBATIM )
        add_dependencies( ${target}_references ne_cook_cli )
        set_target_properties( ${target}_references PROPERTIES FOLDER "assets" )
    endif()
endfunction()
