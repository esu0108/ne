// ui::document: 要素の木、スタイルと中身の読み書き、結果、1 フレームの流れ
// (スタイルは document_style、動きは document_motion、並べ方は layout、描き方は document_paint)

#include "ne/ui/document.h"
#include "ne/ui/font_library.h"

#include "ne/core/assert.h"

#include "ui/markup_text.h"
#include "ui/document_nodes.h"
#include "ui/layout_engine.h"

#include <algorithm>
#include <utility>

namespace ne::ui
{
    document::document( text_system& typesetter ) : m_text( typesetter ), m_paint_cache( std::make_unique<paint_cache>() )
    {
        m_root = allocate();
        node_data& root_data = m_nodes[ m_root.index ];
        root_data.base_layout.direction = flex_direction::column;
        root_data.base_visual.hit_testable = false;
        root_data.layout = root_data.base_layout;
        root_data.visual = root_data.base_visual;
    }

    document::~document() = default;

    // --- 木 ---

    document::node_data* document::get( node n ) noexcept
    {
        if( n.index >= m_nodes.size() || !m_nodes[ n.index ].alive || m_nodes[ n.index ].generation != n.generation )
        {
            return nullptr;
        }
        return &m_nodes[ n.index ];
    }

    const document::node_data* document::get( node n ) const noexcept
    {
        return const_cast<document*>( this )->get( n );
    }

    bool document::alive( node n ) const noexcept
    {
        return get( n ) != nullptr;
    }

    bool document::matches( const selector& s, node n, state_flags extra ) const noexcept
    {
        const node_data* d = get( n );
        return d != nullptr && matches( s, d->classes, d->state | extra, d->parent, n.index );
    }

    node document::handle( u32 index ) const noexcept
    {
        if( index == no_node )
        {
            return {};
        }
        return { index, m_nodes[ index ].generation };
    }

    node document::allocate()
    {
        u32 index = 0;
        if( !m_free.empty() )
        {
            index = m_free.back();
            m_free.pop_back();
        }
        else
        {
            index = static_cast<u32>( m_nodes.size() );
            m_nodes.emplace_back();
        }
        node_data& n = m_nodes[ index ];
        const u32 generation = n.generation + 1;
        std::vector<u32> classes = std::move( n.classes );   // 確保した領域を使い回す
        classes.clear();
        n = node_data{};
        n.generation = generation;
        n.classes = std::move( classes );
        n.alive = true;
        ++m_statistics.nodes;
        return { index, generation };
    }

    void document::link( u32 index, u32 parent_node, u32 before )
    {
        node_data& n = m_nodes[ index ];
        node_data& p = m_nodes[ parent_node ];
        n.parent = parent_node;
        // 描き直す(自分と新しい先祖。自分のマークが今の番号でも、新しい先祖はまだかもしれない)
        n.paint_version = m_paint_cache->clock;
        touch_paint( parent_node );
        children_changed( parent_node );
        if( before == no_node )
        {
            n.previous = p.last_child;
            n.next = no_node;
            if( p.last_child != no_node )
            {
                m_nodes[ p.last_child ].next = index;
            }
            else
            {
                p.first_child = index;
            }
            p.last_child = index;
        }
        else
        {
            node_data& b = m_nodes[ before ];
            n.next = before;
            n.previous = b.previous;
            if( b.previous != no_node )
            {
                m_nodes[ b.previous ].next = index;
            }
            else
            {
                p.first_child = index;
            }
            b.previous = index;
        }
    }

    void document::unlink( u32 index )
    {
        node_data& n = m_nodes[ index ];
        if( n.parent == no_node )
        {
            return;
        }
        touch_paint( n.parent );
        children_changed( n.parent );
        node_data& p = m_nodes[ n.parent ];
        ( n.previous != no_node ? m_nodes[ n.previous ].next : p.first_child ) = n.next;
        ( n.next != no_node ? m_nodes[ n.next ].previous : p.last_child ) = n.previous;
        n.parent = n.previous = n.next = no_node;
    }

