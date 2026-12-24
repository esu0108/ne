#include "ne/app/ui_images.h"

#include "ne/asset/asset_database.h"
#include "ne/core/log.h"

#include <algorithm>
#include <format>
#include <utility>

namespace ne::app
{
    ui_images::ui_images( const asset::asset_database& assets, render::texture_assets& textures ) : m_assets( assets ), m_textures( textures )
    {
    }

    void ui_images::request( const ui::markup& markup, std::span<const ui::style_sheet* const> sheets, std::string_view owner )
    {
        std::vector<image> next;
        std::vector<ui::image_name> names;   // 1 つの規則・style 属性の url()(作業用)
        const auto request_styles = [ & ]( const ui::style_patch& patch, std::string_view origin ) {
            names.clear();
            patch.append_images( names );
            for( const ui::image_name name : names )
            {
                request_one( name.text(), origin, next );
            }
        };
        for( const ui::markup_element& e : markup.elements() )
        {
            const std::string origin = std::format( "{}:{}", owner, e.line );
            if( e.kind == ui::markup_kind::image && !e.source.empty() )
            {
                request_one( e.source, origin, next );
            }
            request_styles( e.style, origin );
        }
        for( const ui::style_sheet* sheet : sheets )
        {
            for( u32 i = 0; i < sheet->size(); ++i )
            {
                const ui::style_sheet::rule_entry& rule = sheet->at( i );
                request_styles( rule.patch, rule.origin );
            }
        }
        for( image& i : m_images )
        {
            if( !i.source.empty() && i.registered != rhi::invalid_bindless_index )
            {
                m_dropped.push_back( std::move( i.source ) );
            }
        }
        m_images = std::move( next );
    }

    // source を next に足す(前から読んでいるものは移す。移した元の source は空になる)
    void ui_images::request_one( std::string_view source, std::string_view origin, std::vector<image>& next )
    {
        if( std::ranges::find( next, source, &image::source ) != next.end() )
        {
            return;
        }
        if( const auto kept = std::ranges::find( m_images, source, &image::source ); kept != m_images.end() )
        {
            next.push_back( std::exchange( *kept, {} ) );
            return;
        }
        const asset::asset_entry* entry = m_assets.find_by_source( source );
        if( entry == nullptr )
        {
            log_warning( "{}: 画像 {} がアセットにありません", origin, source );
            return;
        }
        m_textures.keep_full_resolution( entry->id );   // 画面の画像は、テクスチャの解像度の設定で粗くしない
        next.push_back( image{ .source = std::string( source ), .texture = m_textures.load( entry->id ) } );
    }

    bool ui_images::update( ui::document& doc, const ui::markup& markup, const ui::markup_instance& instance )
    {
        // 放した画像のテクスチャは消えるので、登録も外す(また使うときは、読み終わってから登録し直す)
        for( const std::string& name : m_dropped )
        {
            doc.set_inline_image( name, shader::invalid_index );
        }
        m_dropped.clear();
        bool changed = false;
        for( image& i : m_images )
        {
            const render::gpu_texture* texture = i.texture.get();
            if( texture == nullptr || texture->bindless == i.registered )
            {
                continue;
            }
            doc.set_inline_image( i.source, texture->bindless, glm::vec2( static_cast<float>( texture->width ), static_cast<float>( texture->height ) ) );
            i.registered = texture->bindless;
            changed = true;
        }
        if( !changed )
        {
            return false;
        }
        const std::span<const ui::markup_element> elements = markup.elements();
        for( u32 index = 0; index < elements.size(); ++index )
        {
            const ui::markup_element& e = elements[ index ];
            const ui::node n = instance.node_of( index );
            if( e.kind != ui::markup_kind::image || e.source.empty() || !n.valid() )
            {
                continue;
            }
            if( const ui::document::inline_image* registered = doc.find_inline_image( e.source ) )
            {
                doc.set_image( n, ui::image_content{ .texture = registered->texture, .size = registered->size } );
            }
        }
        return true;
    }
}
