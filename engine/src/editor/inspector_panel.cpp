#include "inspector_panel.h"

#include "ne/core/log.h"
#include "ne/scene/components.h"
#include "ne/scene/entity_state.h"
#include "ne/scene/scene_file.h"

#include "editor_theme.h"
#include "entity_label.h"
#include "panel_helpers.h"

#include <algorithm>
#include <format>

namespace ne::editor
{
    namespace
    {
        using reflect::kind;
        using reflect::type_info;

        constexpr u32 menu_remove = 1;
        constexpr u32 menu_revert = 2;
        constexpr u32 menu_up = 3;
        constexpr u32 menu_down = 4;
        constexpr u32 menu_duplicate = 5;
        constexpr u32 menu_delete = 6;
        constexpr u32 menu_add_first = 100;

        constexpr std::string_view style = R"nss(
.insp-scroll { padding: 6px 8px; gap: 4px; }
.insp-name-row { gap: 6px; padding-bottom: 6px; }
.insp-id { font-size: 11px; color: $text-faint; white-space: nowrap; }
.insp-note { font-size: 12px; color: $text-muted; padding: 6px 2px; }
.insp-section { gap: 3px; padding-bottom: 6px; }
.insp-header { gap: 4px; height: 24px; padding: 0 4px; border-radius: 4px; background: $hover-soft; cursor: pointer; }
.insp-header:hover { background: $hover; }
.insp-header-text { font-size: 12px; color: $text; font-weight: bold; white-space: nowrap; }
.insp-added { font-size: 11px; color: $accent-light; white-space: nowrap; }
.insp-chevron { width: 11px; height: 11px; color: $text-muted; }
.insp-row { gap: 6px; min-height: 22px; }
.insp-marker { width: 2px; height: 16px; border-radius: 1px; }
.insp-overridden .insp-marker { background: $accent; }
.insp-label-box { height: 20px; }
.insp-label { font-size: 12px; color: $text-label; white-space: nowrap; }
.insp-overridden .insp-label { color: $text; font-weight: bold; }
.insp-sub { font-size: 12px; color: $text-label; white-space: nowrap; }
.insp-prefab { gap: 5px; padding: 6px; border-radius: 5px; background: $accent-14; }
.insp-prefab-text { font-size: 12px; color: #9fc0ff; white-space: nowrap; }
.insp-buttons { gap: 4px; }
.insp-button { height: 22px; padding: 0 8px; border-radius: 4px; border: 1px $border; background: #ffffff08; justify-content: center; cursor: pointer; }
.insp-button:hover { background: $hover; }
.insp-button-text { font-size: 12px; color: $text-body; white-space: nowrap; }
.insp-removed { gap: 6px; padding: 2px 4px; }
.insp-add { height: 26px; margin-top: 6px; border-radius: 5px; border: 1px $border; justify-content: center; cursor: pointer; }
.insp-add:hover { background: $hover-faint; }
.insp-add-text { font-size: 12px; color: $text-body; white-space: nowrap; }
)nss";

        std::string prefab_source_name( const asset_services* assets, const scene::scene_asset& source, std::string_view none )
        {
            if( !source.id() )
            {
                return std::string( none );
            }
            const asset::asset_entry* entry = assets != nullptr ? assets->find_or_null( source.id() ) : nullptr;
            return entry != nullptr ? entry->source : source.id().to_string();
        }
    }

    inspector_panel::inspector_panel( const inspector_panel_context& context )
        : m_doc( context.doc ),
          m_input( context.input ),
          m_texts( context.texts ),
          m_registry( context.registry ),
          m_components( context.components ),
          m_clipboard( context.clipboard ),
          m_services{ .doc = context.doc,
                      .input = context.input,
                      .root = context.root,
                      .texts = context.texts,
                      .registry = context.registry,
                      .assets = context.assets,
                      .clipboard = context.clipboard },
          m_content( context.content ),
          m_menu( context.root )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_inspector.nss", style );
        m_field_sheet = field_editor_sheet( m_doc );   // 名前のフィールド(.insp-field)と .insp-hidden はウィジェットと同じ見た目
        m_doc.edit_layout( m_content ).direction = ui::flex_direction::column;
        ui::layout_style scroll = column_layout();
        scroll.flex_grow = 1.0f;
        scroll.flex_basis = ui::length::px( 0.0f );
        scroll.min_height = ui::length::px( 0.0f );
        scroll.flex_shrink = 1.0f;
        scroll.overflow = ui::overflow::scroll;
        m_scroll = m_doc.create( m_content, "insp-scroll", scroll );
        m_body = m_doc.create( m_scroll, column_layout() );
        rebuild();
    }

