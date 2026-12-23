// ne_cook: アセットを独自形式に変換するコマンドラインツール
//
//     ne_cook [--force] [--depfile <ファイル>] --source-root <フォルダ> --output <フォルダ> [--list <ファイル>] <元ファイル>...
//         --depfile: インデックス(asset_manifest.txt)が読むファイル(元ファイル・メタファイル・.bin)を Make の形で書く(CMake の DEPFILE)
//         --list: 元ファイルの名前を 1 行に 1 つ書いたテキスト(UTF-8)。引数に並べた分に足す。元ファイルが多いと、引数に並べたのでは
//                 Windows のコマンドラインの長さの上限(32767 文字)を越えて起動できない(cmake/ne_assets.cmake はこちらで渡す)
//     ne_cook --brdf-lut <出力ファイル>   共通の BRDF の表を作る(engine/data/brdf_lut.bin。ne/asset/brdf_lut_format.h)
//     ne_cook --source-root <フォルダ> --import <モデル> [--folder <行き先>]
//         外のモデル(.gltf・.glb・.fbx)を <行き先>/<名前>/ に取り込む(Textures/・Materials/ も作る。ne/cook/model_folder.h)。
//         行き先は --source-root からの名前("" ならルート)
//     ne_cook --source-root <フォルダ> --check-references <コードのフォルダ>...
//         コードの中のアセットの名前("models/cube.gltf" など)のうち、--source-root に無いものを警告する
//         (MSVC の形 "<ファイル>(<行>): warning NE1001: …" で。Visual Studio のエラー一覧に出る)。いつも 0 を返す。
//         --check-references の後ろはすべてコードのフォルダ。--force・--output・--brdf-lut とは一緒に使えない
//
// 元ファイルの相対パスは --source-root からの相対として扱う。
// 1 つでも失敗したら終了コード 1 を返す。
// 環境(.hdr / .exr)と BRDF の表は GPU でベイクする(Windows。シェーダーは実行ファイルの隣の shaders/)。

#include "ne/asset/asset_references.h"
#include "ne/cook/cook.h"
#include "ne/cook/environment_baker.h"
#include "ne/cook/model_folder.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#if NE_COOK_GPU
#include "ne/cook/gpu_environment_baker.h"
#include "ne/platform/platform.h"
#include "ne/rhi/agility_sdk.h"
#endif

#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined( _WIN32 )
#include <windows.h>
#endif

#if NE_COOK_GPU
NE_AGILITY_SDK_EXPORTS()
#endif

namespace
{
    // Make の形の依存のファイル(パスの空白と # は \ で、$ は $$ で逃がす)
    std::string depfile_path( const std::filesystem::path& path )
    {
        std::error_code error;
        const std::filesystem::path absolute = std::filesystem::absolute( path, error );
        std::string out;
        for( const char c : ne::path_to_generic_utf8( ( error ? path : absolute ).lexically_normal() ) )
        {
            if( c == ' ' || c == '#' )
            {
                out.push_back( '\\' );
            }
            else if( c == '$' )
            {
                out.push_back( '$' );
            }
            out.push_back( c );
        }
        return out;
    }

    // 元ファイルの一覧(--list): 1 行に 1 つ(UTF-8。空の行は飛ばす)。読めなければ false
    bool read_source_list( const std::filesystem::path& file, std::vector<std::filesystem::path>& sources )
    {
        std::ifstream in( file, std::ios::binary );
        if( !in )
        {
            return false;
        }
        std::string line;
        while( std::getline( in, line ) )
        {
            if( !line.empty() && line.back() == '\r' )
            {
                line.pop_back();
            }
            if( !line.empty() )
            {
                sources.push_back( ne::utf8_to_path( line ) );
            }
        }
        return true;
    }

    bool write_depfile( const std::filesystem::path& file, const std::filesystem::path& target, std::span<const std::filesystem::path> sources )
    {
        std::string text = depfile_path( target ) + ":";
        for( const std::filesystem::path& source : sources )
        {
            for( const std::filesystem::path& dependency : ne::cook::source_dependencies( source ) )
            {
                text += " \\\n  " + depfile_path( dependency );
            }
        }
        text += "\n";
        std::ofstream out( file, std::ios::binary | std::ios::trunc );
        out << text;
        if( !out )
        {
            ne::log_error( "依存のファイルを書けません: {}", ne::path_to_utf8( file ) );
            return false;
        }
        return true;
    }

    void print_usage()
    {
        ne::log_info( "使い方: ne_cook [--force] [--depfile <ファイル>] --source-root <フォルダ> --output <フォルダ> [--list <ファイル>] <元ファイル>...\n"
                      "        ne_cook --brdf-lut <出力ファイル>\n"
                      "        ne_cook --source-root <フォルダ> --import <モデル> [--folder <行き先>]\n"
                      "        ne_cook --source-root <フォルダ> --check-references <コードのフォルダ>..." );
    }

    int run_import( const std::filesystem::path& source_root, std::string_view folder, const std::filesystem::path& model )
    {
        auto imported = ne::cook::import_model( source_root, folder, model );
        if( !imported )
        {
            ne::log_error( "{}", imported.error().message );
            return 1;
        }
        for( const std::string& warning : imported->warnings )
        {
            ne::log_warning( "{}", warning );
        }
        for( const std::string& file : imported->files )
        {
            ne::log_info( "作りました: {}", file );
        }
        return 0;
    }

