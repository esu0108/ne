#include "mesh_info_panel.h"

#include "editor_theme.h"
#include "mesh_panel_style.h"
#include "panel_helpers.h"

#include "ne/ui/icons.h"
#include "ne/ui/style_sheet.h"

#include <algorithm>
#include <format>
#include <utility>
#include <string>

namespace ne::editor
{
    namespace
    {
        namespace mf = asset::mesh_format;

        constexpr std::array<std::string_view, mesh_info_panel::section_count> section_keys = {
            "mesh.section_overview", "mesh.section_submeshes", "mesh.section_lods", "mesh.section_skin", "mesh.section_morphs" };

        std::string_view buffer_key( mesh_buffer kind ) noexcept
        {
            switch( kind )
            {
            case mesh_buffer::positions:
                return "mesh.buffer_positions";
            case mesh_buffer::attributes:
                return "mesh.buffer_attributes";
            case mesh_buffer::indices:
                return "mesh.buffer_indices";
            case mesh_buffer::skin:
                return "mesh.buffer_skin";
            case mesh_buffer::morphs:
                return "mesh.buffer_morphs";
            case mesh_buffer::lightmap_uvs:
                break;
            }
            return "mesh.buffer_lightmap_uvs";
        }

        std::string bytes_text( u64 bytes )
        {
            if( bytes >= 1024ull * 1024ull )
            {
                return std::format( "{:.2f} MiB", static_cast<double>( bytes ) / ( 1024.0 * 1024.0 ) );
            }
            if( bytes >= 1024ull )
            {
                return std::format( "{:.1f} KiB", static_cast<double>( bytes ) / 1024.0 );
            }
            return std::format( "{} B", bytes );
        }

        std::string number_text( float value ) { return std::format( "{:.4g}", value ); }
    }