    inspector_panel::~inspector_panel()
    {
        clear();
    }

    bool inspector_panel::typing() const noexcept
    {
        return ( m_name && m_name->focused() ) ||
               std::ranges::any_of( m_bindings, []( const std::unique_ptr<binding>& b ) { return b->editor && b->editor->typing(); } );
    }

    bool inspector_panel::interacting() const noexcept
    {
        return typing() || std::ranges::any_of( m_bindings, []( const std::unique_ptr<binding>& b ) { return b->editor && b->editor->interacting(); } );
    }

    // --- 作り直す ---

    void inspector_panel::signature_of( std::string& out, const type_info& type, const void* value ) const
    {
        switch( type.kind )
        {
        case kind::structure:
            for( const reflect::field_info& f : type.fields )
            {
                signature_of( out, *f.type, f.in( value ) );
            }
            break;
        case kind::optional:
            out += type.has_value( value ) ? 'o' : '-';
            if( type.has_value( value ) )
            {
                signature_of( out, *type.element, type.value_of( value ) );
            }
            break;
        case kind::variant:
        {
            const std::size_t index = type.variant_index( value );
            out += std::format( "v{}", index );
            signature_of( out, *type.alternatives[ index ], type.variant_value( value ) );
            break;
        }
        case kind::array:
        {
            const std::size_t count = type.array_size( value );
            out += std::format( "a{}(", count );
            for( std::size_t i = 0; i < count; ++i )
            {
                signature_of( out, *type.element, type.array_at( const_cast<void*>( value ), i ) );
            }
            out += ')';
            break;
        }
        default: break;
        }
    }

    // 形: 主・ほかの選んだもの・プレハブのルートかパーツか・見せるコンポーネント・optional の有無・variant の選択肢・配列の数
    std::string inspector_panel::signature() const
    {
        if( m_entity == entt::null || !m_registry.valid( m_entity ) )
        {
            return "none";
        }
        std::string out = std::format( "{}:{}", entt::to_integral( m_entity ), m_others.size() );
        for( const entt::entity o : m_others )
        {
            out += std::format( ",{}", entt::to_integral( o ) );
        }
        if( const scene::prefab_instance* instance = m_registry.try_get<scene::prefab_instance>( m_entity ) )
        {
            out += instance->built ? "P" : "p";
        }
        if( m_registry.all_of<scene::prefab_part>( m_entity ) )
        {
            out += 'q';
        }
        for( const scene::component_info& c : m_components.components() )
        {
            const void* value = c.find( m_registry, m_entity );
            if( value == nullptr )
            {
                continue;
            }
            out += '|';
            out += c.name;
            for( const entt::entity o : m_others )
            {
                out += c.find( m_registry, o ) != nullptr ? '+' : '!';
            }
            signature_of( out, *c.type, value );
        }
        return out;
    }

    void inspector_panel::clear()
    {
        m_menu.close();       // 開いたメニューは作り直す前の項目を指している
        m_bindings.clear();   // ウィジェット(text_field など)を要素より先に壊す
        m_sections.clear();
        m_buttons.clear();
        m_name.reset();
        while( const ui::node child = m_doc.first_child( m_body ) )
        {
            m_doc.destroy( child );
        }
        m_add = {};
        m_override_count = {};
    }

