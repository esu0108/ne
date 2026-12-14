#include "ne/app/ui_images.h"

#include "ne/asset/asset_database.h"
#include "ne/core/log.h"

#include <algorithm>
#include <utility>

namespace ne::app
{
    ui_images::ui_images( const asset::asset_database& assets, render::texture_assets& textures ) : m_assets( assets ), m_textures( textures )
    {
    }

    void ui_images::request( const ui::markup& markup, std::string_view owner )
    {
        std::vector<image> next;
        for( const ui::markup_element& e : markup.elements() )
        {
            if( e.kind != ui::markup_kind::image || e.source.empty() ||
                std::ranges::any_of( next, [ & ]( const image& i ) { return i.source == e.source; } ) )
            {
                continue;
            }
            const auto kept = std::ranges::find( m_images, e.source, &image::source );
            if( kept != m_images.end() )
            {
                next.push_back( std::move( *kept ) );
                continue;
            }
            const asset::asset_entry* entry = m_assets.find_by_source( e.source );
            if( entry == nullptr )
            {
                log_warning( "{}:{}: 画像 {} がアセットにありません", owner, e.line, e.source );
                continue;
            }
            next.push_back( image{ .source = e.source, .texture = m_textures.load( entry->id ) } );
        }
        m_images = std::move( next );
    }

    bool ui_images::update( ui::document& doc, const ui::markup& markup, const ui::markup_instance& instance )
    {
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
