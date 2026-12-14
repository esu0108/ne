#include "material_document.h"

#include "editor_theme.h"
#include "panel_helpers.h"

#include "ne/asset/material_file.h"
#include "ne/asset/meta_file.h"
#include "ne/asset/texture_file.h"
#include "ne/core/utf8.h"
#include "ne/scene/component_registry.h"
#include "ne/ui/style_sheet.h"

#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <format>
#include <utility>

namespace ne::editor
{
    namespace
    {
        namespace mf = asset::material_format;

        constexpr std::string_view style = R"nss(
.mat-column { padding: 4px 12px 12px; }
.mat-heading { height: 28px; padding: 10px 0 2px; gap: 4px; font-size: 11px; color: $text-faint; white-space: nowrap; cursor: pointer; }
.mat-heading:hover { color: $text-label; }
.mat-chevron { width: 10px; height: 10px; }
.mat-section { gap: 4px; padding-bottom: 4px; }
.mat-row { gap: 8px; min-height: 24px; }
.mat-label-box { width: 128px; flex-shrink: 0; }
.mat-label { font-size: 12px; color: $text-label; white-space: nowrap; overflow: hidden; }
.mat-editors { gap: 4px; max-width: 420px; }
.mat-message { font-size: 12px; color: $warning; padding: 8px; }
.mat-preview { min-width: 0; min-height: 0; draggable: true; cursor: move; background: $field; }
.mat-hidden { display: none; }
.mat-model-none { display: none; }
)nss";

        constexpr foldable_section_style section_style{
            .heading_class = "mat-heading", .icon_class = "mat-chevron", .body_class = "mat-section", .hidden_class = "mat-hidden" };
        constexpr std::string_view section_keys[] = { "material.section_surface", "material.section_normal", "material.section_emission",
                                                       "material.section_alpha", "material.section_model" };

        constexpr float wide_enough = 620.0f;      // これより狭いタブは縦に積む(論理ピクセル)
        constexpr float preview_width = 340.0f;    // 横に並べたときの球の区画
        constexpr float preview_height = 240.0f;   // 縦に積んだとき

        // 段の中の並び(値の項目かテクスチャの行)
        struct row_place
        {
            material_document::section where;
            std::string_view field;   // material_fields の項目(空ならテクスチャ)
            material_document::texture_slot texture = material_document::texture_slot::base_color;
        };
        using sec = material_document::section;
        using tex = material_document::texture_slot;
        constexpr row_place row_places[] = {
            { sec::surface, "shading_model" },      { sec::surface, "base_color" },   { sec::surface, {}, tex::base_color },
            { sec::surface, "metallic" },           { sec::surface, "roughness" },    { sec::surface, "occlusion_strength" },
            { sec::surface, {}, tex::orm },         { sec::normal, {}, tex::normal }, { sec::normal, "normal_scale" },
            { sec::emission, "emissive" },          { sec::emission, {}, tex::emissive }, { sec::alpha, "alpha" },
            { sec::alpha, "alpha_cutoff" },         { sec::alpha, "double_sided" },
        };

        // 値の行の形(インスペクタのウィジェットで直す)
        enum class alpha_kind : u32
        {
            opaque = 0,
            mask = 1,
            blend = 2,
        };

        struct material_fields
        {
            mf::shading_model shading_model = mf::shading_model::default_lit;
            glm::vec4 base_color = glm::vec4( 1.0f );
            float metallic = 0.0f;
            float roughness = 0.5f;
            glm::vec3 emissive = glm::vec3( 0.0f );
            float normal_scale = 1.0f;
            float occlusion_strength = 1.0f;
            alpha_kind alpha = alpha_kind::opaque;
            float alpha_cutoff = 0.5f;
            bool double_sided = false;
        };

        material_fields fields_of( const mf::material& m ) noexcept
        {
            return { .shading_model = m.model,
                     .base_color = glm::make_vec4( m.base_color ),
                     .metallic = m.metallic,
                     .roughness = m.roughness,
                     .emissive = glm::make_vec3( m.emissive ),
                     .normal_scale = m.normal_scale,
                     .occlusion_strength = m.occlusion_strength,
                     .alpha = static_cast<alpha_kind>( m.alpha ),
                     .alpha_cutoff = m.alpha_cutoff,
                     .double_sided = ( m.flags & mf::material_flag_double_sided ) != 0 };
        }