    void inspector_panel::rebuild()
    {
        ++m_rebuilds;
        clear();
        m_signature = signature();
        m_marks.clear();
        if( m_entity == entt::null || !m_registry.valid( m_entity ) )
        {
            m_doc.set_classes( m_doc.create_text( m_body, m_texts( "inspector.select_entity" ) ), "insp-note" );
            return;
        }
        if( m_others.empty() )
        {
            m_marks.reset_baseline();   // 読み直したプレハブを使うように
            refresh_overrides();
        }
        build_header();
        build_prefab();
        for( const scene::component_info& c : m_components.components() )
        {
            void* value = c.get( m_registry, m_entity );
            if( value == nullptr ||
                ( !m_others.empty() && ( c.name == "name" || !std::ranges::all_of( m_others, [ & ]( entt::entity o ) { return c.find( m_registry, o ) != nullptr; } ) ) ) )
            {
                continue;   // いくつか選んでいれば、全部が持つものだけ(名前は除く)
            }
            if( m_others.empty() && c.name == "name" )
            {
                continue;   // 名前は上のフィールド
            }
            section s{ .component = &c };
            const ui::node box = m_doc.create( m_body, "insp-section", column_layout() );
            s.header = m_doc.create( box, "insp-header", row_layout() );
            const bool closed = m_collapsed.contains( std::string( c.name ) );
            m_doc.set_classes( m_doc.create_icon( s.header, closed ? "chevron-right" : "chevron-down" ), "insp-chevron" );
            m_doc.set_classes( m_doc.create_text( s.header, c.name ), "insp-header-text" );
            s.added = m_doc.create_text( s.header, m_texts( "prefab.added_mark" ) );
            m_doc.set_classes( s.added, "insp-added insp-hidden" );
            s.body = m_doc.create( box, column_layout() );
            if( closed )
            {
                m_doc.add_class( s.body, "insp-hidden" );
            }
            ui::layout_style& body = m_doc.edit_layout( s.body );
            body.gap = glm::vec2( 3.0f );
            body.padding.left = 4.0f;
            if( c.type->kind == kind::structure )
            {
                for( std::size_t i = 0; i < c.type->fields.size(); ++i )
                {
                    const reflect::field_info& f = c.type->fields[ i ];
                    build_fields( s.body, c, i, { step{ .kind = step::kind_t::field, .field = &f } }, *f.type, f.in( value ), f.name, 0 );
                }
            }
            m_sections.push_back( s );
        }
        for( const std::string_view component : m_marks.removed_components() )   // ウィジェットから外したコンポーネント
        {
            const ui::node row = m_doc.create( m_body, "insp-removed", row_layout() );
            m_doc.set_classes( m_doc.create_text( row, m_texts.format( "prefab.removed_component", component ), {}, grow_layout() ), "insp-prefab-text" );
            make_button( row, m_texts( "prefab.restore" ), button_action::restore, std::string( component ) );
        }
        if( m_others.empty() )
        {
            m_add = m_doc.create( m_body, "insp-add", row_layout() );
            m_doc.set_classes( m_doc.create_text( m_add, m_texts( "inspector.add_component" ) ), "insp-add-text" );
        }
        mark_overrides();
    }

    void inspector_panel::build_header()
    {
        if( !m_others.empty() )
        {
            m_doc.set_classes( m_doc.create_text( m_body, m_texts.format( "inspector.multiple", m_others.size() + 1, entity_label( m_registry, m_entity ) ) ),
                               "insp-note" );
            return;
        }
        const ui::node row = m_doc.create( m_body, "insp-name-row", row_layout() );
        ui::layout_style field = grow_layout();
        field.height = ui::length::px( 24.0f );
        m_name = std::make_unique<ui::text_field>( m_doc, m_input, row, editor_field_options( 12.0f, m_clipboard, m_texts( "inspector.name" ) ), field );
        m_doc.add_class( m_name->box(), "insp-field" );
        m_doc.set_classes( m_doc.create_text( row, std::format( "#{}", entt::to_entity( m_entity ) ) ), "insp-id" );
        m_name_commit.reset();
        sync_name();
    }

    ui::node inspector_panel::make_button( ui::node parent, std::string_view text, button_action action, std::string component )
    {
        const ui::node box = m_doc.create( parent, "insp-button", row_layout() );
        m_doc.set_classes( m_doc.create_text( box, text ), "insp-button-text" );
        m_buttons.push_back( { .box = box, .action = action, .component = std::move( component ) } );
        return box;
    }

    void inspector_panel::build_prefab()
    {
        if( !m_marks.instance_root() && !m_marks.location() )
        {
            return;
        }
        const ui::node box = m_doc.create( m_body, "insp-prefab", column_layout() );
        const std::string_view none = m_texts( "inspector.none" );
        if( m_marks.instance_root() )
        {
            const scene::prefab_instance& root = m_registry.get<scene::prefab_instance>( m_entity );
            std::string line = std::format( "{}: {}", m_texts( "prefab.label" ), prefab_source_name( m_services.assets, root.source, none ) );
            if( !root.built )
            {
                line += std::format( "({})", m_texts( "prefab.loading" ) );
            }
            else if( root.source.get() == nullptr )
            {
                line += std::format( "({})", m_texts( "prefab.unreadable" ) );
            }
            m_doc.set_classes( m_doc.create_text( box, line ), "insp-prefab-text" );
            m_override_count = m_doc.create_text( box, "" );
            m_doc.set_classes( m_override_count, "insp-prefab-text" );
            const ui::node row = m_doc.create( box, "insp-buttons", row_layout() );
            make_button( row, m_texts( "prefab.rebuild" ), button_action::rebuild );
            make_button( row, m_texts( "prefab.revert_all" ), button_action::revert_all );
            if( root.built )
            {
                make_button( row, m_texts( "prefab.unpack" ), button_action::unpack );
            }
            return;
        }
        const scene::prefab_location& location = *m_marks.location();
        const scene::prefab_instance* root = m_registry.try_get<scene::prefab_instance>( location.instance );
        std::string path;
        for( const u64 id : location.part )
        {
            path += std::format( " {}", id );
        }
        m_doc.set_classes( m_doc.create_text( box, m_texts.format( "prefab.part", root != nullptr ? prefab_source_name( m_services.assets, root->source, none ) : std::string(),
                                                                   std::format( "[{} ]", path ) ) ),
                           "insp-prefab-text" );
        make_button( m_doc.create( box, "insp-buttons", row_layout() ), m_texts( "prefab.select_root" ), button_action::select_root );
    }

