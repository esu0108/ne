#include "icon_textures.h"

#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/project/icon.h"

#include <system_error>
#include <unordered_set>
#include <vector>

namespace launcher
{
    namespace
    {
        // テクスチャの一辺(本来の大きさ)。一覧では 40px、作る画面では 64px で出す(UI の大きさ 1.5 倍、高 DPI でも足りる)
        constexpr ne::u32 texture_size = 128;
    }

    icon_textures::icon_textures( ne::rhi::device& device )
        : m_device( device )
    {
        if( auto decoded = ne::project::decode_image( ne::project::default_icon(), texture_size ) )
        {
            m_default = make( decoded.value() );
        }
    }

    icon_textures::~icon_textures()
    {
        for( auto& [ key, e ] : m_entries )
        {
            release( e );
        }
        release( m_default );
    }

    ne::ui::image_content icon_textures::get( const std::filesystem::path& path, bool* ok )
    {
        if( ok )
        {
            *ok = true;
        }
        if( path.empty() )
        {
            return content( m_default );
        }
        std::error_code ec;
        const std::filesystem::file_time_type write_time = std::filesystem::last_write_time( path, ec );
        auto [ found, inserted ] = m_entries.try_emplace( ne::path_to_utf8( path ) );
        entry& e = found->second;
        if( inserted || e.write_time != write_time )
        {
            release( e );
            if( auto decoded = ne::project::load_image( path, texture_size ) )
            {
                e = make( decoded.value() );
            }
            else
            {
                ne::log_warning( "{}", decoded.error().message );
            }
            e.write_time = write_time;
        }
        if( !e.texture )
        {
            if( ok )
            {
                *ok = false;
            }
            return content( m_default );
        }
        return content( e );
    }

    void icon_textures::keep_only( std::span<const std::filesystem::path> paths )
    {
        std::unordered_set<std::string> kept;
        for( const std::filesystem::path& path : paths )
        {
            kept.insert( ne::path_to_utf8( path ) );
        }
        std::erase_if( m_entries, [ & ]( auto& item ) {
            if( kept.contains( item.first ) )
            {
                return false;
            }
            release( item.second );
            return true;
        } );
    }

    icon_textures::entry icon_textures::make( const ne::image::rgba8& source )
    {
        // 正方形の texture_size にして、mip を 1x1 まで作る(線形の空間で、不透明度を掛けて縮める)
        const std::vector<ne::image::rgba8> mips =
            ne::image::color_mips( ne::image::color_resize( ne::image::pad_to_square( source ), texture_size, texture_size ) );
        std::vector<ne::rhi::texture_subresource_data> data;
        for( const ne::image::rgba8& mip : mips )
        {
            data.push_back( { .data = std::as_bytes( std::span( mip.pixels ) ), .row_pitch = mip.width * 4, .rows = mip.height } );
        }
        const ne::rhi::texture_desc desc{ .width = texture_size,
                                          .height = texture_size,
                                          .texture_format = ne::rhi::format::r8g8b8a8_unorm_srgb,
                                          .mip_levels = static_cast<ne::u32>( mips.size() ),
                                          .debug_name = "launcher_icon" };
        entry e;
        auto created = m_device.create_texture( desc, data );
        if( !created )
        {
            ne::log_warning( "アイコンのテクスチャを作れません: {}", created.error().message );
            return e;
        }
        e.texture = created.value();
        e.bindless = m_device.bindless_index( e.texture );
        return e;
    }

    void icon_textures::release( entry& e )
    {
        if( e.texture )
        {
            m_device.destroy( e.texture );   // 描画中のものは GPU が使い終わってから解放される
        }
        e = {};
    }

    ne::ui::image_content icon_textures::content( const entry& e ) const
    {
        ne::ui::image_content out;
        if( e.texture )
        {
            out.texture = e.bindless;
            out.size = glm::vec2( static_cast<float>( texture_size ) );   // 表示の大きさはスタイルシートで決める
        }
        return out;
    }
}
