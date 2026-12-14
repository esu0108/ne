#include "ne/platform/file_dialog.h"

#include "ne/core/log.h"
#include "ne/core/types.h"
#include "ne/core/utf8.h"

#include <windows.h>

#include <shlobj.h>
#include <shobjidl.h>

#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace ne::platform
{
    namespace
    {
        // COM のポインタ(このファイルだけで使う小さなもの)
        template <class T>
        struct com_ref
        {
            T* p = nullptr;
            com_ref() = default;
            com_ref( const com_ref& ) = delete;
            com_ref& operator=( const com_ref& ) = delete;
            ~com_ref()
            {
                if( p )
                {
                    p->Release();
                }
            }
            T* operator->() const noexcept { return p; }
        };

        // 呼んだスレッドの COM(シングルスレッドのアパートメント)。すでに別の形で初期化されていればそれを使う
        struct com_scope
        {
            HRESULT status = CoInitializeEx( nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE );
            ~com_scope()
            {
                if( SUCCEEDED( status ) )
                {
                    CoUninitialize();
                }
            }
        };

        // 開くダイアログを出して選んだものを返す(キャンセルなら空)。configure がオプションと絞り込みを付ける
        template <class F>
        std::vector<std::filesystem::path> show_open_dialog( std::string_view title, const std::filesystem::path& start, F&& configure )
        {
            const com_scope com;
            com_ref<IFileOpenDialog> dialog;
            if( FAILED( CoCreateInstance( CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS( &dialog.p ) ) ) )
            {
                log_error( "ファイルを選ぶダイアログを作れません" );
                return {};
            }
            DWORD options = 0;
            dialog->GetOptions( &options );
            configure( *dialog.p, options );
            dialog->SetTitle( utf8_to_wide( title ).c_str() );
            if( !start.empty() )
            {
                com_ref<IShellItem> folder;
                if( SUCCEEDED( SHCreateItemFromParsingName( start.c_str(), nullptr, IID_PPV_ARGS( &folder.p ) ) ) )
                {
                    dialog->SetFolder( folder.p );
                }
            }
            if( FAILED( dialog->Show( nullptr ) ) )   // キャンセルも失敗として返る
            {
                return {};
            }
            com_ref<IShellItemArray> chosen;   // 1 つだけ選ぶときも並びで受け取れる
            DWORD count = 0;
            if( FAILED( dialog->GetResults( &chosen.p ) ) || FAILED( chosen->GetCount( &count ) ) )
            {
                return {};
            }
            std::vector<std::filesystem::path> out;
            for( DWORD i = 0; i < count; ++i )
            {
                com_ref<IShellItem> item;
                PWSTR path = nullptr;
                if( SUCCEEDED( chosen->GetItemAt( i, &item.p ) ) && SUCCEEDED( item->GetDisplayName( SIGDN_FILESYSPATH, &path ) ) )
                {
                    out.emplace_back( path );
                    CoTaskMemFree( path );
                }
            }
            return out;
        }

        std::optional<std::filesystem::path> first( std::vector<std::filesystem::path> paths )
        {
            return paths.empty() ? std::nullopt : std::optional( std::move( paths.front() ) );
        }

        // ファイルを選ぶ(multiple ならいくつも)
        std::vector<std::filesystem::path> show_file_dialog( std::string_view title, std::span<const file_filter> filters,
                                                             const std::filesystem::path& start, bool multiple )
        {
            // COMDLG_FILTERSPEC は文字列を持たないので、ワイド文字列を先に作って生かしておく
            std::vector<std::wstring> texts;
            texts.reserve( filters.size() * 2 );
            for( const file_filter& filter : filters )
            {
                texts.push_back( utf8_to_wide( filter.name ) );
                texts.push_back( utf8_to_wide( filter.patterns ) );
            }
            std::vector<COMDLG_FILTERSPEC> specs;
            for( std::size_t i = 0; i < filters.size(); ++i )
            {
                specs.push_back( { texts[ i * 2 ].c_str(), texts[ i * 2 + 1 ].c_str() } );
            }
            return show_open_dialog( title, start, [ &specs, multiple ]( IFileOpenDialog& dialog, DWORD options ) {
                dialog.SetOptions( options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | ( multiple ? static_cast<DWORD>( FOS_ALLOWMULTISELECT ) : DWORD( 0 ) ) );
                if( !specs.empty() )
                {
                    dialog.SetFileTypes( static_cast<UINT>( specs.size() ), specs.data() );
                    dialog.SetFileTypeIndex( 1 );
                }
            } );
        }
    }

    std::optional<std::filesystem::path> choose_folder( std::string_view title, const std::filesystem::path& start )
    {
        return first( show_open_dialog( title, start, []( IFileOpenDialog& dialog, DWORD options ) {
            dialog.SetOptions( options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST );
        } ) );
    }

    std::optional<std::filesystem::path> choose_file( std::string_view title, std::span<const file_filter> filters,
                                                      const std::filesystem::path& start )
    {
        return first( show_file_dialog( title, filters, start, false ) );
    }

    std::vector<std::filesystem::path> choose_files( std::string_view title, std::span<const file_filter> filters,
                                                     const std::filesystem::path& start )
    {
        return show_file_dialog( title, filters, start, true );
    }

    bool reveal_in_explorer( const std::filesystem::path& file )
    {
        // ILCreateFromPathW は「/」の混じったパス・相対パスを受け付けない(アセットの元ファイルは置き場 / "models/a.png" の形)
        std::error_code ec;
        const std::filesystem::path full = std::filesystem::absolute( file, ec ).lexically_normal().make_preferred();
        if( ec || !std::filesystem::exists( full, ec ) )
        {
            log_error( "エクスプローラーで表示できません(ファイルがありません): {}", path_to_utf8( full ) );
            return false;
        }
        // シェルの関数はシングルスレッドのアパートメントで呼ぶ。呼んだスレッドが MTA(XAudio2 が初期化する)でもよいように、
        // 短いスレッドで呼んで待つ(エクスプローラーに頼むだけなので、すぐ返る)
        HRESULT hr = E_FAIL;
        std::thread( [ & ] {
            const com_scope com;
            if( PIDLIST_ABSOLUTE item = ILCreateFromPathW( full.c_str() ) )
            {
                hr = SHOpenFolderAndSelectItems( item, 0, nullptr, 0 );
                ILFree( item );
            }
        } ).join();
        if( FAILED( hr ) )
        {
            log_error( "エクスプローラーで表示できません(0x{:08X}): {}", static_cast<u32>( hr ), path_to_utf8( full ) );
            return false;
        }
        return true;
    }
}