    inspector_panel::binding& inspector_panel::add_row( ui::node parent, const scene::component_info& c, std::optional<std::size_t> top,
                                                        std::vector<step> path, const type_info& type, std::string_view label, u32 depth )
    {
        auto b = std::make_unique<binding>();
        b->component = &c;
        b->top_field = top;
        b->type = &type;
        if( !path.empty() && path.back().kind == step::kind_t::element )
        {
            b->element = path.back().index;
        }
        b->path = std::move( path );
        b->row = m_doc.create( parent, "insp-row", row_layout() );
        m_doc.set_classes( m_doc.create( b->row ), "insp-marker" );
        ui::layout_style label_layout = row_layout();
        label_layout.width = ui::length::percent( 36.0f );
        label_layout.padding.left = 10.0f * static_cast<float>( depth );
        b->label = m_doc.create( b->row, "insp-label-box", label_layout );
        b->label_text = m_doc.create_text( b->label, label );
        m_doc.set_classes( b->label_text, type.kind == kind::structure ? "insp-sub" : "insp-label" );
        ui::layout_style editors = grow_layout();
        editors.direction = ui::flex_direction::row;
        editors.align_items = ui::align::center;
        editors.gap = glm::vec2( 4.0f );
        const reflect::field_info* field = !b->path.empty() && b->path.back().kind == step::kind_t::field ? b->path.back().field : nullptr;
        b->editor = make_field_editor( type, m_services, m_doc.create( b->row, editors ), field != nullptr ? field->editor : std::string_view() );
        m_bindings.push_back( std::move( b ) );
        return *m_bindings.back();
    }

    // 項目の行を作り、コンテナ(構造体・optional・variant・配列)なら中身の行を字下げして続ける
    void inspector_panel::build_fields( ui::node parent, const scene::component_info& c, std::optional<std::size_t> top, std::vector<step> path,
                                        const type_info& type, void* value, std::string_view label, u32 depth )
    {
        binding& made = add_row( parent, c, top, path, type, label, depth );
        if( made.editor )
        {
            made.editor->set_owner( owner( made ) );
            made.editor->show( value );
        }
        if( !path.empty() && path.back().kind == step::kind_t::field && !path.back().field->editor.empty() )
        {
            return;   // 項目のウィジェットが中身も見せる
        }
        const auto child = [ & ]( step s ) {
            std::vector<step> inner = path;
            inner.push_back( s );
            return inner;
        };
        switch( type.kind )
        {
        case kind::structure:
            for( const reflect::field_info& f : type.fields )
            {
                build_fields( parent, c, top, child( { .kind = step::kind_t::field, .field = &f } ), *f.type, f.in( value ), f.name, depth + 1 );
            }
            break;
        case kind::optional:
            if( type.has_value( value ) )
            {
                build_fields( parent, c, top, child( { .kind = step::kind_t::optional, .container = &type } ), *type.element,
                              const_cast<void*>( type.value_of( value ) ), "", depth + 1 );
            }
            break;
        case kind::variant:
        {
            const type_info& current = *type.alternatives[ type.variant_index( value ) ];
            void* inside = const_cast<void*>( type.variant_value( value ) );
            const std::vector<step> inner = child( { .kind = step::kind_t::variant, .container = &type } );
            if( current.kind == kind::structure )
            {
                for( const reflect::field_info& f : current.fields )   // 構造体の選択肢は見出しを付けずに項目を並べる
                {
                    std::vector<step> deeper = inner;
                    deeper.push_back( { .kind = step::kind_t::field, .field = &f } );
                    build_fields( parent, c, top, std::move( deeper ), *f.type, f.in( inside ), f.name, depth + 1 );
                }
            }
            else
            {
                build_fields( parent, c, top, inner, current, inside, "", depth + 1 );
            }
            break;
        }
        case kind::array:
            for( std::size_t i = 0; i < type.array_size( value ); ++i )
            {
                build_fields( parent, c, top, child( { .kind = step::kind_t::element, .container = &type, .index = i } ), *type.element, type.array_at( value, i ),
                              std::format( "[{}]", i ), depth + 1 );
            }
            break;
        default: break;
        }
    }