    void document::mark_dirty( u32 index )
    {
        // 自分と先祖のバージョンを上げる(前の結果を使わなくなる)
        while( index != no_node )
        {
            ++m_nodes[ index ].version;
            index = m_nodes[ index ].parent;
        }
    }

    void document::touch_paint( u32 index ) noexcept
    {
        // 先祖のマークが今の番号なら、その上もすでに付いている
        const u64 clock = m_paint_cache->clock;
        while( index != no_node && m_nodes[ index ].paint_version != clock )
        {
            m_nodes[ index ].paint_version = clock;
            index = m_nodes[ index ].parent;
        }
    }

    node document::create( node parent_node, const layout_style& box_style, const visual_style& paint_style )
    {
        if( !get( parent_node ) )
        {
            NE_ASSERT_FAIL( "無効な親" );
            return {};
        }
        const node n = allocate();
        node_data& data = m_nodes[ n.index ];
        data.base_layout = data.layout = box_style;
        data.base_visual = data.visual = paint_style;
        link( n.index, parent_node.index, no_node );
        mark_dirty( n.index );
        if( styles_cascade() )
        {
            request_restyle( n.index );   // 規則が合うかもしれない(先祖のクラスや状態)。親の文字のスタイルを受け継ぐ
        }
        return n;
    }

    node document::create( node parent_node, std::string_view classes, const layout_style& box_style, const visual_style& paint_style )
    {
        const node n = create( parent_node, box_style, paint_style );
        set_classes( n, classes );
        return n;
    }

    node document::create_text( node parent_node, std::string_view utf8, const text_content& content, const layout_style& box_style )
    {
        visual_style paint_style;
        paint_style.hit_testable = false;   // 文字そのものは選ばない(囲む要素が選ばれる)
        const node n = create( parent_node, box_style, paint_style );
        if( node_data* data = get( n ) )
        {
            if( m_spare_texts.empty() )
            {
                data->text = std::make_unique<text_node>();
            }
            else
            {
                data->text = std::move( m_spare_texts.back() );   // reset() 済み
                m_spare_texts.pop_back();
            }
            data->text->text = utf8;
            data->text->base = content;
            data->written_dirty = true;
            data->text_format = content;
            data->text->effects = content.style.has_effects();
            request_restyle( n.index );   // 範囲ごとのスタイルもここで求める
        }
        return n;
    }

    node document::create_rich_text( node parent_node, std::string_view markup, const text_content& content, const layout_style& box_style )
    {
        const node n = create_text( parent_node, {}, content, box_style );
        set_rich_text( n, markup );
        return n;
    }

    node document::create_image( node parent_node, const image_content& content, const layout_style& box_style )
    {
        const node n = create( parent_node, box_style, {} );
        if( node_data* data = get( n ) )
        {
            data->image = std::make_unique<image_content>( content );
        }
        return n;
    }

    node document::create_canvas( node parent_node, canvas_painter painter, const layout_style& box_style, const visual_style& paint_style )
    {
        const node n = create( parent_node, box_style, paint_style );
        if( node_data* data = get( n ) )
        {
            data->canvas = std::make_unique<canvas_painter>( std::move( painter ) );
        }
        return n;
    }

    void document::destroy_subtree( u32 index )
    {
        u32 child = m_nodes[ index ].first_child;
        while( child != no_node )
        {
            const u32 next = m_nodes[ child ].next;
            destroy_subtree( child );
            child = next;
        }
        node_data& n = m_nodes[ index ];
        n.alive = false;
        constexpr std::size_t max_spare_texts = 1024;   // 一覧を作り直すくらいの数(それより多くは持っておかない)
        if( n.text && m_spare_texts.size() < max_spare_texts )
        {
            n.text->reset();
            m_spare_texts.push_back( std::move( n.text ) );
        }
        n.text.reset();
        n.image.reset();
        n.canvas.reset();
        n.first_child = n.last_child = n.parent = n.previous = n.next = no_node;
        m_free.push_back( index );
        --m_statistics.nodes;
    }

    void document::destroy( node n )
    {
        if( !get( n ) || n == m_root )
        {
            return;
        }
        const u32 parent_node = m_nodes[ n.index ].parent;
        unlink( n.index );
        mark_dirty( parent_node );
        destroy_subtree( n.index );
    }

