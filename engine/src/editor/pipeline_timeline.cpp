#include "pipeline_timeline.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.tl-root { padding: 10px 12px; gap: 10px; }
.tl-head { gap: 10px; }
.tl-stat { padding: 4px 12px; gap: 1px; border-radius: 6px; border: 1px $border; background: #ffffff06; }
.tl-stat-value { font-size: 16px; color: $text; font-weight: bold; white-space: nowrap; }
.tl-stat-label { font-size: 11px; color: $text-label; white-space: nowrap; }
.tl-hover { font-size: 12px; color: $text-muted; white-space: nowrap; }
.tl-measure { height: 28px; padding: 0 14px; border-radius: 5px; border: 1px $border; background: $accent-33; justify-content: center; cursor: pointer; }
.tl-measure:hover { background: $accent-14; }
.tl-measure:disabled { opacity: 0.5; cursor: not-allowed; }
.tl-measure-text { font-size: 12px; color: $text; white-space: nowrap; }
.tl-body { border-radius: 6px; border: 1px $border; background: #0c0e12; }
.tl-labels { width: 128px; border-right: 1px $border; }
.tl-ruler-space { height: 22px; border-bottom: 1px $border; }
.tl-lane-label { height: 40px; padding: 0 10px; gap: 1px; justify-content: center; border-bottom: 1px #ffffff0a; }
.tl-lane-name { font-size: 12px; color: $text-body; font-weight: bold; white-space: nowrap; }
.tl-lane-sum { font-size: 11px; color: $text-faint; white-space: nowrap; }
.tl-track { draggable: true; }
.tl-ruler { height: 22px; border-bottom: 1px $border; }
.tl-lane { height: 40px; border-bottom: 1px #ffffff0a; }
.tl-tick { border-left: 1px #ffffff12; padding-left: 4px; pointer-events: none; }
.tl-tick-text { font-size: 10px; color: $text-faint; white-space: nowrap; }
.tl-block { border-radius: 4px; border: 1px #00000055; padding: 0 6px; cursor: pointer; }
.tl-block:hover { border: 1px #ffffffaa; }
.tl-block-text { font-size: 11px; color: #0d0f14; white-space: nowrap; }
.tl-c0 { background: #4c8dff; }
.tl-c1 { background: #7fd17f; }
.tl-c2 { background: #e5c07b; }
.tl-c3 { background: #ef6b73; }
.tl-c4 { background: #c678dd; }
.tl-c5 { background: #56b6c2; }
.tl-c6 { background: #d19a66; }
.tl-c7 { background: #98c379; }
.tl-unmeasured .tl-block { opacity: 0.55; }
.tl-seg-dim { opacity: 0.55; }
.tl-dim { opacity: 0.3; }
.tl-block.tl-selected { border: 2px #ffffff; }
.tl-block.tl-uses { border: 2px $warning; }
.tl-note { font-size: 12px; color: $text-muted; }
.tl-hint { font-size: 11px; color: $text-faint; white-space: nowrap; }
.tl-section { font-size: 11px; color: $text-label; font-weight: bold; white-space: nowrap; }
.tl-bar { height: 12px; border-radius: 4px; background: #ffffff08; }
.tl-legend { gap: 6px 14px; }
.tl-legend-item { gap: 6px; }
.tl-swatch { border-radius: 2px; }
.tl-legend-text { font-size: 11px; color: $text-body; white-space: nowrap; }
.tl-legend-time { font-size: 11px; color: $text-faint; white-space: nowrap; }
.tl-features { gap: 6px; padding: 8px 10px; border-radius: 6px; border: 1px $border; background: #ffffff04; }
.tl-detail { gap: 18px; padding: 8px 10px; border-radius: 6px; border: 1px $border; background: #ffffff04; }
.tl-detail-col { gap: 4px; }
.tl-detail-title { font-size: 14px; color: $text; font-weight: bold; white-space: nowrap; }
.tl-key { font-size: 11px; color: $text-label; white-space: nowrap; width: 72px; }
.tl-value { font-size: 12px; color: $text-body; white-space: nowrap; }
.tl-chips { gap: 4px; }
.tl-chip { height: 22px; padding: 0 8px; border-radius: 11px; border: 1px $border; background: #ffffff08; cursor: pointer; }
.tl-chip:hover { background: $hover; }
.tl-chip.tl-selected { background: $accent-33; border: 1px $accent-text; }
.tl-chip-text { font-size: 11px; color: $text-field; white-space: nowrap; }
.tl-imported .tl-chip-text { color: $accent-text; }
)nss";

        constexpr float lane_height = 40.0f;
        constexpr float block_inset = 6.0f;
        constexpr float label_min_width = 46.0f;
        constexpr float min_tick_spacing = 70.0f;
        constexpr std::size_t max_ticks = 64;

        u32 color_of( std::string_view scope ) { return static_cast<u32>( std::hash<std::string_view>{}( scope ) % 8 ); }

        ui::layout_style absolute_at( float left, float top, float width, float height )
        {
            ui::layout_style l = row_layout();
            l.position = ui::position::absolute;
            l.inset.left = left;
            l.inset.top = top;
            l.width = ui::length::px( width );
            l.height = ui::length::px( height );
            l.overflow = ui::overflow::hidden;
            return l;
        }

        // 目盛りの間隔(1・2・5 × 10^n ms)
        float tick_step( float px_per_ms )
        {
            const float raw = min_tick_spacing / std::max( px_per_ms, 1e-6f );
            const float base = std::pow( 10.0f, std::floor( std::log10( raw ) ) );
            for( const float m : { 1.0f, 2.0f, 5.0f, 10.0f } )
            {
                if( base * m >= raw )
                {
                    return base * m;
                }
            }
            return base * 10.0f;
        }

        std::string ms_text( float ms )
        {
            return ms >= 1.0f ? std::format( "{:.2f} ms", ms ) : std::format( "{:.0f} µs", ms * 1000.0f );
        }

    }

    std::string_view pipeline_timeline::style_text() noexcept { return style; }

    pipeline_timeline::pipeline_timeline( ui::document& doc, ui::interaction& input, ui::node parent, const text_catalog& texts )
        : m_doc( doc ), m_input( input ), m_texts( texts )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_pipeline_timeline.nss", style );

        ui::layout_style root = column_layout();
        root.flex_grow = 1.0f;
        root.flex_shrink = 1.0f;
        root.flex_basis = ui::length::px( 0.0f );
        root.min_height = ui::length::px( 0.0f );
        root.min_width = ui::length::px( 0.0f );
        root.overflow = ui::overflow::hidden;
        m_root = m_doc.create( parent, "tl-root", root );

        // 上: 数字のカードとボタン
        const ui::node head = m_doc.create( m_root, "tl-head", row_layout() );
        const auto stat = [ & ]( std::string_view label ) {
            const ui::node card = m_doc.create( head, "tl-stat", column_layout() );
            const ui::node value = m_doc.create_text( card, "-" );
            m_doc.set_classes( value, "tl-stat-value" );
            m_doc.set_classes( m_doc.create_text( card, label ), "tl-stat-label" );
            return value;
        };
        m_total = stat( m_texts( "timeline.frame" ) );
        m_pass_count = stat( m_texts( "timeline.passes" ) );
        m_overlap = stat( m_texts( "timeline.overlap" ) );
        // 乗っているパスと、測っていない・開いていないときの説明(1 行ずつ)
        ui::layout_style info_layout = column_layout();
        info_layout.flex_grow = 1.0f;
        info_layout.flex_shrink = 1.0f;
        info_layout.flex_basis = ui::length::px( 0.0f );
        info_layout.min_width = ui::length::px( 0.0f );
        info_layout.overflow = ui::overflow::hidden;
        info_layout.gap = glm::vec2( 2.0f );
        const ui::node info = m_doc.create( head, info_layout );
        m_hover = m_doc.create_text( info, "" );
        m_doc.set_classes( m_hover, "tl-hover" );
        m_note = m_doc.create_text( info, "" );
        m_doc.set_classes( m_note, "tl-hint" );
        m_measure = m_doc.create( head, "tl-measure", row_layout() );
        m_measure_text = m_doc.create_text( m_measure, m_texts( "pipeline.measure" ) );
        m_doc.set_classes( m_measure_text, "tl-measure-text" );

        // 真ん中: 段の名前と、目盛り・段
        ui::layout_style body = row_layout();
        body.align_items = ui::align::stretch;
        body.overflow = ui::overflow::hidden;
        const ui::node row = m_doc.create( m_root, "tl-body", body );
        const ui::node labels = m_doc.create( row, "tl-labels", column_layout() );
        m_doc.create( labels, "tl-ruler-space", column_layout() );
        const auto lane_label = [ & ]( std::string_view name ) {
            const ui::node box = m_doc.create( labels, "tl-lane-label", column_layout() );
            m_doc.set_classes( m_doc.create_text( box, name ), "tl-lane-name" );
            const ui::node sum = m_doc.create_text( box, "" );
            m_doc.set_classes( sum, "tl-lane-sum" );
            return sum;
        };
        m_graphics_sum = lane_label( "Graphics" );
        m_compute_sum = lane_label( "Compute" );
        ui::layout_style track_layout = column_layout();
        track_layout.flex_grow = 1.0f;
        track_layout.flex_basis = ui::length::px( 0.0f );
        track_layout.min_width = ui::length::px( 0.0f );
        track_layout.flex_shrink = 1.0f;
        track_layout.overflow = ui::overflow::hidden;
        m_track = m_doc.create( row, "tl-track", track_layout );
        m_ruler = m_doc.create( m_track, "tl-ruler", column_layout() );
        m_graphics = m_doc.create( m_track, "tl-lane", column_layout() );
        m_compute = m_doc.create( m_track, "tl-lane", column_layout() );

        // 下: 左に機能ごとの時間、右に選んだパス(残りの高さ。それぞれスクロールする)
        ui::layout_style lower = row_layout();
        lower.align_items = ui::align::stretch;
        lower.flex_grow = 1.0f;
        lower.flex_shrink = 1.0f;
        lower.flex_basis = ui::length::px( 0.0f );
        lower.min_height = ui::length::px( 0.0f );
        lower.gap = glm::vec2( 10.0f );
        const ui::node bottom = m_doc.create( m_root, lower );
        const auto scroller = [ & ]( std::string_view classes, float grow, ui::flex_direction direction ) {
            ui::layout_style l = scroll_column();
            l.direction = direction;
            l.flex_grow = grow;
            l.flex_shrink = 1.0f;
            l.flex_basis = ui::length::px( 0.0f );
            if( direction == ui::flex_direction::row )
            {
                l.align_items = ui::align::start;
            }
            return m_doc.create( bottom, classes, l );
        };
        const ui::node feature_column = scroller( "tl-features", 1.0f, ui::flex_direction::column );
        m_doc.set_classes( m_doc.create_text( feature_column, m_texts( "timeline.by_feature" ) ), "tl-section" );
        ui::layout_style bar = row_layout();
        bar.align_items = ui::align::stretch;
        bar.overflow = ui::overflow::hidden;
        m_feature_bar = m_doc.create( feature_column, "tl-bar", bar );
        ui::layout_style legend = row_layout();
        legend.wrap = ui::flex_wrap::wrap;
        legend.flex_shrink = 1.0f;
        m_legend = m_doc.create( feature_column, "tl-legend", legend );
        m_detail = scroller( "tl-detail", 1.6f, ui::flex_direction::row );
        rebuild_detail();
    }

    pipeline_timeline::~pipeline_timeline()
    {
        m_doc.destroy( m_root );
    }

    ui::node pipeline_timeline::lane( render::queue_type queue ) const noexcept
    {
        return queue == render::queue_type::graphics ? m_graphics : m_compute;
    }

    void pipeline_timeline::show( const app::pipeline_report& report, const std::vector<render::rg_pass_timing>* timings )
    {
        // 前に選んでいたパス(名前と機能で探し直す)
        std::optional<std::pair<std::string, std::string>> was;
        if( m_selected )
        {
            was = std::make_pair( m_passes[ *m_selected ].scope, m_passes[ *m_selected ].name );
        }

        m_profile = make_pipeline_profile( report, timings );
        m_measured = m_profile.measured;
        const bool changed = m_profile.signature != m_signature;
        m_signature = m_profile.signature;

        for( pass& p : m_passes )
        {
            m_doc.destroy( p.block );
        }
        m_passes.clear();
        for( const profile_pass& p : m_profile.passes )
        {
            m_passes.push_back( { p } );
        }
        m_selected.reset();
        if( was )
        {
            for( std::size_t i = 0; i < m_passes.size(); ++i )
            {
                if( m_passes[ i ].scope == was->first && m_passes[ i ].name == was->second )
                {
                    m_selected = i;
                    break;
                }
            }
        }
        if( m_resource && *m_resource >= m_profile.resources.size() )
        {
            m_resource.reset();
        }

        const pipeline_profile& f = m_profile;
        m_doc.set_text( m_total, m_measured ? ms_text( f.total_ms() ) : std::string( "-" ) );
        m_doc.set_text( m_pass_count, f.culled ? std::format( "{}  ({} {})", m_passes.size(), m_texts( "pipeline.culled" ), f.culled )
                                               : std::format( "{}", m_passes.size() ) );
        m_doc.set_text( m_overlap, m_measured ? ms_text( f.overlap_ms ) : std::string( "-" ) );
        m_doc.set_text( m_graphics_sum, m_measured ? ms_text( f.graphics_ms ) : std::string() );
        m_doc.set_text( m_compute_sum, m_measured ? ms_text( f.compute_ms ) : std::string() );
        m_empty = false;
        refresh_note();
        m_doc.toggle_class( m_track, "tl-unmeasured", !m_measured );

        rebuild();
        m_view.set_content_end( content_end() );   // 中身の長さが変わっても行き過ぎない
        if( changed )
        {
            m_view.fit( false );
        }
        m_place_dirty = true;
        place_blocks();
        rebuild_detail();
        refresh_marks();
    }

    void pipeline_timeline::clear()
    {
        show( app::pipeline_report{}, nullptr );
        m_empty = true;
        refresh_note();
    }

    // 説明の 1 行: 開いていない・測っている・まだ測っていない
    void pipeline_timeline::refresh_note()
    {
        const std::string_view text = m_empty       ? m_texts( "timeline.empty" )
                                      : m_measuring ? m_texts( "timeline.measuring" )
                                      : m_measured  ? std::string_view()
                                                    : m_texts( "timeline.unmeasured" );
        if( m_doc.text( m_note ) != text )
        {
            m_doc.set_text( m_note, text );
        }
    }

    void pipeline_timeline::rebuild()
    {
        for( pass& p : m_passes )
        {
            const ui::node parent = lane( p.queue );
            p.block = m_doc.create( parent, std::format( "tl-block tl-c{}", color_of( p.scope ) ), absolute_at( 0.0f, block_inset, 1.0f, lane_height - block_inset * 2.0f ) );
            p.label = m_doc.create_text( p.block, p.name );
            m_doc.set_classes( p.label, "tl-block-text" );
        }

        // 機能ごとの時間(出てきた順)
        destroy_children( m_doc, m_feature_bar );
        destroy_children( m_doc, m_legend );
        for( const auto& [ scope, ms ] : m_profile.features )
        {
            ui::layout_style seg;
            seg.flex_grow = std::max( ms, 1e-4f );
            seg.flex_basis = ui::length::px( 0.0f );
            seg.min_width = ui::length::px( 0.0f );
            const ui::node s = m_doc.create( m_feature_bar, std::format( "tl-c{}", color_of( scope ) ), seg );
            m_doc.toggle_class( s, "tl-seg-dim", !m_measured );

            const ui::node item = m_doc.create( m_legend, "tl-legend-item", row_layout( 18.0f ) );
            m_doc.create( item, std::format( "tl-swatch tl-c{}", color_of( scope ) ), fixed_size( 10.0f ) );
            m_doc.set_classes( m_doc.create_text( item, scope ), "tl-legend-text" );
            if( m_measured )
            {
                m_doc.set_classes( m_doc.create_text( item, ms_text( ms ) ), "tl-legend-time" );
            }
        }
    }

    float pipeline_timeline::content_end() const noexcept
    {
        return std::max( m_profile.end_ms, 1e-3f );
    }

    float pipeline_timeline::track_width() const
    {
        const float w = m_doc.bounds( m_track ).width() / std::max( m_scale, 0.01f );
        return w > 1.0f ? w : 800.0f;   // 並べる前
    }

    void pipeline_timeline::place_blocks()
    {
        const float width = track_width();
        if( !m_place_dirty && width == m_placed_width )
        {
            return;
        }
        m_place_dirty = false;
        m_placed_width = width;
        const float px_per_ms = width / std::max( m_view.span(), 1e-6f );
        for( pass& p : m_passes )
        {
            const float left = ( p.start_ms - m_view.start() ) * px_per_ms;
            const float w = std::max( p.ms * px_per_ms, 2.0f );
            ui::layout_style& l = m_doc.edit_layout( p.block );
            l.inset.left = left;
            l.width = ui::length::px( w );
            l.display = p.ms > 0.0f || !m_measured ? ui::display::flex : ui::display::none;
            m_doc.edit_layout( p.label ).display = w >= label_min_width ? ui::display::flex : ui::display::none;
        }

        // 目盛り(測ったときだけ)。要素は使い回し、余ったものは隠す
        std::size_t used = 0;
        if( m_measured )
        {
            const float step = tick_step( px_per_ms );
            const float first = std::ceil( m_view.start() / step ) * step;
            for( float t = std::max( first, 0.0f ); t <= m_view.start() + m_view.span() && used < max_ticks; t += step, ++used )
            {
                if( used == m_ticks.size() )
                {
                    ui::layout_style l = absolute_at( 0.0f, 0.0f, 0.0f, 0.0f );
                    l.width = ui::length::automatic();
                    l.height = ui::length::percent( 100.0f );
                    l.align_items = ui::align::start;
                    l.overflow = ui::overflow::visible;
                    const ui::node box = m_doc.create( m_track, "tl-tick", l );
                    m_doc.move( box, m_track, m_ruler );   // 段より後ろ(段のブロックを押せるように)
                    const ui::node text = m_doc.create_text( box, "" );
                    m_doc.set_classes( text, "tl-tick-text" );
                    m_doc.edit_layout( text ).margin.top = 5.0f;
                    m_ticks.push_back( { .box = box, .text = text } );
                }
                const tick& k = m_ticks[ used ];
                ui::layout_style& l = m_doc.edit_layout( k.box );
                l.display = ui::display::flex;
                l.inset.left = ( t - m_view.start() ) * px_per_ms;
                const std::string label = step >= 1.0f   ? std::format( "{:.0f} ms", t )
                                          : step >= 0.1f ? std::format( "{:.1f} ms", t )
                                                         : std::format( "{:.0f} µs", t * 1000.0f );
                if( m_doc.text( k.text ) != label )
                {
                    m_doc.set_text( k.text, label );
                }
            }
        }
        for( std::size_t i = used; i < m_ticks.size(); ++i )
        {
            m_doc.edit_layout( m_ticks[ i ].box ).display = ui::display::none;
        }
    }

    void pipeline_timeline::rebuild_detail()
    {
        destroy_children( m_doc, m_detail );
        m_chips.clear();
        if( !m_selected )
        {
            m_doc.set_classes( m_doc.create_text( m_detail, m_texts( "pipeline.no_pass" ), {}, grow_layout() ), "tl-note" );
            return;
        }
        const pass& p = m_passes[ *m_selected ];
        const ui::node info = m_doc.create( m_detail, "tl-detail-col", column_layout() );
        m_doc.set_classes( m_doc.create_text( info, p.name ), "tl-detail-title" );
        const auto field = [ & ]( std::string_view key, std::string_view value ) {
            const ui::node r = m_doc.create( info, row_layout( 18.0f ) );
            m_doc.set_classes( m_doc.create_text( r, key ), "tl-key" );
            m_doc.set_classes( m_doc.create_text( r, value ), "tl-value" );
        };
        field( m_texts( "timeline.feature" ), p.scope );
        field( m_texts( "timeline.queue" ), p.queue == render::queue_type::graphics ? "Graphics" : "Compute" );
        if( m_measured )
        {
            const float total = m_profile.total_ms();
            field( m_texts( "timeline.gpu_time" ), ms_text( p.ms ) );
            field( m_texts( "timeline.share" ), std::format( "{:.1f} %", total > 0.0f ? p.ms / total * 100.0f : 0.0f ) );
            field( m_texts( "timeline.start" ), ms_text( p.start_ms - m_profile.begin_ms ) );
        }
        else
        {
            field( m_texts( "timeline.gpu_time" ), m_texts( "timeline.not_measured" ) );
        }

        const auto resources = [ & ]( std::string_view head, const std::vector<u32>& list ) {
            ui::layout_style col = column_layout();
            col.flex_grow = 1.0f;
            col.flex_basis = ui::length::px( 0.0f );
            col.min_width = ui::length::px( 0.0f );
            col.flex_shrink = 1.0f;
            const ui::node c = m_doc.create( m_detail, "tl-detail-col", col );
            m_doc.set_classes( m_doc.create_text( c, std::format( "{}  {}", head, list.size() ) ), "tl-section" );
            ui::layout_style wrap = row_layout();
            wrap.wrap = ui::flex_wrap::wrap;
            wrap.flex_shrink = 1.0f;
            const ui::node chips = m_doc.create( c, "tl-chips", wrap );
            if( list.empty() )
            {
                m_doc.set_classes( m_doc.create_text( chips, m_texts( "timeline.none" ) ), "tl-note" );
            }
            for( const u32 r : list )
            {
                const ui::node chip_box = m_doc.create( chips, "tl-chip", row_layout( 22.0f ) );
                m_doc.set_classes( m_doc.create_text( chip_box, r < m_profile.resources.size() ? m_profile.resources[ r ] : std::format( "#{}", r ) ), "tl-chip-text" );
                m_chips.push_back( { .box = chip_box, .resource = r } );
            }
        };
        resources( m_texts( "pipeline.reads" ), p.reads );
        resources( m_texts( "pipeline.writes" ), p.writes );
    }

    void pipeline_timeline::refresh_marks()
    {
        for( std::size_t i = 0; i < m_passes.size(); ++i )
        {
            const pass& p = m_passes[ i ];
            m_doc.toggle_class( p.block, "tl-selected", m_selected && *m_selected == i );
            const bool uses = m_resource && ( std::ranges::find( p.reads, *m_resource ) != p.reads.end() || std::ranges::find( p.writes, *m_resource ) != p.writes.end() );
            m_doc.toggle_class( p.block, "tl-uses", uses );
            const bool dim = m_resource ? !uses : !m_feature.empty() && p.scope != m_feature;
            m_doc.toggle_class( p.block, "tl-dim", dim );
        }
        for( const chip& c : m_chips )
        {
            m_doc.toggle_class( c.box, "tl-selected", m_resource && *m_resource == c.resource );
        }
    }

    void pipeline_timeline::set_feature( std::string_view id )
    {
        if( m_feature == id )
        {
            return;
        }
        m_feature = std::string( id );
        refresh_marks();
    }

    void pipeline_timeline::set_measuring( bool measuring )
    {
        m_doc.set_state( m_measure, ui::state_bit::disabled, measuring );
        if( measuring != m_measuring )
        {
            m_measuring = measuring;
            refresh_note();
        }
        const std::string_view text = m_texts( measuring ? "pipeline.measuring" : "pipeline.measure" );
        if( m_doc.text( m_measure_text ) != text )
        {
            m_doc.set_text( m_measure_text, text );
        }
    }

    void pipeline_timeline::process( const platform::input_state& raw, float scale, float delta_time )
    {
        m_measure_requested = false;
        m_feature_clicked.reset();
        m_scale = std::max( scale, 0.01f );

        const float width = track_width();
        const auto ms_per_px = [ & ] { return m_view.span() / width; };
        for( const ui::event& e : m_input.events() )
        {
            switch( e.type )
            {
            case ui::event_type::click:
                if( m_doc.within( e.target, m_measure ) )
                {
                    m_measure_requested = ( m_doc.state( m_measure ) & ui::state_bit::disabled ) == 0;
                    break;
                }
                for( const chip& c : m_chips )
                {
                    if( m_doc.within( e.target, c.box ) )
                    {
                        m_resource = m_resource && *m_resource == c.resource ? std::nullopt : std::optional<u32>( c.resource );
                        refresh_marks();
                        break;
                    }
                }
                for( std::size_t i = 0; i < m_passes.size(); ++i )
                {
                    if( m_doc.within( e.target, m_passes[ i ].block ) )
                    {
                        m_selected = i;
                        m_feature_clicked = m_passes[ i ].scope;
                        rebuild_detail();
                        refresh_marks();
                        break;
                    }
                }
                break;
            case ui::event_type::double_click:
                if( m_doc.within( e.target, m_track ) )
                {
                    m_view.fit( true );
                    m_place_dirty = true;
                }
                break;
            case ui::event_type::drag_start:
                m_dragging = m_doc.within( e.target, m_track );
                break;
            case ui::event_type::drag:
                if( m_dragging )
                {
                    m_view.pan( -e.delta.x / m_scale * ms_per_px() );   // 動かしている間はアニメーションをやめる
                    m_place_dirty = true;
                }
                break;
            case ui::event_type::drag_end:
                m_dragging = false;
                break;
            case ui::event_type::pointer_enter:
                for( const pass& p : m_passes )
                {
                    if( e.target == p.block )
                    {
                        m_doc.set_text( m_hover, m_measured ? std::format( "{}  ·  {}  ·  {}", p.name, p.scope, ms_text( p.ms ) ) : std::format( "{}  ·  {}", p.name, p.scope ) );
                    }
                }
                break;
            case ui::event_type::pointer_leave:
                for( const pass& p : m_passes )
                {
                    if( e.target == p.block )
                    {
                        m_doc.set_text( m_hover, "" );
                    }
                }
                break;
            default:
                break;
            }
        }

        // ホイール: カーソルの下の時刻(今見えている所)を動かさずに、目標の幅を変える(続けて回せば目標に掛け足す)
        const ui::rect area = m_doc.bounds( m_track );
        if( raw.wheel != 0.0f && area.contains( raw.cursor ) )
        {
            m_view.zoom( ( raw.cursor.x - area.min.x ) / m_scale / width, raw.wheel );
        }
        m_place_dirty = m_view.advance( delta_time ) || m_place_dirty;
        place_blocks();
    }
}