    // --- 値 ---

    void* inspector_panel::resolve( const scene::component_info& c, std::span<const step> path, entt::entity e ) const
    {
        void* v = c.get( m_registry, e );
        for( const step& s : path )
        {
            if( v == nullptr )
            {
                return nullptr;
            }
            switch( s.kind )
            {
            case step::kind_t::field: v = s.field->in( v ); break;
            case step::kind_t::optional: v = s.container->has_value( v ) ? const_cast<void*>( s.container->value_of( v ) ) : nullptr; break;
            case step::kind_t::variant: v = const_cast<void*>( s.container->variant_value( v ) ); break;
            case step::kind_t::element: v = s.index < s.container->array_size( v ) ? s.container->array_at( v, s.index ) : nullptr; break;
            }
        }
        return v;
    }

    // 直した項目に edited があれば、同じ操作で所有者を直す(ほかの選んだものへコピーした後も)
    void inspector_panel::write_back( const binding& b )
    {
        const reflect::field_info* field = !b.path.empty() && b.path.back().kind == step::kind_t::field ? b.path.back().field : nullptr;
        const auto edited = [ & ]( entt::entity e ) {
            if( field != nullptr && field->edited != nullptr )
            {
                if( void* o = resolve( *b.component, std::span( b.path ).first( b.path.size() - 1 ), e ) )
                {
                    field->edited( o );
                }
            }
        };
        edited( m_entity );
        b.component->touch( m_registry, m_entity );
        m_override_timer = 0.0f;   // 上書きのマークを求め直す
        if( m_others.empty() )
        {
            return;
        }
        const scene::entity_state_codec codec( m_registry );
        for( const entt::entity o : m_others )
        {
            if( codec.copy_field( m_registry, m_components, b.component->name, b.top_field, m_entity, o ) )
            {
                edited( o );
            }
        }
    }

    void inspector_panel::sync_name()
    {
        if( !m_name || m_name->focused() )
        {
            return;
        }
        const scene::entity_name* name = m_registry.try_get<scene::entity_name>( m_entity );
        const std::string_view now = name != nullptr ? std::string_view( name->value ) : std::string_view();
        if( m_name->text() != now )
        {
            m_name->set_text( now );
        }
    }

    // --- プレハブ ---

    void inspector_panel::refresh_overrides()
    {
        m_override_timer = 0.3f;   // 外(ギズモなど)で変えたものも、しばらくしたらマークに出す
        m_marks.refresh( m_registry, m_components, m_others.empty() ? m_entity : entt::null );
    }

    void inspector_panel::mark_overrides()
    {
        if( m_override_count )
        {
            const std::string text = m_texts.format( "prefab.overrides", m_marks.overrides().size() );
            if( m_doc.text( m_override_count ) != text )
            {
                m_doc.set_text( m_override_count, text );
            }
        }
        for( const std::unique_ptr<binding>& b : m_bindings )
        {
            if( b->path.size() == 1 && b->path[ 0 ].kind == step::kind_t::field )
            {
                const bool changed_here = m_marks.find( b->component->name, b->path[ 0 ].field->name, scene::prefab_change::set_field ) != nullptr;
                if( m_doc.has_class( b->row, "insp-overridden" ) != changed_here )
                {
                    m_doc.toggle_class( b->row, "insp-overridden", changed_here );
                }
            }
        }
        for( const section& s : m_sections )
        {
            const bool added = m_marks.find( s.component->name, {}, scene::prefab_change::add_component ) != nullptr;
            if( m_doc.has_class( s.added, "insp-hidden" ) == added )
            {
                m_doc.toggle_class( s.added, "insp-hidden", !added );
            }
        }
    }

    void inspector_panel::handle_buttons()
    {
        for( const action_button& b : m_buttons )
        {
            if( !m_input.clicked( b.box ) )
            {
                continue;
            }
            switch( b.action )
            {
            case button_action::rebuild: scene::rebuild_prefab_instance( m_registry, m_components, m_entity ); break;
            case button_action::revert_all: scene::revert_prefab_instance( m_registry, m_components, m_entity ); break;
            case button_action::unpack:
                if( !scene::unpack_prefab_instance( m_registry, m_entity ) )
                {
                    log_warning( "{}", m_texts( "prefab.unpack_failed" ) );
                }
                break;
            case button_action::select_root: m_select = m_marks.instance(); break;
            case button_action::restore: (void)scene::revert_prefab_override( m_registry, m_components, m_entity, b.component ); break;
            }
            m_reshape = true;
            return;   // ボタンの並びが変わるかもしれない
        }
    }