    void document::move( node n, node parent_node, node before )
    {
        if( !get( n ) || !get( parent_node ) || n == m_root )
        {
            return;
        }
        // 自分の子孫の下へは動かせない
        for( u32 p = parent_node.index; p != no_node; p = m_nodes[ p ].parent )
        {
            if( p == n.index )
            {
                NE_ASSERT_FAIL( "要素を自分の子孫の下へ動かせません" );
                return;
            }
        }
        if( before == n )
        {
            if( m_nodes[ n.index ].parent == parent_node.index )
            {
                return;   // 自分の前 = 今の位置(外してからつなぐと、外した自分の前につなごうとして木が壊れる)
            }
            before = {};
        }
        const node_data* b = get( before );
        if( b && b->parent != parent_node.index )
        {
            b = nullptr;
        }
        const u32 old_parent = m_nodes[ n.index ].parent;
        mark_dirty( old_parent );
        unlink( n.index );
        link( n.index, parent_node.index, b ? before.index : no_node );
        mark_dirty( n.index );
        if( sheets_have_ancestor_conditions() )
        {
            request_restyle_subtree( n.index );   // 先祖・親の条件の規則は、親が変わると合い方が変わる
        }
        else if( old_parent != parent_node.index && styles_cascade() )
        {
            request_restyle( n.index );   // 受け継ぐ値が変わりうる(変わったら子孫へ伝わる)
        }
        if( m_languages )
        {
            relayout_texts_in( n.index );   // 受け継ぐ言語が変わったかもしれない
        }
    }

    node document::parent( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d ? handle( d->parent ) : node{};
    }

    bool document::within( node n, node ancestor ) const noexcept
    {
        if( !ancestor.valid() )
        {
            return false;
        }
        for( node p = n; p.valid(); p = parent( p ) )
        {
            if( p == ancestor )
            {
                return true;
            }
        }
        return false;
    }

    node document::first_child( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d ? handle( d->first_child ) : node{};
    }

    node document::next_sibling( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d ? handle( d->next ) : node{};
    }

    // --- 1 フレーム ---

    void document::update( glm::vec2 viewport, float factor, float delta_time )
    {
        m_time += std::max( delta_time, 0.0f );
        m_statistics.laid_out = 0;
        m_statistics.measured = 0;
        m_statistics.text_layouts = 0;
        m_statistics.restyled = 0;
        layout_pass( viewport, factor );
        // 登録したウィジェットが並べた結果を読み、置き直したら同じ update() の中で並べ直す(時間は進めない。重なったまま描かない)
        for( int pass = 0; pass < max_component_passes; ++pass )
        {
            bool moved = false;
            const std::vector<document_component*> components = m_components;   // after_layout の中で登録が変わってもよい
            for( document_component* c : components )
            {
                if( std::find( m_components.begin(), m_components.end(), c ) != m_components.end() )
                {
                    moved |= c->after_layout();
                }
            }
            if( !moved )
            {
                break;
            }
            layout_pass( viewport, factor );
        }
    }

    void document::layout_pass( glm::vec2 viewport, float factor )
    {
        if( m_fonts && m_fonts->version() != m_fonts_version )   // 言語や系統が変わった
        {
            m_fonts_version = m_fonts->version();
            relayout_texts();
        }
        const glm::vec2 before = logical_viewport();
        if( factor != m_scale )
        {
            m_scale = factor;   // 結果は倍率ごとに覚えているので、すべて並べ直す
        }
        m_viewport = viewport;
        if( m_viewport_styles && logical_viewport() != before )
        {
            m_viewport_styles = false;   // 使っている要素があれば、計算し直すときにまた付く
            request_restyle_subtree( m_root.index );
        }
        restyle();   // スタイルシート・クラス・状態が変わった要素のスタイル(レイアウトに効くものが変われば並べ直しのマークを付ける)
        if( m_unmeasured_transitions )
        {
            measure_transition_targets();
        }
        advance_transitions();
        advance_animations();   // トランジションの後(その値の上に重ねる)
        node_data& root_data = m_nodes[ m_root.index ];
        root_data.position = glm::vec2( 0.0f );
        layout_engine engine( *this );
        engine.compute( m_root.index, { viewport, viewport }, true );
    }

