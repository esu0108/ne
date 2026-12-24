#include "ne/app/ui_screen.h"

#include "ne/app/application.h"
#include "ne/app/runtime.h"
#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/ui/render_feature.h"

#include <algorithm>
#include <format>
#include <optional>
#include <utility>

namespace ne::app
{
    result<std::unique_ptr<ui_screen>> ui_screen::create( ui_screen_desc desc )
    {
        const asset::asset_entry* entry = desc.assets.find_by_source( desc.source );
        if( entry == nullptr )
        {
            return make_error( std::format( "UI のファイルがアセットにありません: {}", desc.source ) );
        }
        std::unique_ptr<ui_screen> screen( new ui_screen( std::move( desc ), *entry ) );
        if( !screen->read_markup() && screen->m_markup.empty() )
        {
            return make_error( std::format( "UI のファイルを読めません: {}", screen->m_source ) );
        }
        screen->load_sheets();
        screen->request_resources();
        screen->build();
        return screen;
    }

    result<std::unique_ptr<ui_screen>> ui_screen::create( runtime& rt, std::string_view source, const ui::font_library* fonts, const ui::text_lookup* strings )
    {
        return create( ui_screen_desc{ .assets = rt.assets(), .source = std::string( source ), .reloader = rt.reloader(), .fonts = fonts,
                                       .textures = &rt.textures(), .jobs = &rt.jobs(), .strings = strings } );
    }

    ui_screen::ui_screen( ui_screen_desc desc, const asset::asset_entry& entry )
        : m_assets( desc.assets ), m_reloader( desc.reloader ), m_source( std::move( desc.source ) ), m_entry( entry ), m_doc( m_text ),
          m_input( m_doc, ui::interaction_settings{ .keyboard_navigation = desc.navigation, .gamepad_navigation = desc.navigation } ),
          m_popups( m_text ), m_widgets( m_doc, m_input, m_popups, { .board = &m_clipboard, .texts = desc.strings } ), m_tooltip( m_doc, m_input ),
          m_navigation( desc.navigation )
    {
        // メニューが開いていなければ、ポインタもキーもそのまま画面の UI に渡す(何も無い所を押したことも interaction が見る)
        m_popup_owner = m_popups.add_layer( m_doc, m_input, { .hit = []( glm::vec2 ) { return true; }, .default_focus = true } );
        if( desc.strings != nullptr )
        {
            m_localizer.emplace( m_doc, *desc.strings );
        }
        if( desc.jobs != nullptr )
        {
            m_font_faces = std::make_unique<ui_font_faces>( m_assets, *desc.jobs, desc.fonts );
            m_font_faces->update();
            m_doc.set_fonts( m_font_faces->library() );
            m_popups.set_fonts( m_font_faces->library() );
        }
        else if( desc.fonts != nullptr )
        {
            m_doc.set_fonts( *desc.fonts );
            m_popups.set_fonts( *desc.fonts );
        }
        if( desc.textures != nullptr )
        {
            m_images.emplace( m_assets, *desc.textures );
        }
        if( m_reloader != nullptr )
        {
            m_watch = asset_watch( *m_reloader, m_entry, [ this ] { m_markup_dirty = true; } );
        }
    }

    ui_screen::~ui_screen()
    {
        m_watch.reset();
        m_widgets.clear();
        m_instance.destroy( m_doc );
        unload_sheets();
    }

    void ui_screen::build()
    {
        m_widgets.clear();
        m_instance.destroy( m_doc );
        m_instance = m_markup.instantiate( m_doc, m_doc.root(), &m_widgets );
        localize( m_doc.root() );
    }

    ui::markup_instance ui_screen::instantiate_template( std::string_view name, ui::node parent )
    {
        ui::markup_instance made = m_markup.instantiate_template( name, m_doc, parent, &m_widgets );
        for( const ui::node root : made.roots() )
        {
            localize( root );
        }
        return made;
    }

    bool ui_screen::read_markup()
    {
        const std::filesystem::path path = asset_file( m_reloader, m_entry );
        const result<std::string> text = read_text_file( path );
        if( !text )
        {
            log_warning( "UI のファイル {} を読めません", path_to_generic_utf8( path ) );
            return false;
        }
        ui::markup_parse_result parsed = ui::parse_markup( *text, m_source );
        if( parsed.errors > 0 && !m_markup.empty() )
        {
            log_warning( "UI のファイル {} に書き間違いが {} 個あるので、前のままにします", m_source, parsed.errors );
            return false;
        }
        m_markup = std::move( parsed.markup );
        return parsed.errors == 0;
    }

    void ui_screen::load_sheets()
    {
        for( const std::string& src : m_markup.stylesheets() )
        {
            auto s = std::make_unique<sheet>();
            s->source = ui::resolve_stylesheet( m_source, src );
            s->entry = m_assets.find_by_source( s->source );
            s->rules = std::make_unique<ui::style_sheet>();
            if( s->entry == nullptr )
            {
                log_warning( "{}: スタイルシート {} がアセットにありません", m_source, s->source );
            }
            else
            {
                read_sheet( *s );
                if( m_reloader != nullptr )
                {
                    s->watch = asset_watch( *m_reloader, *s->entry, [ target = s.get() ] { target->dirty = true; } );
                }
            }
            m_doc.add_style_sheet( *s->rules );
            m_sheets.push_back( std::move( s ) );
        }
    }