    // --- ドラッグで入れる ---

    void inspector_panel::handle_drop( const editor_frame& frame )
    {
        const bool active = !frame.drag.empty();
        if( !active && !m_drag_shown )
        {
            return;
        }
        m_drag_shown = active;
        const bool released = std::ranges::any_of( frame.raw.pointer_events, []( const platform::pointer_event& e ) {
            return e.button == platform::mouse_button::left && !e.down;
        } );
        for( const std::unique_ptr<binding>& b : m_bindings )
        {
            if( !b->editor )
            {
                continue;
            }
            const bool ok = active && b->editor->accepts( frame.drag );
            b->drop_ok = ok;
            if( b->editor->mark_drop( ok, frame.raw.cursor ) && released )
            {
                b->editor->set_owner( owner( *b ) );
                if( void* v = address( *b ); v != nullptr && b->editor->drop( v, frame.drag, frame.raw.cursor ) )
                {
                    write_back( *b );
                    m_reshape = m_reshape || b->editor->reshaped();
                    b->editor->show( v );
                }
            }
        }
    }

    // --- 1 フレーム ---

    void inspector_panel::process( const editor_frame& frame )
    {
        selection& selected = frame.selected;
        m_reshape = false;
        m_select = entt::null;
        selected.validate( m_registry );
        m_entity = selected.entity();
        m_others.assign( selected.entities().begin(), selected.entities().end() );
        std::erase( m_others, m_entity );
        if( signature() != m_signature )
        {
            rebuild();
        }

        // 名前: Enter か外を押すと決める
        if( m_name )
        {
            m_name->process();
            if( m_name_commit.committed( *m_name ) )
            {
                m_name_commit.reset();   // 外す(次のフレームで外れたと数えない)
                const std::string& text = m_name->text();
                const scene::entity_name* name = m_registry.try_get<scene::entity_name>( m_entity );
                if( !text.empty() && ( name == nullptr || name->value != text ) )
                {
                    m_registry.emplace_or_replace<scene::entity_name>( m_entity, text );
                }
                if( m_input.focus_within( m_name->box() ) )
                {
                    m_input.blur();
                }
            }
            sync_name();
        }

        m_menu.process();
        handle_menu();
        if( !m_reshape )
        {
            handle_buttons();
        }
        if( !m_reshape )
        {
            handle_sections();
        }
        if( !m_reshape )
        {
            handle_drop( frame );
            process_fields();
        }
        if( m_reshape )
        {
            rebuild();
        }
        else if( m_marks.instance() != entt::null )
        {
            m_override_timer -= frame.delta_time;
            if( m_override_timer <= 0.0f )
            {
                refresh_overrides();
                mark_overrides();
            }
        }
        if( m_select != entt::null && m_registry.valid( m_select ) )
        {
            selected.select( m_select );
        }
    }

    // ウィジェットごとに: 人が変えたら書いてコピー、変えなければ今の値を見せる。名前の右クリックで項目のメニュー
    void inspector_panel::process_fields()
    {
        field_frame ff;
        for( std::size_t i = 0; i < m_bindings.size(); ++i )
        {
            binding& b = *m_bindings[ i ];
            if( b.editor )
            {
                if( void* v = address( b ); v != nullptr )
                {
                    b.editor->set_owner( owner( b ) );
                    if( b.editor->apply( v, ff ) )
                    {
                        write_back( b );
                        m_reshape = m_reshape || b.editor->reshaped();
                    }
                    else
                    {
                        b.editor->show( v );
                    }
                }
            }
            if( m_others.empty() )
            {
                if( const std::optional<ui::event> request = m_input.context_requested( b.label ) )
                {
                    open_field_menu( i, *request );
                }
            }
            if( m_reshape )
            {
                break;   // 項目の並びが変わった(残りは作り直してから)
            }
        }
        if( ff.select != entt::null )
        {
            m_select = ff.select;
        }
    }