    // 警告だけ(ビルドは止めない)
    int check_references( const std::vector<std::filesystem::path>& folders, const std::filesystem::path& source_root )
    {
        for( const ne::asset::asset_reference& missing : ne::asset::find_missing_asset_references( folders, source_root ) )
        {
            const std::string line = std::format( "{}({}): warning NE1001: アセット \"{}\" がありません\n",
                                                  ne::path_to_utf8( std::filesystem::absolute( missing.file ).lexically_normal() ), missing.line, missing.name );
            std::fputs( line.c_str(), stdout );
        }
        return 0;
    }

    // GPU のベイク(使うときにデバイスを作る)。GPU を使えないビルドでは無い
    std::unique_ptr<ne::cook::environment_baker> make_baker()
    {
#if NE_COOK_GPU
        return ne::cook::make_gpu_environment_baker( ne::platform::executable_directory() / "shaders" );
#else
        return nullptr;
#endif
    }

    int write_brdf_lut( ne::cook::environment_baker* baker, const std::filesystem::path& path )
    {
        if( !baker )
        {
            ne::log_error( "BRDF の表は GPU で作ります(このビルドでは使えません)" );
            return 1;
        }
        auto table = baker->bake_brdf_lut();
        if( !table )
        {
            ne::log_error( "BRDF の表を作れません: {}", table.error().message );
            return 1;
        }
        std::ofstream file( path, std::ios::binary | std::ios::trunc );
        file.write( reinterpret_cast<const char*>( table->data() ), static_cast<std::streamsize>( table->size() ) );
        if( !file )
        {
            ne::log_error( "BRDF の表を書けません: {}", ne::path_to_utf8( path ) );
            return 1;
        }
        ne::log_info( "BRDF の表: {}({} バイト)", ne::path_to_utf8( path ), table->size() );
        return 0;
    }
}

#if defined( _WIN32 )
int wmain( int argc, wchar_t** argv )
#else
int main( int argc, char** argv )
#endif
{
#if defined( _WIN32 )
    SetConsoleOutputCP( CP_UTF8 );
#endif

    ne::cook::cook_options options;
    std::vector<std::filesystem::path> sources;
    std::filesystem::path brdf_lut;
    std::filesystem::path depfile;
    std::vector<std::filesystem::path> code_folders;
    std::filesystem::path import_file;
    std::string import_folder;
    bool check = false;

    for( int i = 1; i < argc; ++i )
    {
        const std::filesystem::path arg( argv[ i ] );
        const std::string text = ne::path_to_utf8( arg );
        const std::string_view view = text;

        if( view == "--force" )
        {
            options.force = true;
        }
        else if( ( view == "--source-root" || view == "--output" ) && i + 1 < argc )
        {
            const std::filesystem::path value( argv[ ++i ] );
            ( view == "--source-root" ? options.source_root : options.output_dir ) = value;
        }
        else if( view == "--import" && i + 1 < argc )
        {
            import_file = argv[ ++i ];
        }
        else if( view == "--folder" && i + 1 < argc )
        {
            import_folder = ne::path_to_utf8( std::filesystem::path( argv[ ++i ] ) );
        }
        else if( view == "--depfile" && i + 1 < argc )
        {
            depfile = argv[ ++i ];
        }
        else if( view == "--list" && i + 1 < argc )
        {
            const std::filesystem::path list( argv[ ++i ] );
            if( !read_source_list( list, sources ) )
            {
                ne::log_error( "元ファイルの一覧を読めません: {}", ne::path_to_utf8( list ) );
                return 1;
            }
        }
        else if( view == "--brdf-lut" && i + 1 < argc )
        {
            brdf_lut = argv[ ++i ];
        }
        else if( view == "--check-references" )
        {
            check = true;   // 後ろの引数はすべてコードのフォルダ
        }
        else if( view == "--help" || view == "-h" )
        {
            print_usage();
            return 0;
        }
        else if( view.starts_with( "--" ) )
        {
            ne::log_error( "不明なオプションです: {}", view );
            print_usage();
            return 1;
        }
        else
        {
            ( check ? code_folders : sources ).push_back( arg );
        }
    }

    if( check )
    {
        if( options.source_root.empty() || code_folders.empty() || !sources.empty() || options.force || !options.output_dir.empty() || !brdf_lut.empty() )
        {
            ne::log_error( "--check-references は --source-root とコードのフォルダだけと一緒に使います" );
            print_usage();
            return 1;
        }
        return check_references( code_folders, options.source_root );
    }

    if( !import_file.empty() )
    {
        if( options.source_root.empty() || !sources.empty() || options.force || !options.output_dir.empty() || !brdf_lut.empty() )
        {
            ne::log_error( "--import は --source-root と --folder だけと一緒に使います" );
            print_usage();
            return 1;
        }
        return run_import( options.source_root, import_folder, import_file );
    }

    const std::unique_ptr<ne::cook::environment_baker> baker = make_baker();
    if( !brdf_lut.empty() )
    {
        return write_brdf_lut( baker.get(), brdf_lut );
    }
    if( options.output_dir.empty() || sources.empty() )
    {
        print_usage();
        return 1;
    }
    options.environment = baker.get();
    if( options.source_root.empty() )
    {
        options.source_root = std::filesystem::current_path();
    }

    for( auto& source : sources )
    {
        if( source.is_relative() )
        {
            source = options.source_root / source;
        }
        source = source.lexically_normal();
    }

    const ne::cook::cook_summary summary = ne::cook::cook_assets( sources, options );
    if( !depfile.empty() && !write_depfile( depfile, options.output_dir / "asset_manifest.txt", sources ) )
    {
        return 1;
    }
    ne::log_info( "ne_cook: 変換 {} / 変更なし {} / 失敗 {}", summary.cooked, summary.skipped, summary.failed );
    return summary.failed > 0 ? 1 : 0;
}