    mesh_info_panel::mesh_info_panel( ui::document& doc, ui::interaction& input, const text_catalog& texts, ui::clipboard* clipboard, ui::node parent )
        : m_doc( doc ), m_input( input ), m_texts( texts ), m_clipboard( clipboard ), m_root( doc.create( parent, "", column_layout() ) )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_mesh_panel.nss", mesh_panel_style );
    }

    mesh_info_panel::~mesh_info_panel()
    {
        m_morph_fields.clear();
    }

    ui::node mesh_info_panel::add_section( section which )
    {
        const std::size_t at = static_cast<std::size_t>( which );
        m_sections[ at ] = foldable_section( m_doc, m_root, m_texts( section_keys[ at ] ), mesh_section_style, m_collapsed[ at ] );
        return m_sections[ at ].body();
    }

    void mesh_info_panel::add_row( ui::node parent, std::string_view label, std::string_view value, bool sub )
    {
        const ui::node row = m_doc.create( parent, sub ? "mesh-row mesh-sub" : "mesh-row", row_layout() );
        m_doc.add_class( m_doc.create_text( row, label ), "mesh-label" );
        m_doc.add_class( m_doc.create_text( row, value, {}, grow_layout() ), "mesh-value" );
    }

    void mesh_info_panel::show( const mesh_inspection* inspected, std::span<const float> morph_weights )
    {
        m_morph_fields.clear();
        m_submesh_rows.clear();
        m_lod_rows.clear();
        m_bone_rows.clear();
        m_bones.clear();
        m_reset_morphs = {};
        m_sections = {};
        destroy_children( m_doc, m_root );
        if( inspected == nullptr )
        {
            return;
        }
        build_overview( *inspected );
        {
            const ui::node body = add_section( section::submeshes );
            for( std::size_t i = 0; i < inspected->submeshes().size(); ++i )
            {
                const mesh_submesh_info& s = inspected->submeshes()[ i ];
                const ui::node row = m_doc.create( body, "mesh-item", row_layout() );
                const std::string slot = s.material_index < inspected->material_slots().size() ? inspected->material_slots()[ s.material_index ] : std::string();
                m_doc.add_class( m_doc.create_text( row, m_texts.format( "mesh.submesh_row", i, slot.empty() ? std::string( m_texts( "mesh.default_slot" ) ) : slot,
                                                                         s.triangles(), s.index_offset, s.index_offset + s.index_count ) ),
                                 "mesh-item-text" );
                m_submesh_rows.push_back( row );
            }
        }
        {
            const ui::node body = add_section( section::lods );
            for( std::size_t i = 0; i < inspected->lods().size(); ++i )
            {
                const mesh_lod_info& l = inspected->lods()[ i ];
                const ui::node row = m_doc.create( body, "mesh-item", row_layout() );
                m_doc.add_class( m_doc.create_text( row, m_texts.format( "mesh.lod_row", i, l.triangles, number_text( l.error ) ) ), "mesh-item-text" );
                m_lod_rows.push_back( row );
            }
        }
        if( inspected->skin() )
        {
            build_skin( *inspected );
        }
        if( !inspected->morphs().empty() )
        {
            build_morphs( *inspected, morph_weights );
        }
    }

    void mesh_info_panel::build_overview( const mesh_inspection& inspected )
    {
        const ui::node body = add_section( section::overview );
        const asset::mesh_file_view& contents = inspected.file();
        const mf::bounds& b = inspected.bounds();
        add_row( body, m_texts( "mesh.vertices" ), std::to_string( inspected.vertex_count() ) );
        add_row( body, m_texts( "mesh.triangles" ), std::to_string( inspected.triangle_count() ) );
        add_row( body, m_texts( "mesh.submesh_count" ), m_texts.format( "mesh.submesh_value", inspected.submeshes().size(), inspected.material_slots().size() ) );
        add_row( body, m_texts( "mesh.bounds" ),
                 m_texts.format( "mesh.bounds_value", number_text( b.aabb_max[ 0 ] - b.aabb_min[ 0 ] ), number_text( b.aabb_max[ 1 ] - b.aabb_min[ 1 ] ),
                                 number_text( b.aabb_max[ 2 ] - b.aabb_min[ 2 ] ), number_text( b.radius ) ) );
        std::string format_text( m_texts( "mesh.format_base" ) );
        if( !contents.skin().empty() )
        {
            format_text += m_texts( "mesh.format_skin" );
        }
        if( !contents.lightmap_uvs().empty() )
        {
            format_text += m_texts( "mesh.format_lightmap" );
        }
        add_row( body, m_texts( "mesh.vertex_format" ), m_texts.format( "mesh.vertex_format_value", inspected.vertex_stride(), format_text ) );
        add_row( body, m_texts( "mesh.tangents" ), m_texts( inspected.has_tangents() ? "mesh.yes" : "mesh.no" ) );
        add_row( body, m_texts( "mesh.uv_sets" ), std::to_string( inspected.uv_set_count() ) );
        const std::optional<u32> resolution = inspected.lightmap_resolution();
        add_row( body, m_texts( "mesh.lightmap_uvs" ), resolution ? m_texts.format( "mesh.lightmap_uvs_value", *resolution ) : std::string( m_texts( "mesh.no" ) ) );
        add_row( body, m_texts( "mesh.gpu_memory" ), bytes_text( inspected.gpu_bytes() ) );
        for( const mesh_buffer_size& buffer : inspected.buffers() )
        {
            add_row( body, m_texts( buffer_key( buffer.kind ) ), bytes_text( buffer.bytes ), true );
        }
    }

    void mesh_info_panel::build_skin( const mesh_inspection& inspected )
    {
        const ui::node body = add_section( section::skin );
        const mesh_skin_info& info = *inspected.skin();
        add_row( body, m_texts( "mesh.skeleton" ), info.skeleton.to_string() );
        add_row( body, m_texts( "mesh.bone_count" ), std::to_string( info.bone_count ) );
        add_row( body, m_texts( "mesh.influences" ),
                 m_texts.format( "mesh.influences_value", info.max_influences, std::format( "{:.2f}", info.average_influences ) ) );
        std::string note;
        switch( inspected.skeleton() )
        {
        case skeleton_state::missing:
            note = m_texts( "mesh.skeleton_missing" );
            break;
        case skeleton_state::unreadable:
            note = m_texts.format( "mesh.skeleton_unreadable", inspected.skeleton_problem() );
            break;
        case skeleton_state::loaded:
        case skeleton_state::none:
            note = m_texts( "mesh.bone_hint" );
            break;
        }
        m_doc.add_class( m_doc.create_text( body, note ), "mesh-note" );
        const std::span<const mesh_bone> bones = inspected.bones();
        std::vector<bool> has_children( bones.size(), false );
        for( const mesh_bone& bone : bones )
        {
            if( bone.parent >= 0 && static_cast<std::size_t>( bone.parent ) < bones.size() )
            {
                has_children[ static_cast<std::size_t>( bone.parent ) ] = true;
            }
        }
        for( std::size_t i = 0; i < bones.size(); ++i )
        {
            const mesh_bone& bone = bones[ i ];
            const ui::node row = m_doc.create( body, "mesh-item", row_layout() );
            ui::layout_style indent;
            indent.width = ui::length::px( 10.0f * static_cast<float>( std::min( bone.depth, 24u ) ) );
            indent.flex_shrink = 0.0f;
            m_doc.create( row, "", indent );   // 深さの字下げ
            bone_row entry{ .key = bone.name.empty() ? std::format( "#{}", i ) : bone.name, .parent = bone.parent, .skin = bone.skin };
            entry.fold = m_doc.create( row, "mesh-fold", row_layout() );   // 子が無くても幅をそろえる
            if( has_children[ i ] )
            {
                entry.fold_icon = m_doc.create_icon( entry.fold, "chevron-down" );
                m_doc.add_class( entry.fold_icon, "mesh-fold-icon" );
            }
            else
            {
                m_doc.add_class( entry.fold, "mesh-fold-none" );
                entry.fold = {};
            }
            m_doc.add_class( m_doc.create_text( row, bone.name.empty() ? std::string( "-" ) : bone.name ), "mesh-item-text" );
            m_doc.toggle_class( row, "mesh-off", bone.skin < 0 );
            m_bone_rows.push_back( row );
            m_bones.push_back( std::move( entry ) );
        }
        show_bone_folds();
    }

    void mesh_info_panel::show_bone_folds()
    {
        for( std::size_t i = 0; i < m_bones.size(); ++i )
        {
            bone_row& b = m_bones[ i ];
            const bool folded = bone_folded( i );
            // 親は自分より前: 親が隠れているか畳まれていれば隠れる
            const bool has_parent = b.parent >= 0 && static_cast<std::size_t>( b.parent ) < i;
            b.hidden = has_parent && ( m_bones[ static_cast<std::size_t>( b.parent ) ].hidden || bone_folded( static_cast<std::size_t>( b.parent ) ) );
            m_doc.toggle_class( m_bone_rows[ i ], "mesh-hidden", b.hidden );
            if( b.fold_icon.valid() )
            {
                m_doc.set_canvas( b.fold_icon, ui::icon_painter( folded ? "chevron-right" : "chevron-down" ) );
            }
        }
    }

    bool mesh_info_panel::bone_folded( std::size_t joint ) const
    {
        return joint < m_bones.size() && m_bones[ joint ].fold.valid() && m_folded_bones.contains( m_bones[ joint ].key );
    }

    bool mesh_info_panel::bone_hidden( std::size_t joint ) const noexcept { return joint < m_bones.size() && m_bones[ joint ].hidden; }

    void mesh_info_panel::toggle_bone( std::size_t joint )
    {
        if( joint >= m_bones.size() || !m_bones[ joint ].fold.valid() )
        {
            return;
        }
        const std::string& key = m_bones[ joint ].key;
        if( !m_folded_bones.erase( key ) )
        {
            m_folded_bones.insert( key );
        }
        show_bone_folds();
    }

    void mesh_info_panel::build_morphs( const mesh_inspection& inspected, std::span<const float> morph_weights )
    {
        const ui::node body = add_section( section::morphs );
        m_doc.add_class( m_doc.create_text( body, m_texts( "mesh.morph_hint" ) ), "mesh-note" );
        m_reset_morphs = m_doc.create( body, "mesh-button", row_layout() );
        m_doc.create_text( m_reset_morphs, m_texts( "mesh.reset_morphs" ) );
        for( std::size_t i = 0; i < inspected.morphs().size(); ++i )
        {
            const mesh_morph_info& morph = inspected.morphs()[ i ];
            const ui::node row = m_doc.create( body, "mesh-row", row_layout() );
            m_doc.add_class( m_doc.create_text( row, morph.name, {}, grow_layout() ), "mesh-morph-name" );
            m_doc.add_class( m_doc.create_text( row, m_texts.format( "mesh.morph_vertices", morph.vertices ) ), "mesh-morph-count" );
            auto field = std::make_unique<ui::number_field>( m_doc, m_input, row,
                                                            ui::number_field_options{ .min = 0.0, .max = 1.0, .step = 0.005, .decimals = 2, .board = m_clipboard } );
            m_doc.add_class( field->box(), "mesh-morph-field" );
            field->set_value( i < morph_weights.size() ? morph_weights[ i ] : 0.0 );
            m_morph_fields.push_back( std::move( field ) );
        }
    }

    void mesh_info_panel::show_selection( i32 submesh, u32 lod, i32 bone )
    {
        m_selected_submesh = submesh;
        m_selected_bone = bone;
        for( std::size_t i = 0; i < m_submesh_rows.size(); ++i )
        {
            m_doc.toggle_class( m_submesh_rows[ i ], "mesh-selected", static_cast<i32>( i ) == submesh );
        }
        for( std::size_t i = 0; i < m_lod_rows.size(); ++i )
        {
            m_doc.toggle_class( m_lod_rows[ i ], "mesh-selected", i == lod );
        }
        for( std::size_t i = 0; i < m_bone_rows.size(); ++i )
        {
            m_doc.toggle_class( m_bone_rows[ i ], "mesh-selected", bone >= 0 && m_bones[ i ].skin == bone );
        }
    }

    void mesh_info_panel::show_morph_weights( std::span<const float> weights )
    {
        for( std::size_t i = 0; i < m_morph_fields.size() && i < weights.size(); ++i )
        {
            m_morph_fields[ i ]->set_value( weights[ i ] );
        }
    }

    void mesh_info_panel::show_morph_weight( u32 target, float weight )
    {
        if( target < m_morph_fields.size() )
        {
            m_morph_fields[ target ]->set_value( weight );
        }
    }

    void mesh_info_panel::toggle( section which )
    {
        const std::size_t at = static_cast<std::size_t>( which );
        m_collapsed[ at ] = !m_collapsed[ at ];
        m_sections[ at ].set_collapsed( m_collapsed[ at ] );
    }

    bool mesh_info_panel::typing() const
    {
        return std::ranges::any_of( m_morph_fields, []( const auto& f ) { return f->editing(); } );
    }

    void mesh_info_panel::process()
    {
        m_events = {};
        for( std::size_t i = 0; i < section_count; ++i )
        {
            if( m_sections[ i ].process( m_input ) )
            {
                m_collapsed[ i ] = m_sections[ i ].collapsed();
            }
        }
        for( std::size_t i = 0; i < m_submesh_rows.size(); ++i )
        {
            if( m_input.clicked( m_submesh_rows[ i ] ) )
            {
                m_events.submesh = static_cast<i32>( i ) == m_selected_submesh ? -1 : static_cast<i32>( i );
            }
        }
        for( std::size_t i = 0; i < m_lod_rows.size(); ++i )
        {
            if( m_input.clicked( m_lod_rows[ i ] ) )
            {
                m_events.lod = static_cast<u32>( i );
            }
        }
        for( std::size_t i = 0; i < m_bone_rows.size(); ++i )
        {
            const bone_row& b = m_bones[ i ];
            if( b.fold.valid() && m_input.clicked( b.fold ) )   // マークは畳む(行を選ばない)
            {
                toggle_bone( i );
            }
            else if( b.skin >= 0 && m_input.clicked( m_bone_rows[ i ] ) )
            {
                m_events.bone = b.skin == m_selected_bone ? -1 : b.skin;
            }
        }
        m_events.reset_morphs = m_reset_morphs.valid() && m_input.clicked( m_reset_morphs );
        for( std::size_t i = 0; i < m_morph_fields.size(); ++i )
        {
            ui::number_field& field = *m_morph_fields[ i ];
            field.process();
            if( field.changed() )
            {
                m_events.morph = { static_cast<u32>( i ), static_cast<float>( field.value() ) };
            }
        }
    }
}