        void write_fields( const material_fields& f, mf::material& m ) noexcept
        {
            for( int i = 0; i < 4; ++i )
            {
                m.base_color[ i ] = f.base_color[ i ];
            }
            for( int i = 0; i < 3; ++i )
            {
                m.emissive[ i ] = f.emissive[ i ];
            }
            m.metallic = f.metallic;
            m.roughness = f.roughness;
            m.normal_scale = f.normal_scale;
            m.occlusion_strength = f.occlusion_strength;
            m.alpha = static_cast<mf::alpha_mode>( f.alpha );
            m.alpha_cutoff = f.alpha_cutoff;
            m.flags = f.double_sided ? ( m.flags | mf::material_flag_double_sided ) : ( m.flags & ~mf::material_flag_double_sided );
            if( f.shading_model != m.model )
            {
                asset::set_shading_model( m, f.shading_model );   // base_color の後(シーンの色の既定は base_color から)
            }
        }

        // テクスチャの行の順(material_document::texture_slot)
        constexpr guid mf::material::*texture_members[] = { &mf::material::base_color_texture, &mf::material::normal_texture, &mf::material::orm_texture,
                                                            &mf::material::emissive_texture, &mf::material::model_texture };

        constexpr std::string_view texture_keys[] = { "material.base_color_texture", "material.normal_texture", "material.orm_texture",
                                                      "material.emissive_texture" };

        bool is_color( asset::texture_format::usage usage ) noexcept
        {
            return usage == asset::texture_format::usage::base_color || usage == asset::texture_format::usage::emissive;
        }

        // 行に合うテクスチャの用途(色の行は sRGB の 2 つのどちらでもよい。モデルのテクスチャは表の用途)
        bool usage_fits( material_document::texture_slot slot, mf::shading_model model, asset::texture_format::usage usage ) noexcept
        {
            using u = asset::texture_format::usage;
            using s = material_document::texture_slot;
            switch( slot )
            {
            case s::base_color:
            case s::emissive: return is_color( usage );
            case s::normal: return usage == u::normal;
            case s::orm: return usage == u::orm;
            case s::model:
            {
                const asset::model_parameter* texture = asset::shading_model_texture( model );
                return texture == nullptr || ( is_color( texture->usage ) ? is_color( usage ) : usage == texture->usage );
            }
            }
            return true;
        }

        // モデルの値 1 つをウィジェットで直す(直したら true。直していなければ今の値を見せる)。ウィジェットの値の形はフィールドで決まる
        bool apply_model_value( field_editor& field, mf::material& m, const asset::model_parameter& p, field_frame& frame )
        {
            const std::span<float> values = asset::parameter_values( m, p );
            switch( p.slot )
            {
            case asset::model_slot::color:
            {
                glm::vec3 color = glm::make_vec3( values.data() );
                if( field.apply( &color, frame ) )
                {
                    std::copy_n( &color.x, 3, values.data() );
                    return true;
                }
                field.show( &color );
                return false;
            }
            case asset::model_slot::value0:
            case asset::model_slot::value1:
                if( field.apply( values.data(), frame ) )
                {
                    return true;
                }
                field.show( values.data() );
                return false;
            case asset::model_slot::flag:
            {
                bool on = ( m.model_flags & p.flag ) != 0;
                if( field.apply( &on, frame ) )
                {
                    m.model_flags = on ? ( m.model_flags | p.flag ) : ( m.model_flags & ~p.flag );
                    return true;
                }
                field.show( &on );
                return false;
            }
            case asset::model_slot::texture: break;
            }
            return false;
        }

