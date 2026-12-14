#include "ne/editor/editor_fonts.h"

#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/job/job.h"
#include "ne/platform/platform.h"
#include "ne/ui/font.h"

#include <optional>
#include <vector>

namespace ne::editor
{
    std::filesystem::path editor_font_directory()
    {
        return platform::executable_directory() / "editor" / "fonts";
    }

    // フォントをワーカーで読む(1 つのファイルを 1 つの要素として並列に)。読めなかったものは空のまま
    class editor_fonts::loading final : public job::task
    {
    public:
        explicit loading( std::vector<const catalog_font*> fonts )
            : task( static_cast<u32>( fonts.size() ) ), m_sources( std::move( fonts ) ), m_fonts( m_sources.size() )
        {
        }

        // done() の後に、読めたものを系統に足す
        void add_to( ui::font_library& library, std::string_view family ) const
        {
            for( std::size_t i = 0; i < m_fonts.size(); ++i )
            {
                if( m_fonts[ i ] )
                {
                    library.add( family, *m_fonts[ i ], m_sources[ i ]->languages );
                }
            }
        }

    protected:
        void execute( job::range items, u32 ) override
        {
            const std::filesystem::path folder = editor_font_directory();
            for( u32 i = items.begin; i < items.end; ++i )
            {
                const std::filesystem::path path = folder / utf8_to_path( m_sources[ i ]->file );
                auto bytes = platform::read_file( path );
                auto font = bytes ? ui::font::from_font_file( std::move( bytes.value() ) ) : result<ui::font>( bytes.error() );
                if( font )
                {
                    m_fonts[ i ] = std::move( font.value() );
                }
                else
                {
                    log_warning( "UI のフォントを読めません: {}({})", path_to_utf8( path ), font.error().message );
                }
            }
        }

    private:
        std::vector<const catalog_font*> m_sources;
        std::vector<std::optional<ui::font>> m_fonts;
    };

    editor_fonts::editor_fonts( job::scheduler& jobs, std::string_view family, std::string_view language ) : m_jobs( jobs ), m_family( family )
    {
        set_language( language );
        // 置いてあるもの(ne_deploy_editor())だけを読む
        std::vector<const catalog_font*> deployed;
        const std::filesystem::path folder = editor_font_directory();
        for( const catalog_font& font : catalog_fonts() )
        {
            std::error_code ec;
            if( std::filesystem::is_regular_file( folder / utf8_to_path( font.file ), ec ) )
            {
                deployed.push_back( &font );
            }
        }
        if( deployed.empty() )
        {
            log_warning( "UI のフォントがありません({})。CMake の ne_deploy_editor() が置きます", path_to_utf8( folder ) );
            return;
        }
        m_loading = std::make_unique<loading>( std::move( deployed ) );
        m_jobs.submit( *m_loading );
    }

    editor_fonts::~editor_fonts()
    {
        if( m_loading )
        {
            m_jobs.wait( *m_loading );   // 読み終わっていればすぐ戻る
        }
    }

    void editor_fonts::set_language( std::string_view language )
    {
        m_library.set_language( language.empty() ? std::string_view( platform::ui_language() ) : language );
    }

    void editor_fonts::update()
    {
        if( m_loading && !m_added && m_loading->done() )
        {
            m_loading->add_to( m_library, m_family );
            m_added = true;
        }
    }
}