    void inspector_panel::handle_sections()
    {
        for( const section& s : m_sections )
        {
            if( m_input.clicked( s.header ) )
            {
                const std::string key( s.component->name );
                if( !m_collapsed.erase( key ) )
                {
                    m_collapsed.insert( key );
                }
                const bool closed = m_collapsed.contains( key );
                m_doc.toggle_class( s.body, "insp-hidden", closed );
                m_doc.destroy( m_doc.first_child( s.header ) );
                const ui::node icon = m_doc.create_icon( s.header, closed ? "chevron-right" : "chevron-down" );
                m_doc.set_classes( icon, "insp-chevron" );
                m_doc.move( icon, s.header, m_doc.first_child( s.header ) );
                return;
            }
            if( const std::optional<ui::event> request = m_input.context_requested( s.header ); request && m_others.empty() )
            {
                m_menu_kind = menu_kind::section;
                m_menu_component = std::string( s.component->name );
                std::vector<ui::menu_item> items{ ui::menu_item::action( menu_remove, std::string( m_texts( "inspector.remove_component" ) ) ) };
                if( m_marks.find( s.component->name, {}, scene::prefab_change::add_component ) != nullptr ||
                    m_marks.find( s.component->name, {}, scene::prefab_change::set_field ) != nullptr )
                {
                    items.push_back( ui::menu_item::action( menu_revert, std::string( m_texts( "inspector.revert_to_prefab" ) ) ) );
                }
                m_menu.open( std::move( items ), *request );
                return;
            }
        }
        if( m_add && m_input.clicked( m_add ) )
        {
            m_menu_kind = menu_kind::add;
            m_menu_add.clear();
            std::vector<ui::menu_item> entries;
            for( const scene::component_info& c : m_components.components() )
            {
                if( c.find( m_registry, m_entity ) == nullptr )
                {
                    entries.push_back( ui::menu_item::action( menu_add_first + static_cast<u32>( m_menu_add.size() ), std::string( c.name ) ) );
                    m_menu_add.push_back( &c );
                }
            }
            if( !entries.empty() )
            {
                const ui::rect r = m_doc.bounds( m_add );
                m_menu.open( std::move( entries ), glm::vec2( r.min.x, r.max.y ), ui::input_source::pointer );
            }
        }
    }

    // 項目の名前の右クリック: 配列の要素なら 上へ・下へ・複製・削除、プレハブから変えた一番上の項目なら プレハブに戻す
    void inspector_panel::open_field_menu( std::size_t index, const ui::event& request )
    {
        const binding& b = *m_bindings[ index ];
        std::vector<ui::menu_item> items;
        if( b.element )
        {
            const step& last = b.path.back();
            const void* array = resolve( *b.component, std::span( b.path ).first( b.path.size() - 1 ), m_entity );
            const std::size_t count = array != nullptr ? last.container->array_size( array ) : 0;
            items.push_back( ui::menu_item::action( menu_up, std::string( m_texts( "inspector.move_up" ) ), {}, *b.element > 0 ) );
            items.push_back( ui::menu_item::action( menu_down, std::string( m_texts( "inspector.move_down" ) ), {}, *b.element + 1 < count ) );
            items.push_back( ui::menu_item::action( menu_duplicate, std::string( m_texts( "hierarchy.duplicate" ) ), {}, last.container->array_duplicate != nullptr ) );
            items.push_back( ui::menu_item::action( menu_delete, std::string( m_texts( "hierarchy.delete" ) ) ) );
        }
        if( b.path.size() == 1 && m_marks.find( b.component->name, b.path[ 0 ].field->name, scene::prefab_change::set_field ) != nullptr )
        {
            if( !items.empty() )
            {
                items.push_back( ui::menu_item::divider() );
            }
            items.push_back( ui::menu_item::action( menu_revert, std::string( m_texts( "inspector.revert_to_prefab" ) ) ) );
        }
        if( items.empty() )
        {
            return;
        }
        m_menu_kind = menu_kind::field;
        m_menu_binding = index;
        m_menu.open( std::move( items ), request );
    }