    void ui_screen::read_sheet( sheet& s )
    {
        const std::filesystem::path path = asset_file( m_reloader, *s.entry );
        const result<std::string> text = read_text_file( path );
        if( !text )
        {
            log_warning( "スタイルシート {} を読めません", path_to_generic_utf8( path ) );
            return;
        }
        s.rules->clear();
        (void)ui::parse_style_sheet( *text, *s.rules, s.source );   // 書き間違いはログに出し、その宣言だけ飛ばす
    }

    void ui_screen::localize( ui::node root )
    {
        if( m_localizer )
        {
            m_localizer->apply( root );
        }
    }

    void ui_screen::request_resources()
    {
        std::vector<const ui::style_sheet*> sheets;
        for( const std::unique_ptr<sheet>& s : m_sheets )
        {
            sheets.push_back( s->rules.get() );
        }
        if( m_images )
        {
            m_images->request( m_markup, sheets, m_source );
        }
        if( m_font_faces )
        {
            m_font_faces->request( sheets, m_source );
        }
    }

    void ui_screen::unload_sheets()
    {
        for( const std::unique_ptr<sheet>& s : m_sheets )
        {
            s->watch.reset();
            m_doc.remove_style_sheet( *s->rules );
        }
        m_sheets.clear();
    }

    bool ui_screen::apply_reloads()
    {
        bool reread = false;
        for( const std::unique_ptr<sheet>& s : m_sheets )
        {
            if( s->dirty )
            {
                s->dirty = false;
                read_sheet( *s );
                reread = true;
            }
        }
        if( !m_markup_dirty )
        {
            if( reread )
            {
                request_resources();
            }
            return false;
        }
        m_markup_dirty = false;
        const std::vector<std::string> before( m_markup.stylesheets().begin(), m_markup.stylesheets().end() );
        if( !read_markup() )
        {
            if( reread )
            {
                request_resources();
            }
            return false;
        }
        if( !std::ranges::equal( before, m_markup.stylesheets() ) )
        {
            unload_sheets();
            load_sheets();
        }
        request_resources();
        build();
        if( m_on_rebuild )
        {
            m_on_rebuild();
        }
        return true;
    }

    ui::draw_list& ui_screen::paint( u32 packet_index )
    {
        ui::draw_list& list = m_lists[ packet_index % frame_packet_count ];
        list.clear();
        m_doc.paint( list );
        m_popups.paint( list );
        return list;
    }

    void ui_screen::layout( glm::vec2 viewport, float scale, float delta_time )
    {
        m_doc.update( viewport, scale, delta_time );
        m_popups.end_frame( viewport, scale );
    }

    void ui_screen::set_navigation( bool on, std::string_view first )
    {
        m_navigation = on;
        m_navigation_focused = false;
        m_input.set_navigation( on, on );
        if( !on )
        {
            m_input.blur();
            return;
        }
        if( const ui::node n = find( first ); n.valid() )
        {
            m_input.set_focus( n, ui::input_source::keyboard );
        }
    }

    void ui_screen::process( frame_context& frame )
    {
        apply_reloads();
        if( m_images )
        {
            m_images->update( m_doc, m_markup, m_instance );
        }
        if( m_font_faces )
        {
            m_font_faces->update();   // 系統が変わると document が並べ直す
        }
        if( m_localizer )
        {
            m_localizer->refresh();   // 言語・表が変わったら "@キー" を書き直す
        }
        m_popups.begin_frame( frame.input, frame.gamepads, frame.delta_time );
        m_input.process( m_popups.input( m_popup_owner ), m_popups.gamepads( m_popup_owner ), frame.delta_time );
        m_widgets.process();
        m_tooltip.process();
        // 選んでいる間にマウスで何も無い所を押してフォーカスが外れたら、選ぶのをやめる(キーとゲームパッドをゲームへ返す)
        const bool has_focus = m_input.focus().valid();
        if( m_navigation && m_navigation_focused && !has_focus )
        {
            set_navigation( false );
        }
        m_navigation_focused = m_navigation && has_focus;
        frame.focus.add( m_layer );
    }

    void ui_screen::draw( frame_context& frame, float scale )
    {
        draw( frame, scale, []( ui::draw_list& ) {} );
    }

    void ui_screen::draw( frame_context& frame, float scale, function_ref<void( ui::draw_list& )> extra )
    {
        layout( frame.viewport, scale, frame.delta_time );
        ui::draw_list& list = paint( frame.packet_index );
        extra( list );   // 同じ描く物に描き足す(UI の上に重なる)
        frame.packet.parameters.set( ui::ui_overlay{ &list } );
    }
}