        // ラベルの付いた行。名前の列は固定幅、ウィジェットは幅に上限
        struct labeled_line
        {
            ui::node row;
            ui::node label;     // 名前の文字
            ui::node editors;   // ウィジェットのコンテナ
        };
        labeled_line labeled_row( ui::document& doc, ui::node parent, std::string_view label )
        {
            labeled_line made;
            made.row = doc.create( parent, "mat-row", row_layout() );
            const ui::node label_box = doc.create( made.row, "mat-label-box", row_layout() );
            made.label = doc.create_text( label_box, label );
            doc.set_classes( made.label, "mat-label" );
            ui::layout_style editors = grow_layout();
            editors.direction = ui::flex_direction::row;
            editors.align_items = ui::align::center;
            made.editors = doc.create( made.row, "mat-editors", editors );
            return made;
        }
    }

    material_document::material_document( material_document_desc desc )
        : text_file_document( std::move( desc.file ), std::move( desc.saved ) ), m_doc( desc.host.doc ), m_input( desc.host.input ), m_texts( desc.host.texts ), m_assets( desc.assets ), m_panels{ desc.panel },
          m_services{ .doc = desc.host.doc,
                      .input = desc.host.input,
                      .root = desc.host.root,
                      .texts = desc.host.texts,
                      .registry = m_no_entities,
                      .assets = desc.assets,
                      .clipboard = desc.host.clipboard }
    {
        m_types.enumeration<alpha_kind>( "alpha", { { "opaque", alpha_kind::opaque }, { "mask", alpha_kind::mask }, { "blend", alpha_kind::blend } } );
        std::vector<std::pair<std::string_view, mf::shading_model>> models;
        for( const mf::shading_model model : asset::all_shading_models )
        {
            models.emplace_back( asset::shading_model_name( model ), model );
        }
        m_types.enumeration<mf::shading_model>( "shading_model", std::span<const std::pair<std::string_view, mf::shading_model>>( models ) );
        namespace fe = scene::field_editors;
        m_types.structure<material_fields>( "material" )
            .field<&material_fields::shading_model>( "shading_model" )
            .field<&material_fields::base_color>( "base_color" )
            .editor( fe::color )
            .field<&material_fields::metallic>( "metallic" )
            .editor( fe::unit_range )
            .field<&material_fields::roughness>( "roughness" )
            .editor( fe::unit_range )
            .field<&material_fields::emissive>( "emissive" )
            .editor( fe::hdr_color )
            .field<&material_fields::normal_scale>( "normal_scale" )
            .editor( "range:0:2" )
            .field<&material_fields::occlusion_strength>( "occlusion_strength" )
            .editor( fe::unit_range )
            .field<&material_fields::alpha>( "alpha" )
            .field<&material_fields::alpha_cutoff>( "alpha_cutoff" )
            .editor( fe::unit_range )
            .field<&material_fields::double_sided>( "double_sided" );

        m_sheet = shared_style_sheet( m_doc, "editor_material_document.nss", style );
        m_view = desc.host.view;
        ui::layout_style& view = m_doc.edit_layout( m_view );
        view.direction = ui::flex_direction::column;
        ui::layout_style column = scroll_column();
        column.flex_grow = 1.0f;
        column.flex_basis = ui::length::px( 0.0f );
        ui::node values = m_view;
        if( desc.targets && desc.textures )
        {
            // 左に球、右に値(狭ければ fit_split() が縦に積む)
            m_split = std::make_unique<ui::split_view>( m_doc, m_input, m_view,
                                                        ui::split_view_options{ .panes = { { .size = preview_width, .min = 160.0f }, { .min = 240.0f, .grow = true } } } );
            m_preview = std::make_unique<material_preview_view>( *desc.targets, *desc.textures );
            ui::layout_style box;
            box.position = ui::position::relative;
            box.flex_grow = 1.0f;
            box.flex_basis = ui::length::px( 0.0f );
            m_preview_box = m_doc.create( m_split->pane( 0 ), "mat-preview", box );
            ui::layout_style fill;
            fill.position = ui::position::absolute;
            fill.width = ui::length::percent( 100.0f );
            fill.height = ui::length::percent( 100.0f );
            m_preview_image = m_doc.create_image( m_preview_box, {}, fill );
            values = m_split->pane( 1 );
        }
        m_column = m_doc.create( values, "mat-column", column );
        m_message = m_doc.create_text( m_view, "" );
        m_doc.set_classes( m_message, "mat-message mat-hidden" );
        build();
        open();
        m_materials = desc.materials;
        if( const auto meta = asset::meta_file::load( asset::meta_path_for( file() ) ) )
        {
            m_id = meta->id();
        }
        m_shown = saved_text();
    }

    material_document::~material_document()
    {
        if( m_materials && m_id && m_shown != saved_text() )
        {
            m_materials->reload( *m_id );   // 保存しなかった値をやめて、ファイルの値に戻す
        }
        m_fields.clear();
        m_model_rows.clear();
    }

    std::string material_document::file_name() const { return m_texts.format( "document.material", title() ); }

    std::string material_document::status() const
    {
        if( !m_valid )
        {
            return m_problem;
        }
        const auto textures = std::ranges::count_if( texture_members, [ & ]( guid mf::material::*member ) { return ( m_value.*member ).valid(); } );
        return m_texts.format( "material.status", textures );
    }

    bool material_document::typing() const
    {
        return std::ranges::any_of( m_fields, []( const field_row& r ) { return r.editor && r.editor->typing(); } ) ||
               std::ranges::any_of( m_model_rows, []( const model_row& r ) { return r.editor->typing(); } );
    }

    bool material_document::interacting() const
    {
        return std::ranges::any_of( m_fields, []( const field_row& r ) { return r.editor && r.editor->interacting(); } ) ||
               std::ranges::any_of( m_model_rows, []( const model_row& r ) { return r.editor->interacting(); } );
    }

    // --- ファイル ---

    bool material_document::read_failed( std::string_view reason )
    {
        clear_text();
        m_valid = false;
        m_problem = m_texts.format( "material.unreadable", reason );
        m_doc.set_text( m_message, m_problem );
        m_doc.toggle_class( m_message, "mat-hidden", false );
        m_doc.toggle_class( m_split ? m_split->box() : m_column, "mat-hidden", true );
        return true;
    }

    result<void> material_document::save()
    {
        if( !m_valid )
        {
            return make_error( m_problem );
        }
        return text_file_document::save();   // 変換し終えたら assets_cooked() で入れ替わる
    }

    void material_document::update( float delta_time )
    {
        // 直した値をシーンに見せる(1 フレームに 1 回。読めない文字は見せない)
        if( m_materials && m_id && m_valid && text() != m_shown )
        {
            m_shown = text();
            const auto bytes = std::as_bytes( std::span( text() ) );
            m_materials->replace( *m_id, std::vector<std::byte>( bytes.begin(), bytes.end() ) );
        }
        text_file_document::update( delta_time );
    }

    // テクスチャを変換し直した(用途を変えたかもしれない): 覚えている用途を捨てて注意を出し直す
    void material_document::assets_cooked( std::span<const asset::asset_entry> cooked )
    {
        const auto forgotten = std::ranges::count_if( cooked, [ & ]( const asset::asset_entry& e ) { return m_usages.erase( e.id ) > 0; } );
        if( forgotten > 0 )
        {
            show_textures();
        }
    }

    // 文字から値へ(開いた・読み直した・元に戻した)。読めなければ行を隠して理由を出す
    void material_document::text_changed()
    {
        auto parsed = asset::parse_material( text() );
        m_valid = parsed.has_value();
        m_problem = parsed ? std::string() : m_texts.format( "material.unreadable", parsed.error().message );
        if( parsed )
        {
            m_value = parsed.value();
        }
        m_doc.set_text( m_message, m_problem );
        m_doc.toggle_class( m_message, "mat-hidden", m_valid );
        m_doc.toggle_class( m_split ? m_split->box() : m_column, "mat-hidden", !m_valid );
        show_value();
    }

    void material_document::set_value( const asset::material_format::material& next, std::string_view undo_name )
    {
        m_value = next;
        m_valid = true;
        replace_text( asset::serialize_material( next ), undo_name );
        show_value();
    }

    void material_document::set_texture( texture_slot slot, guid id )
    {
        mf::material next = m_value;
        next.*texture_members[ static_cast<std::size_t>( slot ) ] = id;
        set_value( next, m_texts( "material.undo_texture" ) );
    }

    // --- 行 ---

    void material_document::build()
    {
        for( std::size_t i = 0; i < section_count; ++i )
        {
            m_sections[ i ] = foldable_section( m_doc, m_column, m_texts( section_keys[ i ] ), section_style, false );
        }
        const auto body = [ & ]( section where ) { return m_sections[ static_cast<std::size_t>( where ) ].body(); };
        const auto add_texture = [ & ]( texture_slot which, section where ) {
            const std::size_t i = static_cast<std::size_t>( which );
            const labeled_line line = labeled_row( m_doc, body( where ), i < std::size( texture_keys ) ? m_texts( texture_keys[ i ] ) : std::string_view() );
            texture_row& row = m_textures[ i ];
            row.slot = std::make_unique<asset_slot>( asset_slot_desc{ .doc = m_doc,
                                                                      .input = m_input,
                                                                      .root = m_services.root,
                                                                      .parent = line.editors,
                                                                      .type = "texture",
                                                                      .empty_text = std::string( m_texts( "material.no_texture" ) ),
                                                                      .missing_text = std::string( m_texts( "material.texture_missing" ) ),
                                                                      .assets = m_assets } );
            row.row = line.row;
            row.label = line.label;
        };

        // 値の項目(m_fields は material_fields の順。行は段の並び)
        const reflect::type_info* fields = m_types.find<material_fields>();
        NE_ASSERT( fields );
        m_fields.resize( fields->fields.size() );
        for( const row_place& place : row_places )
        {
            if( place.field.empty() )
            {
                add_texture( place.texture, place.where );
                continue;
            }
            const auto found = std::ranges::find( fields->fields, place.field, &reflect::field_info::name );
            NE_ASSERT( found != fields->fields.end() );
            const reflect::field_info& f = *found;
            const labeled_line line = labeled_row( m_doc, body( place.where ), m_texts( std::format( "material.{}", f.name ) ) );
            m_fields[ static_cast<std::size_t>( found - fields->fields.begin() ) ] = { .name = f.name, .field = &f,
                                                                                       .editor = make_field_editor( *f.type, m_services, line.editors, f.editor ) };
        }

        // モデルの値の行(表から。今のモデルのものだけを出す)とモデルのテクスチャ
        for( const mf::shading_model model : asset::all_shading_models )
        {
            for( const asset::model_parameter& p : asset::shading_model_parameters( model ) )
            {
                const reflect::type_info* type = p.slot == asset::model_slot::color ? &m_types.of<glm::vec3>()
                                                 : p.slot == asset::model_slot::flag ? &m_types.of<bool>()
                                                 : p.slot == asset::model_slot::texture ? nullptr
                                                                                        : &m_types.of<float>();
                if( type == nullptr )
                {
                    continue;   // テクスチャはテクスチャの行
                }
                const std::string_view editor_name = p.slot == asset::model_slot::color   ? scene::field_editors::color
                                                     : p.slot == asset::model_slot::flag ? std::string_view()
                                                                                          : scene::field_editors::unit_range;
                const labeled_line line = labeled_row( m_doc, body( section::model ), m_texts( std::format( "material.{}", p.key ) ) );
                m_model_rows.push_back( { .model = model, .parameter = &p, .row = line.row, .editor = make_field_editor( *type, m_services, line.editors, editor_name ) } );
            }
        }
        add_texture( texture_slot::model, section::model );
    }

    // 今のモデルの行だけを出す(モデルの値とテクスチャ)。モデルのテクスチャの行の名前はモデルの表のキー
    void material_document::show_model_rows()
    {
        for( const model_row& row : m_model_rows )
        {
            m_doc.toggle_class( row.row, "mat-hidden", row.model != m_value.model );
        }
        const foldable_section& model_section = m_sections[ static_cast<std::size_t>( section::model ) ];
        if( model_section.valid() )
        {
            const bool none = asset::shading_model_parameters( m_value.model ).empty();
            m_doc.toggle_class( model_section.heading(), "mat-hidden", none );
            m_doc.toggle_class( model_section.body(), "mat-model-none", none );
        }
        for( std::size_t i = 0; i < texture_slot_count; ++i )
        {
            const texture_row& row = m_textures[ i ];
            if( !row.row.valid() )
            {
                continue;
            }
            const asset::model_parameter* model_texture = asset::shading_model_texture( m_value.model );
            const bool is_model = static_cast<texture_slot>( i ) == texture_slot::model;
            m_doc.toggle_class( row.row, "mat-hidden", is_model && model_texture == nullptr );
            const std::string label( is_model ? ( model_texture ? m_texts( std::format( "material.{}", model_texture->key ) ) : std::string_view() )
                                              : m_texts( texture_keys[ i ] ) );
            if( m_doc.text( row.label ) != label )
            {
                m_doc.set_text( row.label, label );
            }
        }
    }

    void material_document::show_value()
    {
        show_model_rows();
        show_textures();
        if( m_preview )
        {
            m_preview->set_material( m_value );
        }
    }

    void material_document::show_textures()
    {
        for( std::size_t i = 0; i < texture_slot_count; ++i )
        {
            asset_slot* slot = m_textures[ i ].slot.get();
            if( slot == nullptr )
            {
                continue;   // build() の前
            }
            const guid id = m_value.*texture_members[ i ];
            slot->show( id );
            const std::optional<asset::texture_format::usage> usage = id.valid() ? usage_of( id ) : std::nullopt;
            const bool mismatch = usage && !usage_fits( static_cast<texture_slot>( i ), m_value.model, *usage );
            slot->set_warning( mismatch ? m_texts.format( "material.usage_mismatch", m_texts( std::format( "assets.usage_{}", asset::texture_format::usage_name( *usage ) ) ) )
                                        : std::string() );
        }
    }

    std::optional<asset::texture_format::usage> material_document::usage_of( const guid& id )
    {
        if( const auto found = m_usages.find( id ); found != m_usages.end() )
        {
            return found->second;
        }
        const asset::asset_entry* entry = m_assets != nullptr ? m_assets->find_or_null( id ) : nullptr;
        const std::optional<asset::texture_format::usage> usage = entry ? asset::read_texture_usage( entry->path ) : std::nullopt;
        m_usages.emplace( id, usage );
        return usage;
    }

    // テクスチャの行: 押した・落としたものを入れる
    void material_document::process_textures( const editor_frame& frame )
    {
        for( std::size_t i = 0; i < texture_slot_count; ++i )
        {
            asset_slot& slot = *m_textures[ i ].slot;
            slot.process( frame );
            if( const std::optional<guid> next = slot.changed() )
            {
                set_texture( static_cast<texture_slot>( i ), *next );
            }
        }
    }

    void material_document::fit_split()
    {
        if( !m_split )
        {
            return;
        }
        const float scale = std::max( m_doc.scale(), 0.01f );
        const float width = m_doc.bounds( m_view ).width() / scale;
        if( width <= 0.0f )
        {
            return;   // まだ並べていない
        }
        const bool wide = width >= wide_enough;
        if( wide != m_split->row() )
        {
            m_split->set_direction( wide ? ui::flex_direction::row : ui::flex_direction::column );
            m_split->set_size( 0, wide ? preview_width : preview_height );
        }
    }

    void material_document::process( const editor_frame& frame )
    {
        fit_split();
        if( m_split )
        {
            m_split->process();
        }
        if( !m_valid )
        {
            return;
        }
        for( foldable_section& s : m_sections )
        {
            s.process( m_input );
        }
        field_frame ff;
        material_fields values = fields_of( m_value );
        for( field_row& row : m_fields )
        {
            void* target = row.field->in( &values );
            if( row.editor && row.editor->apply( target, ff ) )
            {
                mf::material next = m_value;
                write_fields( values, next );
                set_value( next, m_texts( "material.undo_edit" ) );
            }
            else if( row.editor )
            {
                row.editor->show( target );
            }
        }
        for( model_row& row : m_model_rows )
        {
            if( row.model != m_value.model )
            {
                continue;
            }
            mf::material next = m_value;
            if( apply_model_value( *row.editor, next, *row.parameter, ff ) )
            {
                set_value( next, m_texts( "material.undo_edit" ) );
            }
        }
        process_textures( frame );
        if( m_preview )
        {
            if( m_input.dragging( m_preview_box ) )
            {
                m_preview->orbit( m_input.drag_delta() );
            }
            if( m_input.hovered( m_preview_box ) && frame.input.wheel != 0.0f )
            {
                m_preview->zoom( frame.input.wheel );
            }
        }
    }

    // 確認の球: 見えていて読めたファイルなら枠の大きさで描く(隠れていれば描く先を捨てる)。画像は次に並べるときに出る
    void material_document::submit_views( app::frame_context& frame, bool visible )
    {
        if( !m_preview )
        {
            return;
        }
        const glm::vec2 size = visible && m_valid ? glm::round( m_doc.bounds( m_preview_box ).size() ) : glm::vec2( 0.0f );
        m_preview->submit( frame, glm::uvec2( glm::max( size, glm::vec2( 0.0f ) ) ) );
        const u32 texture_index = m_preview->has_image() ? m_preview->image() : 0;
        if( texture_index != m_preview_texture )
        {
            m_preview_texture = texture_index;
            ui::image_content content;
            content.texture = texture_index != 0 ? texture_index : shader::invalid_index;
            content.size = size;
            m_doc.set_image( m_preview_image, content );
        }
    }
}
