#include "pipeline_outline.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include <algorithm>
#include <format>
#include <string>
#include <utility>

namespace ne::editor
{
    namespace
    {
        using render::render_phase;

        constexpr u32 menu_up = 1;
        constexpr u32 menu_down = 2;
        constexpr u32 menu_remove = 3;

        constexpr std::string_view style = R"nss(
.pl-outline { padding: 6px 8px; gap: 3px; }
.pl-phase { gap: 6px; height: 24px; padding: 0 2px 0 8px; margin-top: 4px; border-left: 3px $border; }
.pl-phase-text { font-size: 12px; color: $text; white-space: nowrap; }
.pl-phase-count { font-size: 11px; color: $text-faint; white-space: nowrap; }
.pl-phase-time { font-size: 11px; color: $text-muted; white-space: nowrap; }
.pl-add { width: 22px; height: 22px; border-radius: 5px; justify-content: center; cursor: pointer; }
.pl-add:hover { background: $hover; }
.pl-add-icon { width: 12px; height: 12px; color: $text-label; }
.pl-add:disabled { opacity: 0.35; cursor: not-allowed; }
.pl-row { gap: 8px; height: 38px; padding: 0 8px 0 2px; margin-left: 6px; border-radius: 7px; background: #ffffff08; border: 1px #ffffff12;
          cursor: pointer; draggable: true; }
.pl-row:hover { background: $hover-soft; border-color: #ffffff24; }
.pl-row.pl-selected { background: $accent-14; border-color: $accent; }
.pl-row.pl-wrong .pl-title { color: $warning; }
.pl-grip { width: 12px; height: 14px; flex-shrink: 0; color: $text-off; }
.pl-row:hover .pl-grip { color: $text-faint; }
.pl-tile { width: 26px; height: 26px; border-radius: 6px; justify-content: center; }
.pl-tile-icon { width: 15px; height: 15px; }
.pl-texts { gap: 1px; }
.pl-title { font-size: 12px; color: $text-body; white-space: nowrap; overflow: hidden; }
.pl-sub { font-size: 10px; color: $text-faint; white-space: nowrap; overflow: hidden; }
.pl-measure { width: 64px; gap: 3px; }
.pl-time { font-size: 11px; color: $text-muted; white-space: nowrap; }
.pl-gauge { height: 3px; border-radius: 2px; background: #ffffff12; }
.pl-gauge-fill { height: 3px; border-radius: 2px; background: $accent-light; }
.pl-empty { height: 24px; margin-left: 6px; border-radius: 7px; border: 1px #ffffff1a; justify-content: center; gap: 6px; cursor: pointer; }
.pl-empty:hover { background: $hover-soft; border-color: #ffffff33; }
.pl-empty:disabled { opacity: 0.35; cursor: not-allowed; }
.pl-empty-icon { width: 11px; height: 11px; color: $text-faint; }
.pl-empty-text { font-size: 11px; color: $text-faint; white-space: nowrap; }
.pl-drop-line { height: 2px; border-radius: 1px; background: $accent; }
)nss";
    }

    std::string_view pipeline_outline::style_text() noexcept { return style; }

    pipeline_outline::pipeline_outline( ui::document& doc, ui::interaction& input, ui::ui_root& root, ui::node parent, const text_catalog& texts,
                                        ui::clipboard* board )
        : m_doc( doc ), m_input( input ), m_texts( texts ), m_menu( root ), m_picker( root, texts, board )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_pipeline_outline.nss", style );
        m_group_sheet = shared_style_sheet( m_doc, "editor_feature_groups.nss", feature_group_style() );
        ui::layout_style column = scroll_column();
        column.flex_grow = 1.0f;
        column.flex_basis = ui::length::px( 0.0f );
        m_box = m_doc.create( parent, "pl-outline", column );
        m_drag.emplace( m_doc, m_box );
    }

    pipeline_outline::~pipeline_outline()
    {
        m_doc.destroy( m_box );
    }

    void pipeline_outline::rebuild( const pipeline_model& model, std::string_view selected )
    {
        destroy_children( m_doc, m_box );
        m_phases.clear();
        m_features.clear();
        m_used_types.clear();
        for( u32 i = 0; i < render::render_phase_count; ++i )
        {
            const render_phase phase = static_cast<render_phase>( i );
            const std::vector<const pipeline_model::entry*> entries = model.in_phase( phase );
            phase_nodes p{ .phase = phase };
            p.header = m_doc.create( m_box, "pl-phase", row_layout( 24.0f ) );
            m_doc.add_class( p.header, group_line_class( phase_group( phase ) ) );
            m_doc.set_classes( m_doc.create_text( p.header, phase_title( phase, m_texts ) ), "pl-phase-text" );
            m_doc.set_classes( m_doc.create_text( p.header, std::to_string( entries.size() ), {}, grow_layout() ), "pl-phase-count" );
            p.time = m_doc.create_text( p.header, "" );
            m_doc.set_classes( p.time, "pl-phase-time" );
            p.add = m_doc.create( p.header, "pl-add", square_layout( 22.0f ) );
            m_doc.set_classes( m_doc.create_icon( p.add, "plus", fixed_size( 12.0f ) ), "pl-add-icon" );
            if( entries.empty() )
            {
                ui::layout_style empty = row_layout( 24.0f );
                empty.justify_content = ui::justify::center;
                p.empty = m_doc.create( m_box, "pl-empty", empty );
                m_doc.set_classes( m_doc.create_icon( p.empty, "plus", fixed_size( 11.0f ) ), "pl-empty-icon" );
                m_doc.set_classes( m_doc.create_text( p.empty, m_texts( "pipeline.add_feature" ) ), "pl-empty-text" );
            }
            m_phases.push_back( p );
            for( std::size_t n = 0; n < entries.size(); ++n )
            {
                const pipeline_model::entry& e = *entries[ n ];
                if( std::ranges::find( m_used_types, e.type ) == m_used_types.end() )
                {
                    m_used_types.push_back( e.type );
                }
                const feature_look look = describe_feature( e.type, m_texts );
                feature_nodes f{ .id = e.id, .type = e.type, .phase = phase, .first = n == 0, .last = n + 1 == entries.size() };
                f.box = m_doc.create( m_box, "pl-row", row_layout( 38.0f ) );
                m_doc.set_classes( m_doc.create_icon( f.box, "grip" ), "pl-grip" );   // 大きさは .pl-grip
                const ui::node tile = m_doc.create( f.box, "pl-tile", square_layout( 26.0f ) );
                m_doc.add_class( tile, group_class( look.group ) );
                m_doc.set_classes( m_doc.create_icon( tile, look.icon, fixed_size( 15.0f ) ), "pl-tile-icon" );
                ui::layout_style texts = grow_layout();
                texts.direction = ui::flex_direction::column;
                texts.justify_content = ui::justify::center;
                const ui::node column = m_doc.create( f.box, "pl-texts", texts );
                m_doc.set_classes( m_doc.create_text( column, look.title ), "pl-title" );
                m_doc.set_classes( m_doc.create_text( column, look.known ? e.id + " · " + e.type : e.id ), "pl-sub" );
                ui::layout_style measure = column_layout();
                measure.width = ui::length::px( 64.0f );
                measure.justify_content = ui::justify::center;
                const ui::node right = m_doc.create( f.box, "pl-measure", measure );
                ui::layout_style time;
                time.align_self = ui::align::end;
                f.time = m_doc.create_text( right, "", {}, time );
                m_doc.set_classes( f.time, "pl-time" );
                ui::layout_style track;
                track.height = ui::length::px( 3.0f );
                const ui::node bar = m_doc.create( right, "pl-gauge", track );
                ui::layout_style fill;
                fill.height = ui::length::px( 3.0f );
                fill.width = ui::length::percent( 0.0f );
                f.bar = m_doc.create( bar, "pl-gauge-fill", fill );
                m_features.push_back( std::move( f ) );
            }
        }
        std::vector<outline_drag::phase_item> phases;
        for( const phase_nodes& p : m_phases )
        {
            phases.push_back( { .phase = p.phase, .header = p.header } );
        }
        std::vector<outline_drag::feature_item> items;
        for( const feature_nodes& f : m_features )
        {
            items.push_back( { .id = f.id, .phase = f.phase, .box = f.box } );
        }
        m_drag->set_layout( std::move( phases ), std::move( items ) );
        update_allowed();
        set_selected( selected );
    }

    void pipeline_outline::set_addable( std::vector<render::feature_type_info> types )
    {
        if( types == m_addable )
        {
            return;
        }
        m_addable = std::move( types );
        update_allowed();
    }

    std::vector<std::string> pipeline_outline::types_for( render_phase phase ) const
    {
        std::vector<std::string> names;
        for( const render::feature_type_info& t : m_addable )
        {
            if( t.phases.contains( phase ) )
            {
                names.push_back( t.name );
            }
        }
        return names;
    }

    void pipeline_outline::update_allowed()
    {
        for( const phase_nodes& p : m_phases )
        {
            // レポートが届く前(種類を知らない)は押せるままにし、メニューに「読み込み中」を出す
            const bool none = !m_addable.empty() && types_for( p.phase ).empty();
            m_doc.set_state( p.add, ui::state_bit::disabled, none );
            if( p.empty.valid() )
            {
                m_doc.set_state( p.empty, ui::state_bit::disabled, none );
            }
        }
        for( const feature_nodes& f : m_features )
        {
            m_doc.toggle_class( f.box, "pl-wrong", !allowed_phases( m_addable, f.type ).contains( f.phase ) );   // 置けないフェーズにある
        }
    }

    void pipeline_outline::set_selected( std::string_view id )
    {
        for( const feature_nodes& f : m_features )
        {
            m_doc.toggle_class( f.box, "pl-selected", f.id == id );
        }
    }

    void pipeline_outline::set_times( const std::vector<render::rg_pass_timing>* timings )
    {
        // 機能ごとの合計と、全体(フレーム)の合計
        std::vector<float> totals( m_features.size(), -1.0f );
        float frame_total = 0.0f;
        if( timings )
        {
            for( const render::rg_pass_timing& t : *timings )
            {
                frame_total += t.milliseconds;
                for( std::size_t i = 0; i < m_features.size(); ++i )
                {
                    if( t.scope == m_features[ i ].id )
                    {
                        totals[ i ] = std::max( totals[ i ], 0.0f ) + t.milliseconds;
                    }
                }
            }
        }
        const auto set_text = [ & ]( ui::node n, const std::string& text ) {
            if( m_doc.text( n ) != text )
            {
                m_doc.set_text( n, text );
            }
        };
        for( std::size_t i = 0; i < m_features.size(); ++i )
        {
            const feature_nodes& f = m_features[ i ];
            set_text( f.time, totals[ i ] >= 0.0f ? std::format( "{:.2f} ms", totals[ i ] ) : std::string() );
            const float percent = totals[ i ] > 0.0f && frame_total > 0.0f ? std::min( totals[ i ] / frame_total * 100.0f, 100.0f ) : 0.0f;
            if( m_doc.layout( f.bar ).width != ui::length::percent( percent ) )
            {
                m_doc.edit_layout( f.bar ).width = ui::length::percent( percent );
            }
        }
        for( const phase_nodes& p : m_phases )
        {
            float sum = 0.0f;
            bool any = false;
            for( std::size_t i = 0; i < m_features.size(); ++i )
            {
                if( m_features[ i ].phase == p.phase && totals[ i ] >= 0.0f )
                {
                    sum += totals[ i ];
                    any = true;
                }
            }
            set_text( p.time, any ? std::format( "{:.2f} ms", sum ) : std::string() );
        }
    }

    const pipeline_outline::feature_nodes* pipeline_outline::find( std::string_view id ) const noexcept
    {
        const auto it = std::ranges::find( m_features, id, &feature_nodes::id );
        return it != m_features.end() ? &*it : nullptr;
    }

    ui::node pipeline_outline::feature_row( std::string_view id ) const noexcept
    {
        const feature_nodes* f = find( id );
        return f ? f->box : ui::node{};
    }

    ui::node pipeline_outline::add_button( render_phase phase ) const noexcept
    {
        const auto it = std::ranges::find( m_phases, phase, &phase_nodes::phase );
        return it != m_phases.end() ? it->add : ui::node{};
    }

    ui::node pipeline_outline::empty_slot( render_phase phase ) const noexcept
    {
        const auto it = std::ranges::find( m_phases, phase, &phase_nodes::phase );
        return it != m_phases.end() ? it->empty : ui::node{};
    }

    ui::node pipeline_outline::time_bar( std::string_view id ) const noexcept
    {
        const feature_nodes* f = find( id );
        return f ? f->bar : ui::node{};
    }

    ui::node pipeline_outline::phase_time( render_phase phase ) const noexcept
    {
        const auto it = std::ranges::find( m_phases, phase, &phase_nodes::phase );
        return it != m_phases.end() ? it->time : ui::node{};
    }

    void pipeline_outline::process()
    {
        m_requests.clear();
        m_menu.process();
        handle_menu();
        for( const ui::event& e : m_input.events() )
        {
            const bool inside = m_doc.within( e.target, m_box );
            switch( e.type )
            {
            case ui::event_type::click:
                if( !inside )
                {
                    break;
                }
                for( const phase_nodes& p : m_phases )
                {
                    const ui::node button = m_doc.within( e.target, p.add ) ? p.add : p.empty.valid() && m_doc.within( e.target, p.empty ) ? p.empty : ui::node{};
                    if( button.valid() )
                    {
                        if( ( m_doc.state( button ) & ui::state_bit::disabled ) == 0 )   // このフェーズに置ける種類が無ければ押せない
                        {
                            open_picker( p );
                        }
                        return;
                    }
                }
                for( const feature_nodes& f : m_features )
                {
                    if( m_doc.within( e.target, f.box ) )
                    {
                        m_requests.push_back( { .kind = outline_request_kind::select, .id = f.id } );
                        return;
                    }
                }
                break;
            case ui::event_type::context_menu:
                for( const feature_nodes& f : m_features )
                {
                    if( inside && m_doc.within( e.target, f.box ) )
                    {
                        m_requests.push_back( { .kind = outline_request_kind::select, .id = f.id } );
                        m_menu_kind = menu_kind::feature;
                        m_menu_target = f.id;
                        m_menu.open( { ui::menu_item::action( menu_up, std::string( m_texts( "pipeline.up" ) ), {}, !f.first ),
                                       ui::menu_item::action( menu_down, std::string( m_texts( "pipeline.down" ) ), {}, !f.last ),
                                       ui::menu_item::divider(),
                                       ui::menu_item::action( menu_remove, std::string( m_texts( "pipeline.remove" ) ), "Delete" ) },
                                     e );
                        return;
                    }
                }
                break;
            case ui::event_type::drag_start:
                for( const feature_nodes& f : m_features )
                {
                    if( inside && m_doc.within( e.target, f.box ) )
                    {
                        m_drag->begin( f.id, allowed_phases( m_addable, f.type ), e.position );
                        m_requests.push_back( { .kind = outline_request_kind::select, .id = f.id } );
                        break;
                    }
                }
                break;
            case ui::event_type::drag:
                m_drag->move( e.position );
                break;
            case ui::event_type::drag_end:
                if( std::optional<drop_move> moved = m_drag->end( e.position ) )
                {
                    m_requests.push_back( { .kind = outline_request_kind::move, .id = std::move( moved->id ), .phase = moved->to.phase, .before = moved->to.before } );
                }
                break;
            default: break;
            }
        }
        m_drag->update();
    }

    // 「＋」: そのフェーズに置ける種類を選ぶ(種類をまだ知らなければ「読み込み中」のメニュー)
    void pipeline_outline::open_picker( const phase_nodes& p )
    {
        const ui::rect r = m_doc.bounds( p.add );
        if( m_addable.empty() )
        {
            m_menu_kind = menu_kind::none;
            m_menu.open( { ui::menu_item::action( 0, std::string( m_texts( "pipeline.loading" ) ), {}, false ) }, glm::vec2( r.min.x, r.max.y ) );
            return;
        }
        std::vector<feature_choice> choices;
        for( std::string& type : types_for( p.phase ) )
        {
            const bool used = std::ranges::find( m_used_types, type ) != m_used_types.end();
            choices.push_back( { .type = std::move( type ), .used = used } );
        }
        m_picker_phase = p.phase;
        m_picker.open( std::move( choices ), phase_title( p.phase, m_texts ), r );
    }

    void pipeline_outline::handle_menu()
    {
        m_picker.process();
        if( const std::optional<std::string> type = m_picker.chosen() )
        {
            m_requests.push_back( { .kind = outline_request_kind::add, .phase = m_picker_phase, .type = *type } );
        }
        const std::optional<u32> chosen = m_menu.selected();
        if( !chosen )
        {
            return;
        }
        const menu_kind kind = std::exchange( m_menu_kind, menu_kind::none );
        if( kind == menu_kind::feature && ( *chosen == menu_up || *chosen == menu_down || *chosen == menu_remove ) )
        {
            const outline_request_kind request = *chosen == menu_up     ? outline_request_kind::move_up
                                                 : *chosen == menu_down ? outline_request_kind::move_down
                                                                        : outline_request_kind::remove;
            m_requests.push_back( { .kind = request, .id = m_menu_target } );
        }
    }
}