    // --- スタイルと中身 ---

    namespace
    {
        const layout_style empty_layout{};
        const visual_style empty_visual{};
        const std::string empty_text;
    }

    const layout_style& document::layout( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d ? d->layout : empty_layout;
    }

    layout_style& document::edit_layout( node n )
    {
        node_data* d = get( n );
        NE_ASSERT( d );
        request_restyle( n.index );
        d->written_dirty = true;
        return d->base_layout;
    }

    void document::set_layout( node n, const layout_style& style )
    {
        if( node_data* d = get( n ) )
        {
            d->base_layout = style;
            d->written_dirty = true;
            request_restyle( n.index );
        }
    }

    const visual_style& document::visual( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d ? d->visual : empty_visual;
    }

    visual_style& document::edit_visual( node n )
    {
        node_data* d = get( n );
        NE_ASSERT( d );
        request_restyle( n.index );   // 並べ直すのは、枠線の太さが変わったときだけ(restyle_node)
        d->written_dirty = true;
        return d->base_visual;
    }

    void document::set_visual( node n, const visual_style& style )
    {
        if( node_data* d = get( n ) )
        {
            d->base_visual = style;
            d->written_dirty = true;
            request_restyle( n.index );
        }
    }

    // --- 表示とウィジェット ---

    // 自分か一番近い先祖が持つ項目の値(どこにも無ければ std::nullopt)
    template <class T>
    std::optional<T> document::nearest_visual( node n, std::optional<T> visual_style::* item ) const noexcept
    {
        for( const node_data* d = get( n ); d; d = d->parent != no_node ? &m_nodes[ d->parent ] : nullptr )
        {
            if( const std::optional<T>& value = d->shown_visual().*item )
            {
                return value;
            }
        }
        return std::nullopt;
    }

    bool document::displayed( node n ) const noexcept
    {
        if( !alive( n ) )
        {
            return false;
        }
        for( u32 i = n.index; i != no_node; i = m_nodes[ i ].parent )
        {
            if( m_nodes[ i ].layout.display == display::none )
            {
                return false;
            }
        }
        return true;
    }

    bool document::visible( node n ) const noexcept
    {
        return displayed( n ) && nearest_visual( n, &visual_style::visible ).value_or( true );
    }

    void document::add_component( document_component& component )
    {
        if( std::find( m_components.begin(), m_components.end(), &component ) == m_components.end() )
        {
            m_components.push_back( &component );
        }
    }

    void document::remove_component( document_component& component ) noexcept
    {
        std::erase( m_components, &component );
    }

    std::optional<rect> document::text_input_area() const
    {
        for( const document_component* c : m_components )
        {
            if( auto area = c->text_input_area() )
            {
                return area;
            }
        }
        return std::nullopt;
    }

    bool document::committed_composition() const
    {
        return std::any_of( m_components.begin(), m_components.end(), []( const document_component* c ) { return c->committed_composition(); } );
    }

    void document::set_text( node n, std::string_view content )
    {
        if( node_data* d = get( n ); d && d->text )
        {
            d->text->source.clear();
            replace_text( n.index, content );
        }
    }

    void document::set_rich_text( node n, std::string_view markup )
    {
        if( node_data* d = get( n ); d && d->text )
        {
            d->text->source.clear();
            replace_rich_text( n.index, markup );
        }
    }

    void document::set_markup_text( node n, std::string_view raw, bool rich )
    {
        if( node_data* d = get( n ); d && d->text )
        {
            d->text->source = raw;
            d->text->source_rich = rich;
            show_markup_text( n.index, d->text_format.collapse );
        }
    }

    // .nui に書いたままの文字を、空白と改行の扱い collapse で表示する文字にする
    void document::show_markup_text( u32 index, white_space_collapse collapse )
    {
        text_node& t = *m_nodes[ index ].text;
        t.source_collapse = collapse;
        const std::string shown = markup_text( t.source, collapse, t.source_rich );
        if( t.source_rich )
        {
            replace_rich_text( index, shown );
        }
        else
        {
            replace_text( index, shown );
        }
    }

