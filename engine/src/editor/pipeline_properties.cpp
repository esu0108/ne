#include "pipeline_properties.h"

#include "editor_pipeline.h"
#include "editor_theme.h"
#include "panel_helpers.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        using render::render_phase;

        constexpr u32 menu_reset = 1;
        constexpr float label_width = 110.0f;

        constexpr std::string_view style = R"nss(
.pl-props { padding: 6px 8px; gap: 4px; }
.pl-note { font-size: 12px; color: $text-muted; padding: 6px 2px; }
.pl-warning { font-size: 12px; color: $warning; padding: 2px 2px 4px 2px; }
.pl-head { font-size: 12px; color: $text; font-weight: bold; padding-top: 6px; white-space: nowrap; }
.pl-prop { gap: 6px; min-height: 22px; }
.pl-marker { width: 2px; height: 16px; flex-shrink: 0; border-radius: 1px; }
.pl-set .pl-marker { background: $accent; }
.pl-label { font-size: 12px; color: $text-label; white-space: nowrap; }
.pl-set .pl-label { color: $text; font-weight: bold; }
.pl-field { padding: 0 6px; border-radius: 4px; background: $field; border: 1px $border; }
.pl-field:focus { border-color: $accent; }
.pl-button { height: 22px; margin-top: 8px; padding: 0 8px; border-radius: 4px; border: 1px $border; background: #ffffff08; justify-content: center; cursor: pointer; }
.pl-button:hover { background: $hover; }
.pl-button-text { font-size: 12px; color: $text-body; white-space: nowrap; }
)nss";

        std::optional<glm::vec3> parse_color( std::string_view text )
        {
            glm::vec3 out( 0.0f );
            for( int i = 0; i < 3; ++i )
            {
                const std::size_t comma = text.find( ',' );
                const std::string_view part = text.substr( 0, comma );
                float v = 0.0f;
                const auto [ end, ec ] = std::from_chars( part.data(), part.data() + part.size(), v );
                if( ec != std::errc() || end != part.data() + part.size() )
                {
                    return std::nullopt;
                }
                out[ i ] = v;
                if( comma == std::string_view::npos )
                {
                    return i == 2 ? std::optional<glm::vec3>( out ) : std::nullopt;
                }
                text.remove_prefix( comma + 1 );
            }
            return std::nullopt;
        }

        double parse_number( std::string_view text )
        {
            if( text == "true" )
            {
                return 1.0;
            }
            if( text == "false" )
            {
                return 0.0;
            }
            double v = 0.0;
            (void)std::from_chars( text.data(), text.data() + text.size(), v );
            return v;
        }

        std::string number_text( double v, bool integer )
        {
            return integer ? std::format( "{}", static_cast<long long>( std::llround( v ) ) ) : std::format( "{}", static_cast<float>( v ) );
        }
    }

    bool pipeline_properties::parameter_editor::busy() const
    {
        return std::ranges::any_of( numbers, []( const std::unique_ptr<ui::number_field>& f ) { return f->editing() || f->dragging(); } );
    }

    std::string_view pipeline_properties::style_text() noexcept { return style; }

    pipeline_properties::pipeline_properties( ui::document& doc, ui::interaction& input, ui::ui_root& root, ui::clipboard* clipboard, ui::node parent,
                                              const text_catalog& texts )
        : m_doc( doc ), m_input( input ), m_root( root ), m_clipboard( clipboard ), m_texts( texts ), m_menu( root )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_pipeline_properties.nss", style );
        ui::layout_style column = scroll_column();
        column.flex_grow = 1.0f;
        column.flex_basis = ui::length::px( 0.0f );
        m_box = m_doc.create( parent, "pl-props", column );
    }

    pipeline_properties::~pipeline_properties()
    {
        m_parameters.clear();
        m_id_field.reset();
        m_type.reset();
        m_phase.reset();
        m_doc.destroy( m_box );
    }

    bool pipeline_properties::interacting() const
    {
        return std::ranges::any_of( m_parameters, []( const parameter_editor& p ) { return p.busy(); } );
    }

    pipeline_properties::layout_key pipeline_properties::key_of( const pipeline_model::entry* entry, const render::feature_info* info,
                                                                 std::span<const render::feature_type_info> types )
    {
        layout_key key;
        if( entry == nullptr )
        {
            return key;
        }
        key.id = entry->id;
        key.type = entry->type;
        key.phase = entry->phase;
        key.described = info != nullptr;
        if( info )
        {
            for( render::feature_parameter_info p : info->parameters )
            {
                p.value.clear();
                p.set = false;
                key.parameters.push_back( std::move( p ) );
            }
        }
        key.types.assign( types.begin(), types.end() );
        return key;
    }

    void pipeline_properties::show( const pipeline_model::entry* entry, const render::feature_info* info,
                                    std::span<const render::feature_type_info> types )
    {
        layout_key key = key_of( entry, info, types );
        if( !m_key || !( *m_key == key ) )
        {
            m_key = std::move( key );
            rebuild( entry, info );
        }
        if( entry && info )
        {
            show_values( *entry, *info );
        }
        if( entry && m_id_field && !m_id_field->focused() && m_id_field->text() != entry->id )
        {
            m_id_field->set_text( entry->id );   // 使えない id だった: 元に戻す
        }
    }

    ui::node pipeline_properties::add_row( std::string_view label )
    {
        const ui::node row = m_doc.create( m_box, "pl-prop", row_layout() );
        m_doc.create( row, "pl-marker" );   // 大きさは .pl-marker(直接指定すると規則より強い)
        ui::layout_style l;
        l.width = ui::length::px( label_width );
        l.flex_shrink = 0.0f;
        l.overflow = ui::overflow::hidden;   // 長い名前は切る(フィールドに重ねない)
        const ui::node holder = m_doc.create( row, l );
        m_doc.set_classes( m_doc.create_text( holder, label ), "pl-label" );
        return row;
    }

    void pipeline_properties::rebuild( const pipeline_model::entry* entry, const render::feature_info* info )
    {
        ++m_rebuilds;
        m_parameters.clear();
        m_id_field.reset();
        m_type.reset();
        m_phase.reset();
        m_remove = {};
        m_phase_warning = {};
        m_type_items.clear();
        m_phase_items.clear();
        destroy_children( m_doc, m_box );
        if( entry == nullptr )
        {
            m_doc.set_classes( m_doc.create_text( m_box, m_texts( "pipeline.select" ) ), "pl-note" );
            return;
        }

        // id・種類・フェーズ
        {
            const ui::node row = add_row( m_texts( "pipeline.id" ) );
            ui::layout_style field = grow_layout();
            field.height = ui::length::px( 22.0f );
            m_id_field = std::make_unique<ui::text_field>( m_doc, m_input, row, editor_field_options( 12.0f, m_clipboard ), field );
            m_doc.add_class( m_id_field->box(), "pl-field" );
            m_id_field->set_text( entry->id );
            m_id_commit.reset();
        }
        {
            // 今のフェーズに置ける種類(今の種類は置けなくても残す)
            const ui::node row = add_row( m_texts( "pipeline.type" ) );
            for( const render::feature_type_info& t : m_key->types )
            {
                if( t.phases.contains( entry->phase ) || t.name == entry->type )
                {
                    m_type_items.push_back( t.name );
                }
            }
            if( std::ranges::find( m_type_items, entry->type ) == m_type_items.end() )
            {
                m_type_items.push_back( entry->type );
            }
            m_type = std::make_unique<ui::dropdown>( m_doc, m_input, m_root, row, m_type_items, grow_layout() );
            const auto at = std::ranges::find( m_type_items, entry->type );
            m_type->set_selected( static_cast<u32>( at - m_type_items.begin() ) );
        }
        const render::render_phase_set allowed = allowed_phases( m_key->types, entry->type );
        {
            // この種類を置けるフェーズ(今のフェーズは置けなくても残す)
            const ui::node row = add_row( m_texts( "pipeline.phase" ) );
            std::vector<std::string> names;
            for( u32 i = 0; i < render::render_phase_count; ++i )
            {
                const render_phase phase = static_cast<render_phase>( i );
                if( allowed.contains( phase ) || phase == entry->phase )
                {
                    m_phase_items.push_back( phase );
                    names.emplace_back( render::to_string( phase ) );
                }
            }
            m_phase = std::make_unique<ui::dropdown>( m_doc, m_input, m_root, row, std::move( names ), grow_layout() );
            const auto at = std::ranges::find( m_phase_items, entry->phase );
            m_phase->set_selected( static_cast<u32>( at - m_phase_items.begin() ) );
        }
        if( !allowed.contains( entry->phase ) )
        {
            std::string phases;
            for( const render_phase phase : m_phase_items )
            {
                if( allowed.contains( phase ) )
                {
                    phases += phases.empty() ? "" : ", ";
                    phases += render::to_string( phase );
                }
            }
            m_phase_warning = m_doc.create_text( m_box, m_texts.format( "pipeline.wrong_phase", phases ) );
            m_doc.set_classes( m_phase_warning, "pl-warning" );
        }

        // パラメータ
        m_doc.set_classes( m_doc.create_text( m_box, m_texts( "pipeline.parameters" ) ), "pl-head" );
        if( info == nullptr )
        {
            m_doc.set_classes( m_doc.create_text( m_box, m_texts( "pipeline.loading" ) ), "pl-note" );
        }
        else if( info->parameters.empty() )
        {
            m_doc.set_classes( m_doc.create_text( m_box, m_texts( "pipeline.no_parameters" ) ), "pl-note" );
        }
        else
        {
            for( const render::feature_parameter_info& p : info->parameters )
            {
                parameter_editor item{ .shape = p };
                item.row = add_row( p.name );
                switch( p.type )
                {
                case render::parameter_type::boolean: item.check = std::make_unique<ui::checkbox>( m_doc, m_input, item.row ); break;
                case render::parameter_type::choice: item.choice = std::make_unique<ui::dropdown>( m_doc, m_input, m_root, item.row, p.choices, grow_layout() ); break;
                case render::parameter_type::integer:
                case render::parameter_type::real:
                case render::parameter_type::color:
                {
                    ui::number_field_options options{ .min = p.min, .max = p.max, .board = m_clipboard };
                    options.integer = p.type == render::parameter_type::integer;
                    const double range = std::isfinite( p.max - p.min ) ? p.max - p.min : 10.0;
                    options.step = options.integer ? std::max( range / 200.0, 0.1 ) : std::max( range / 500.0, 0.0001 );
                    const int components = p.type == render::parameter_type::color ? 3 : 1;
                    for( int i = 0; i < components; ++i )
                    {
                        if( components == 3 )
                        {
                            options.label = std::string( 1, "RGB"[ i ] );
                        }
                        item.numbers.push_back( std::make_unique<ui::number_field>( m_doc, m_input, item.row, options, grow_layout() ) );
                    }
                    break;
                }
                }
                m_parameters.push_back( std::move( item ) );
            }
        }

        m_remove = m_doc.create( m_box, "pl-button", row_layout() );
        m_doc.set_classes( m_doc.create_text( m_remove, m_texts( "pipeline.remove" ) ), "pl-button-text" );
    }

    void pipeline_properties::show_values( const pipeline_model::entry& entry, const render::feature_info& info )
    {
        for( parameter_editor& p : m_parameters )
        {
            const bool written = std::ranges::any_of( entry.parameters, [ & ]( const auto& s ) { return s.name == p.shape.name; } );
            m_doc.toggle_class( p.row, "pl-set", written );
            if( p.busy() )
            {
                continue;
            }
            const auto it = std::ranges::find( info.parameters, p.shape.name, &render::feature_parameter_info::name );
            if( it == info.parameters.end() )
            {
                continue;
            }
            const std::string& value = it->value;
            if( p.check )
            {
                p.check->set_checked( value == "true" || value == "1" );
            }
            else if( p.choice )
            {
                const auto at = std::ranges::find( p.shape.choices, value );
                if( at != p.shape.choices.end() )
                {
                    p.choice->set_selected( static_cast<u32>( at - p.shape.choices.begin() ) );
                }
            }
            else if( p.shape.type == render::parameter_type::color )
            {
                if( const std::optional<glm::vec3> c = parse_color( value ) )
                {
                    for( std::size_t i = 0; i < p.numbers.size() && i < 3; ++i )
                    {
                        p.numbers[ i ]->set_value( ( *c )[ static_cast<glm::length_t>( i ) ] );
                    }
                }
            }
            else if( !p.numbers.empty() )
            {
                p.numbers.front()->set_value( parse_number( value ) );
            }
        }
    }

    ui::node pipeline_properties::parameter_row( std::string_view name ) const noexcept
    {
        const auto it = std::ranges::find_if( m_parameters, [ & ]( const parameter_editor& p ) { return p.shape.name == name; } );
        return it != m_parameters.end() ? it->row : ui::node{};
    }

    ui::node pipeline_properties::parameter_control( std::string_view name, std::size_t index ) const noexcept
    {
        const auto it = std::ranges::find_if( m_parameters, [ & ]( const parameter_editor& p ) { return p.shape.name == name; } );
        if( it == m_parameters.end() )
        {
            return {};
        }
        if( it->check )
        {
            return it->check->box();
        }
        if( it->choice )
        {
            return it->choice->box();
        }
        return index < it->numbers.size() ? it->numbers[ index ]->box() : ui::node{};
    }

    bool pipeline_properties::marked( std::string_view name ) const
    {
        const ui::node row = parameter_row( name );
        return row.valid() && m_doc.has_class( row, "pl-set" );
    }

    void pipeline_properties::emit_parameter( const parameter_editor& p )
    {
        std::string value;
        if( p.check )
        {
            value = p.check->checked() ? "true" : "false";
        }
        else if( p.choice )
        {
            if( p.choice->selected() >= p.shape.choices.size() )
            {
                return;
            }
            value = p.shape.choices[ p.choice->selected() ];
        }
        else if( p.shape.type == render::parameter_type::color && p.numbers.size() == 3 )
        {
            value = std::format( "{},{},{}", static_cast<float>( p.numbers[ 0 ]->value() ), static_cast<float>( p.numbers[ 1 ]->value() ),
                                 static_cast<float>( p.numbers[ 2 ]->value() ) );
        }
        else if( !p.numbers.empty() )
        {
            value = number_text( p.numbers.front()->value(), p.shape.type == render::parameter_type::integer );
        }
        m_requests.push_back( { .kind = properties_request_kind::set_parameter, .id = m_key->id, .name = p.shape.name, .value = std::move( value ) } );
    }

    void pipeline_properties::process()
    {
        m_requests.clear();
        m_menu.process();
        if( const std::optional<u32> chosen = m_menu.selected(); chosen && *chosen == menu_reset && m_key && !m_key->id.empty() )
        {
            m_requests.push_back( { .kind = properties_request_kind::reset_parameter, .id = m_key->id, .name = m_menu_target } );
        }
        if( !m_key || m_key->id.empty() )
        {
            return;
        }
        const std::string& id = m_key->id;
        if( m_id_field )
        {
            m_id_field->process();
            if( m_id_commit.committed( *m_id_field, id ) )
            {
                m_requests.push_back( { .kind = properties_request_kind::rename, .id = id, .value = m_id_field->text() } );
            }
        }
        if( m_type )
        {
            m_type->process();
            if( m_type->changed() && m_type->selected() < m_type_items.size() && m_type_items[ m_type->selected() ] != m_key->type )
            {
                m_requests.push_back( { .kind = properties_request_kind::replace, .id = id, .value = m_type_items[ m_type->selected() ] } );
            }
        }
        if( m_phase )
        {
            m_phase->process();
            if( m_phase->changed() && m_phase->selected() < m_phase_items.size() && m_phase_items[ m_phase->selected() ] != m_key->phase )
            {
                m_requests.push_back( { .kind = properties_request_kind::set_phase, .id = id, .phase = m_phase_items[ m_phase->selected() ] } );
            }
        }
        if( m_remove.valid() && m_input.clicked( m_remove ) )
        {
            m_requests.push_back( { .kind = properties_request_kind::remove, .id = id } );
        }
        for( parameter_editor& p : m_parameters )
        {
            bool changed = false;
            if( p.check )
            {
                p.check->process();
                changed = p.check->changed();
            }
            else if( p.choice )
            {
                p.choice->process();
                changed = p.choice->changed();
            }
            for( const std::unique_ptr<ui::number_field>& f : p.numbers )
            {
                f->process();
                changed = changed || f->changed();
            }
            if( changed )
            {
                emit_parameter( p );
            }
        }
        // パラメータの行の右クリック: 既定に戻す
        for( const ui::event& e : m_input.events() )
        {
            if( e.type != ui::event_type::context_menu )
            {
                continue;
            }
            for( const parameter_editor& p : m_parameters )
            {
                if( m_doc.within( e.target, p.row ) )
                {
                    m_menu_target = p.shape.name;
                    m_menu.open( { ui::menu_item::action( menu_reset, std::string( m_texts( "pipeline.reset" ) ), {}, m_doc.has_class( p.row, "pl-set" ) ) }, e );
                    return;
                }
            }
        }
    }
}