    void inspector_panel::handle_menu()
    {
        const std::optional<u32> id = m_menu.selected();
        if( !id || !m_registry.valid( m_entity ) )
        {
            return;
        }
        switch( m_menu_kind )
        {
        case menu_kind::add:
            if( *id >= menu_add_first && *id - menu_add_first < m_menu_add.size() )
            {
                m_menu_add[ *id - menu_add_first ]->assign( m_registry, m_entity, []( void* ) {} );
            }
            break;
        case menu_kind::section:
            if( const scene::component_info* c = m_components.find( m_menu_component ); c != nullptr )
            {
                if( *id == menu_remove && c->find( m_registry, m_entity ) != nullptr )
                {
                    c->remove( m_registry, m_entity );
                }
                else if( *id == menu_revert )
                {
                    (void)scene::revert_prefab_override( m_registry, m_components, m_entity, c->name );
                }
            }
            break;
        case menu_kind::field:
        {
            if( m_menu_binding >= m_bindings.size() )
            {
                return;
            }
            const binding& b = *m_bindings[ m_menu_binding ];
            if( *id == menu_revert )
            {
                (void)scene::revert_prefab_override( m_registry, m_components, m_entity, b.component->name, b.path[ 0 ].field->name );
                break;
            }
            if( !b.element )
            {
                return;
            }
            const step& last = b.path.back();
            void* array = resolve( *b.component, std::span( b.path ).first( b.path.size() - 1 ), m_entity );
            const std::size_t i = *b.element;
            if( array == nullptr || i >= last.container->array_size( array ) )
            {
                return;
            }
            switch( *id )
            {
            case menu_up:
                if( i > 0 )
                {
                    last.container->array_swap( array, i - 1, i );
                }
                break;
            case menu_down:
                if( i + 1 < last.container->array_size( array ) )
                {
                    last.container->array_swap( array, i, i + 1 );
                }
                break;
            case menu_duplicate:
                if( last.container->array_duplicate != nullptr )
                {
                    last.container->array_duplicate( array, i );
                }
                break;
            case menu_delete: last.container->array_erase( array, i ); break;
            default: return;
            }
            write_back( b );
            break;
        }
        }
        m_reshape = true;
    }

    // --- 調べる用 ---

    const inspector_panel::binding* inspector_panel::find_binding( std::string_view label ) const
    {
        const auto it = std::ranges::find_if( m_bindings, [ & ]( const std::unique_ptr<binding>& b ) { return m_doc.text( b->label_text ) == label; } );
        return it != m_bindings.end() ? it->get() : nullptr;
    }

    ui::node inspector_panel::find_label( std::string_view label ) const
    {
        const binding* b = find_binding( label );
        return b != nullptr ? b->label_text : ui::node{};
    }

    ui::node inspector_panel::label_box( std::string_view label ) const
    {
        const binding* b = find_binding( label );
        return b != nullptr ? b->label : ui::node{};
    }

    ui::node inspector_panel::editor_of( std::string_view label ) const
    {
        const binding* b = find_binding( label );
        return b == nullptr ? ui::node{} : b->editor ? b->editor->box() : b->label;
    }

    ui::node inspector_panel::array_add( std::string_view label ) const
    {
        const binding* b = find_binding( label );
        return b != nullptr && b->editor ? b->editor->add_box() : ui::node{};
    }

    ui::node inspector_panel::clear_of( std::string_view label ) const
    {
        const binding* b = find_binding( label );
        return b != nullptr && b->editor ? b->editor->clear_box() : ui::node{};
    }

    ui::dropdown* inspector_panel::dropdown_of( std::string_view label ) const
    {
        const binding* b = find_binding( label );
        return b != nullptr && b->editor ? b->editor->dropdown() : nullptr;
    }

    ui::context_menu* inspector_panel::menu_of( std::string_view label ) const
    {
        const binding* b = find_binding( label );
        return b != nullptr && b->editor ? b->editor->menu() : nullptr;
    }

    field_editor* inspector_panel::slot_of( std::string_view label, std::size_t index ) const
    {
        const binding* b = find_binding( label );
        return b != nullptr && b->editor ? b->editor->slot( index ) : nullptr;
    }

    ui::node inspector_panel::button( std::string_view text ) const
    {
        for( const action_button& b : m_buttons )
        {
            if( m_doc.text( m_doc.first_child( b.box ) ) == text )
            {
                return b.box;
            }
        }
        return {};
    }

    bool inspector_panel::overridden( std::string_view label ) const
    {
        const binding* b = find_binding( label );
        return b != nullptr && m_doc.has_class( b->row, "insp-overridden" );
    }

    bool inspector_panel::drop_target( std::string_view label ) const
    {
        const binding* b = find_binding( label );
        return b != nullptr && b->drop_ok;
    }

    bool inspector_panel::added_mark( std::string_view component ) const
    {
        const auto it = std::ranges::find_if( m_sections, [ & ]( const section& s ) { return s.component->name == component; } );
        return it != m_sections.end() && !m_doc.has_class( it->added, "insp-hidden" );
    }

    ui::node inspector_panel::section_header( std::string_view component ) const
    {
        const auto it = std::ranges::find_if( m_sections, [ & ]( const section& s ) { return s.component->name == component; } );
        return it != m_sections.end() ? it->header : ui::node{};
    }
}