    void document::replace_text( u32 index, std::string_view content )
    {
        text_node& t = *m_nodes[ index ].text;
        if( t.text == content && t.rich.empty() )
        {
            return;
        }
        t.text = content;
        if( !t.rich.empty() )
        {
            t.rich.clear();
            request_restyle( index );
        }
        mark_dirty( index );
    }

    void document::replace_rich_text( u32 index, std::string_view markup )
    {
        text_node& t = *m_nodes[ index ].text;
        rich_text parsed = parse_rich_text( markup );
        if( t.text == parsed.text && t.rich == parsed.spans )
        {
            return;
        }
        t.text = std::move( parsed.text );
        t.rich = std::move( parsed.spans );
        request_restyle( index );
        mark_dirty( index );
    }

    const document::inline_image* document::find_inline_image( std::string_view name ) const noexcept
    {
        return find_inline_image( image_name( name ) );
    }

    const document::inline_image* document::find_inline_image( image_name name ) const noexcept
    {
        const auto it = std::ranges::find( m_inline_images, name, &inline_image::name );
        return it == m_inline_images.end() ? nullptr : &*it;
    }

    void document::set_inline_image( std::string_view name, u32 texture, glm::vec2 size )
    {
        const image_name id( name );
        auto it = std::ranges::find( m_inline_images, id, &inline_image::name );
        if( it == m_inline_images.end() )
        {
            it = m_inline_images.insert( m_inline_images.end(), { id, shader::invalid_index, glm::vec2( 0.0f ) } );
        }
        else if( it->texture == texture && it->size == size )
        {
            return;
        }
        it->texture = texture;
        it->size = size;
        // 画像を使うリッチテキストのスタイルを計算し直し(大きさが変われば並べ直す)、背景・枠に使う要素を描き直す
        for( u32 i = 0; i < m_nodes.size(); ++i )
        {
            const node_data& d = m_nodes[ i ];
            if( d.alive && ( d.visual.background_image.image == id || d.visual.border_image.image == id ) )
            {
                touch_paint( i );
            }
            if( d.alive && d.text && std::any_of( d.text->rich.begin(), d.text->rich.end(), [ & ]( const rich_text_span& s ) { return s.format.image == name; } ) )
            {
                request_restyle( i );
            }
        }
    }

    const std::string& document::text( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d && d->text ? d->text->text : empty_text;
    }

    const text_content* document::text_settings( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d && d->text ? &d->text_format : nullptr;
    }

    color document::shown_text_color( node n ) const noexcept
    {
        const text_content* content = text_settings( n );
        return nearest_visual( n, &visual_style::text_color ).value_or( content ? content->style.fill : color::white() );
    }

    std::optional<color> document::shown_caret_color( node n ) const noexcept
    {
        return nearest_visual( n, &visual_style::caret_color ).value_or( auto_color{} ).fixed;
    }

    std::optional<color> document::shown_selection_color( node n ) const noexcept
    {
        return nearest_visual( n, &visual_style::selection_color ).value_or( auto_color{} ).fixed;
    }

    void document::set_text_content( node n, const text_content& content )
    {
        if( node_data* d = get( n ); d && d->text )
        {
            d->text->base = content;
            d->written_dirty = true;
            request_restyle( n.index );
        }
    }

    void document::set_canvas( node n, canvas_painter painter )
    {
        if( node_data* d = get( n ); d && d->canvas )
        {
            *d->canvas = std::move( painter );   // 描く中身だけなので並べ直さない
            touch_paint( n.index );
        }
    }

    void document::set_image( node n, const image_content& content )
    {
        if( node_data* d = get( n ); d && d->image )
        {
            *d->image = content;
            mark_dirty( n.index );
            touch_paint( n.index );
        }
    }

    void document::set_fonts( const font_library& library )
    {
        m_fonts = &library;
        m_fonts_version = library.version();
        relayout_texts();
    }

    std::span<const font* const> document::fonts_for( const text_content& content, std::string_view tag ) const
    {
        return fonts_for_family( content.family, tag );
    }

    std::span<const font* const> document::fonts_for_family( std::string_view family, std::string_view tag ) const
    {
        return m_fonts ? m_fonts->fonts( family, tag ) : std::span<const font* const>();
    }

    void document::set_language( node n, std::string_view tag )
    {
        node_data* d = get( n );
        if( !d || d->language == tag )
        {
            return;
        }
        d->language = tag;
        m_languages = true;
        relayout_texts_in( n.index );
    }

    const std::string& document::language( node n ) const noexcept
    {
        static const std::string none;
        const node_data* d = get( n );
        return d ? d->language : none;
    }

    void document::set_tooltip( node n, std::string_view text )
    {
        if( node_data* d = get( n ) )
        {
            d->tooltip = text;
        }
    }

    const std::string& document::tooltip( node n ) const noexcept
    {
        static const std::string none;
        const node_data* d = get( n );
        return d ? d->tooltip : none;
    }

    std::string_view document::effective_language( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d ? effective_language( *d ) : std::string_view();
    }

    std::string_view document::effective_language( const node_data& n ) const noexcept
    {
        if( !m_languages )
        {
            return {};
        }
        for( const node_data* p = &n;; p = &m_nodes[ p->parent ] )
        {
            if( !p->language.empty() )
            {
                return p->language;
            }
            if( p->parent == no_node )
            {
                return {};
            }
        }
    }

    void document::relayout_texts_in( u32 index )
    {
        const node_data& d = m_nodes[ index ];
        if( d.text )
        {
            mark_dirty( index );
        }
        for( u32 c = d.first_child; c != no_node; c = m_nodes[ c ].next )
        {
            relayout_texts_in( c );
        }
    }

    void document::relayout_texts()
    {
        for( u32 i = 0; i < m_nodes.size(); ++i )
        {
            if( m_nodes[ i ].alive && m_nodes[ i ].text )
            {
                m_nodes[ i ].text->shaping.clear();   // 同じフォントの中身が替わったかもしれない
                mark_dirty( i );
            }
        }
    }

    void document::set_scroll( node n, glm::vec2 offset )
    {
        if( node_data* d = get( n ) )
        {
            // 範囲に収める(並べ直さない。子の位置は描くときにずらす)
            const glm::vec2 clamped = glm::clamp( offset, glm::vec2( 0.0f ), scroll_range( n ) );
            if( clamped != d->scroll )
            {
                d->scroll = clamped;
                touch_paint( n.index );
            }
        }
    }

    glm::vec2 document::scroll( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d ? d->scroll : glm::vec2( 0.0f );
    }

    glm::vec2 document::scroll_range( node n ) const noexcept
    {
        const node_data* d = get( n );
        return d && m_scale > 0.0f ? scroll_room( d->layout.overflow, d->content_extent, d->size ) / m_scale : glm::vec2( 0.0f );
    }

    // --- 結果 ---

    rect document::bounds( node n ) const noexcept
    {
        const node_data* d = get( n );
        if( !d )
        {
            return {};
        }
        glm::vec2 position = d->position;
        for( u32 p = d->parent; p != no_node; p = m_nodes[ p ].parent )
        {
            position += m_nodes[ p ].position - m_nodes[ p ].scroll * m_scale;
        }
        return rect::from_size( position, d->size );
    }

    rect document::content_bounds( node n ) const noexcept
    {
        const node_data* d = get( n );
        if( !d )
        {
            return {};
        }
        const rect outer = bounds( n );
        const edges inset = inner_edges( d->layout, d->visual, m_scale );
        return { outer.min + glm::vec2( inset.left, inset.top ), outer.max - glm::vec2( inset.right, inset.bottom ) };
    }

    const text_layout* document::text_layout_of( node n ) const noexcept
    {
        const node_data* d = get( n );
        if( !d || !d->text )
        {
            return nullptr;
        }
        return &d->text->entries[ d->text->final_entry ].layout;
    }
}
