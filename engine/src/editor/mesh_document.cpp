#include "mesh_document.h"

#include "editor_theme.h"
#include "panel_helpers.h"
#include "watched_file.h"

#include "ne/asset/material_file.h"
#include "ne/asset/meta_file.h"
#include "ne/core/image.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"
#include "ne/ui/style_sheet.h"

#include <algorithm>
#include <utility>

namespace ne::editor
{
    namespace
    {
        constexpr std::string_view style = R"nss(
.mesh-root { padding: 6px; gap: 6px; }
.mesh-message { font-size: 11px; color: $warning; padding: 2px 0; }
.mesh-body { gap: 8px; }
.mesh-stage { background: $field; border-radius: 4px; }
.mesh-image-box { draggable: true; cursor: move; }
.mesh-side { width: 340px; padding-left: 8px; }
.mesh-view-hidden { display: none; }
)nss";

        constexpr std::size_t max_wire_edges = 50000;
        constexpr glm::vec4 wire_color = { 0.02f, 0.02f, 0.025f, 0.55f };
        constexpr glm::vec4 bounds_color = { 1.0f, 0.85f, 0.2f, 1.0f };
        constexpr glm::vec4 bone_color = { 0.35f, 0.85f, 1.0f, 1.0f };
        constexpr glm::vec4 selected_bone_color = { 1.0f, 0.55f, 0.15f, 1.0f };
    }

    // --- 設定 ---

    // 元に戻すの状態はメタファイルと同じ「キー = 値」(すべてのキーを書く。GUID は形のために置く)
    std::string mesh_settings_state( const cook::mesh_settings& settings )
    {
        asset::meta_file meta;
        meta.set_id( guid{ 0, 1 } );
        cook::write_mesh_settings( meta, settings, asset::meta_keys::all );
        return meta.serialize();
    }

    cook::mesh_settings mesh_settings_from_state( std::string_view state )
    {
        const auto meta = asset::meta_file::parse( state );
        if( !meta )
        {
            return {};
        }
        auto settings = cook::read_mesh_settings( meta.value() );
        return settings ? settings.value() : cook::mesh_settings{};
    }

    namespace
    {
        void write_mesh_meta( asset::meta_file& meta, const cook::mesh_settings& settings ) { cook::write_mesh_settings( meta, settings ); }

        constexpr meta_settings_format<cook::mesh_settings> mesh_meta_format{ .read = &cook::read_mesh_settings,
                                                                              .write = &write_mesh_meta,
                                                                              .state = &mesh_settings_state,
                                                                              .from_state = &mesh_settings_from_state };
    }

    // 変換済みのメッシュ(GUID はモデルのメタファイルのもの)とスケルトンを読み、頼まれれば元ファイルを調べる(ワーカー)
    struct mesh_document::load_task final : job::task
    {
        const asset::asset_database* assets = nullptr;
        guid id;
        std::filesystem::path source;   // 空なら調べない
        bool cooked = false;
        result<mesh_inspection> inspected = make_error( "" );
        std::optional<cook::model_probe> probed;

        void execute( job::range, u32 ) override
        {
            const asset::asset_entry* entry = assets != nullptr && id.valid() ? assets->find( id ) : nullptr;
            cooked = entry != nullptr;
            if( entry != nullptr )
            {
                auto bytes = platform::read_file( entry->path );
                if( !bytes )
                {
                    inspected = bytes.error();
                }
                else
                {
                    // スケルトンの GUID はメッシュの中にある(先に開いて引く)
                    std::vector<std::byte> skeleton;
                    if( auto view = asset::mesh_file_view::open( bytes.value() ); view && view->skin_info() )
                    {
                        if( const asset::asset_entry* found = assets->find( view->skin_info()->skeleton ) )
                        {
                            if( auto read = platform::read_file( found->path ) )
                            {
                                skeleton = std::move( read ).value();
                            }
                        }
                    }
                    inspected = mesh_inspection::read( std::move( bytes ).value(), skeleton );
                }
            }
            if( !source.empty() )
            {
                if( auto examined = cook::probe_model( source ) )
                {
                    probed = examined.value();
                }
            }
        }
    };

    // --- タブ ---

    std::string_view mesh_document::style_text() noexcept { return style; }

    mesh_document::mesh_document( mesh_document_desc desc )
        : meta_settings_document( std::move( desc.file ), mesh_meta_format, std::move( desc.saved ) ), m_doc( desc.host.doc ), m_input( desc.host.input ), m_root( desc.host.root ),
          m_texts( desc.host.texts ), m_assets( desc.assets ), m_textures( desc.textures ), m_materials( desc.materials ), m_jobs( desc.jobs ),
          m_panels{ desc.panel }
    {
        m_sheet = shared_style_sheet( m_doc, "editor_mesh_document.nss", style );

        ui::layout_style& view = m_doc.edit_layout( desc.host.view );
        view.direction = ui::flex_direction::column;
        // 中身が多くてもタブの高さを超えない(右の列がスクロールする)
        ui::layout_style root_layout = column_layout();
        root_layout.flex_grow = 1.0f;
        root_layout.flex_shrink = 1.0f;
        root_layout.flex_basis = ui::length::px( 0.0f );
        root_layout.min_height = ui::length::px( 0.0f );
        const ui::node root = m_doc.create( desc.host.view, "mesh-root", root_layout );
        m_toolbar = std::make_unique<mesh_toolbar>( m_doc, m_input, m_root, m_texts, root );
        m_message = m_doc.create_text( root, "" );
        m_doc.set_classes( m_message, "mesh-message mesh-view-hidden" );

        ui::layout_style body_layout = row_layout();
        body_layout.flex_grow = 1.0f;
        body_layout.flex_shrink = 1.0f;
        body_layout.flex_basis = ui::length::px( 0.0f );
        body_layout.align_items = ui::align::stretch;
        body_layout.min_height = ui::length::px( 0.0f );
        const ui::node body = m_doc.create( root, "mesh-body", body_layout );
        ui::layout_style stage_layout = grow_layout();
        stage_layout.direction = ui::flex_direction::row;
        stage_layout.align_items = ui::align::stretch;
        const ui::node stage = m_doc.create( body, "mesh-stage", stage_layout );
        if( desc.meshes != nullptr && desc.targets != nullptr )
        {
            m_preview = std::make_unique<mesh_preview_view>( *desc.targets, *desc.meshes );
        }
        ui::layout_style box = grow_layout();
        box.position = ui::position::relative;
        m_image_box = m_doc.create( stage, "mesh-image-box", box );
        ui::layout_style fill;
        fill.position = ui::position::absolute;
        fill.width = ui::length::percent( 100.0f );
        fill.height = ui::length::percent( 100.0f );
        m_image = m_doc.create_image( m_image_box, {}, fill );
        m_uv = std::make_unique<mesh_uv_view>( m_doc, m_input, stage );

        ui::layout_style side_layout = scroll_column();
        side_layout.flex_shrink = 0.0f;
        m_side = m_doc.create( body, "mesh-side", side_layout );
        const ui::node side_panel = m_side;
        m_info = std::make_unique<mesh_info_panel>( m_doc, m_input, m_texts, desc.host.clipboard, side_panel );
        m_settings_panel = std::make_unique<mesh_settings_panel>( m_doc, m_input, m_root, m_texts, desc.host.clipboard, side_panel );

        load_meta();
        show_settings();
        show_toolbar();
        start_load();
    }

    mesh_document::~mesh_document()
    {
        if( m_load && m_jobs != nullptr )
        {
            m_jobs->wait( *m_load );
        }
        m_settings_panel.reset();
        m_info.reset();
        m_toolbar.reset();
        m_uv.reset();
    }

    std::string mesh_document::title() const { return path_to_utf8( file().filename() ); }

    std::string mesh_document::file_name() const { return m_texts.format( "document.mesh", title() ); }

    std::string mesh_document::status() const
    {
        if( !m_inspection )
        {
            return m_load ? std::string( m_texts( "mesh.loading" ) ) : m_load_problem;
        }
        return m_texts.format( "mesh.status", m_inspection->vertex_count(), m_inspection->triangle_count(), m_inspection->submeshes().size() );
    }

    // --- 設定 ---

    void mesh_document::after_save( bool on )
    {
        // 変換を頼めたら、し終えるのを待つ(し終えたら読み直す)
        m_cooking = on;
        m_apply_problem = m_cooking ? std::string() : std::string( m_texts( "mesh.not_cooking" ) );
        m_status_changed = true;   // フィールドと注意は update() でコピーする(Ctrl+S でも)
    }

    void mesh_document::settings_changed()
    {
        show_settings();
        show_message();
    }

    mesh_settings_limits mesh_document::limits() const noexcept
    {
        const bool skinned = ( m_inspection && m_inspection->skin() ) || ( m_probe && m_probe->skinned );
        return { .lightmap_allowed = !skinned, .source_uv = m_probe ? std::optional<bool>( m_probe->second_uv ) : std::nullopt };
    }

    void mesh_document::show_settings()
    {
        m_settings_panel->show( settings(), limits(), can_save() && !m_cooking );
    }

    // --- 読み込み ---

    void mesh_document::start_load()
    {
        if( m_load )
        {
            m_reload_pending = true;   // 読み終えたらもう一度
            return;
        }
        m_load = std::make_unique<load_task>();
        m_load->assets = m_assets;
        m_load->id = id();   // モデルの GUID がメッシュ
        // 元ファイルを調べるのは初めてか、元ファイルが変わったときだけ
        const std::filesystem::file_time_type time = file_time( file() );
        if( !m_probe || time != m_probed_time )
        {
            m_load->source = file();
            m_probed_time = time;
        }
        if( m_jobs == nullptr )
        {
            m_load->execute( {}, 0 );
            finish_load();
            return;
        }
        m_jobs->submit( *m_load );
        show_message();
    }

    void mesh_document::finish_load()
    {
        const std::unique_ptr<load_task> done = std::move( m_load );
        const bool new_mesh = m_loaded_id != done->id || !m_inspection.has_value();
        take_loaded( *done );
        fit_view_state();
        show_loaded( new_mesh );
        if( std::exchange( m_reload_pending, false ) )
        {
            start_load();   // 読んでいる間に変換し終えたもの
        }
    }

    void mesh_document::take_loaded( load_task& done )
    {
        if( !done.source.empty() )
        {
            m_probe = done.probed;
        }
        m_loaded_id = done.id;
        if( !done.cooked )
        {
            m_inspection.reset();
            m_load_problem = std::string( m_texts( "mesh.not_cooked" ) );
        }
        else if( !done.inspected )
        {
            m_inspection.reset();
            m_load_problem = m_texts.format( "mesh.unreadable", done.inspected.error().message );
        }
        else
        {
            m_inspection = std::move( done.inspected ).value();
            m_load_problem.clear();
        }
    }

    void mesh_document::show_loaded( bool new_mesh )
    {
        const mesh_inspection* inspected = m_inspection ? &*m_inspection : nullptr;
        if( m_preview && inspected != nullptr )
        {
            m_preview->set_mesh( m_loaded_id );
            if( new_mesh )
            {
                m_preview->frame( inspected->bounds() );
            }
        }
        resolve_materials();
        m_info->show( inspected, m_morph_weights );
        m_info->show_selection( m_submesh, m_lod, m_bone );
        m_toolbar->set_lods( inspected != nullptr ? inspected->lods() : std::span<const mesh_lod_info>() );
        show_settings();
        push_preview();
        refresh_lines();
        refresh_uv();
        show_toolbar();
    }

    void mesh_document::fit_view_state()
    {
        if( !m_inspection )
        {
            return;
        }
        if( m_morph_weights.size() != m_inspection->morphs().size() )
        {
            m_morph_weights.clear();
            for( const mesh_morph_info& morph : m_inspection->morphs() )
            {
                m_morph_weights.push_back( morph.default_weight );
            }
        }
        m_lod = std::min<u32>( m_lod, static_cast<u32>( m_inspection->lods().size() ) - 1 );
        if( m_bone >= 0 && m_inspection->bone_of_skin( m_bone ) < 0 )
        {
            m_bone = -1;
        }
        if( m_submesh >= static_cast<i32>( m_inspection->submeshes().size() ) )
        {
            m_submesh = -1;
        }
        if( m_uv_set >= m_inspection->uv_set_count() )
        {
            m_uv_set = 0;
        }
    }

    void mesh_document::assets_cooked( std::span<const asset::asset_entry> cooked )
    {
        const bool mine = std::ranges::any_of( cooked, [ & ]( const asset::asset_entry& e ) { return e.id == id(); } );
        if( mine )
        {
            m_cooking = false;
            start_load();
            show_settings();
        }
    }

    void mesh_document::assets_cook_failed( std::span<const cook_failure> failed )
    {
        for( const cook_failure& f : failed )
        {
            if( id().valid() && f.id == id() )   // 変換できたときと同じく GUID で見分ける
            {
                m_cooking = false;
                m_apply_problem = m_texts.format( "mesh.cook_failed", f.message );
                show_settings();
                show_message();
            }
        }
    }

    // --- 見せ方 ---

    void mesh_document::push_preview()
    {
        if( m_preview )
        {
            m_preview->set_mode( m_display );
            m_preview->set_lod( m_lod );
            m_preview->set_selected_joint( m_bone );
            m_preview->set_morph_weights( m_morph_weights );
        }
    }

    void mesh_document::set_view_mode( view_mode next )
    {
        m_mode = next;
        show_toolbar();
    }

    void mesh_document::set_display( render::mesh_preview_mode next )
    {
        m_display = next;
        show_toolbar();
        push_preview();
    }

    void mesh_document::set_overlays( const mesh_overlays& next )
    {
        if( next == m_overlays )
        {
            return;
        }
        m_overlays = next;
        show_toolbar();
        refresh_lines();
    }

    void mesh_document::set_lod( u32 level )
    {
        const u32 last = m_inspection ? static_cast<u32>( m_inspection->lods().size() ) - 1 : 0;
        m_lod = std::min( level, last );
        show_toolbar();
        m_info->show_selection( m_submesh, m_lod, m_bone );
        push_preview();
        refresh_lines();
    }

    void mesh_document::select_bone( i32 skin )
    {
        m_bone = m_inspection && m_inspection->bone_of_skin( skin ) >= 0 ? skin : -1;
        m_info->show_selection( m_submesh, m_lod, m_bone );
        push_preview();
        refresh_lines();
    }

    void mesh_document::select_submesh( i32 submesh )
    {
        m_submesh = m_inspection && submesh >= 0 && submesh < static_cast<i32>( m_inspection->submeshes().size() ) ? submesh : -1;
        m_info->show_selection( m_submesh, m_lod, m_bone );
        refresh_uv();
    }

    void mesh_document::set_morph_weight( u32 target, float weight )
    {
        if( target >= m_morph_weights.size() )
        {
            return;
        }
        m_morph_weights[ target ] = std::clamp( weight, 0.0f, 1.0f );
        m_info->show_morph_weight( target, m_morph_weights[ target ] );
        push_preview();
    }

    void mesh_document::reset_morphs()
    {
        std::ranges::fill( m_morph_weights, 0.0f );
        m_info->show_morph_weights( m_morph_weights );
        push_preview();
    }

    void mesh_document::set_uv_set( u32 set )
    {
        m_uv_set = m_inspection && set < m_inspection->uv_set_count() ? set : 0;
        show_toolbar();
        refresh_uv();
    }

    void mesh_document::set_uv_background( uv_background choice )
    {
        m_background = choice;
        show_toolbar();
        refresh_uv();
    }

    void mesh_document::frame_all()
    {
        if( m_preview && m_inspection )
        {
            m_preview->frame( m_inspection->bounds() );
        }
        m_uv->fit();
    }

    void mesh_document::show_toolbar()
    {
        const bool model = m_mode == view_mode::model;
        m_toolbar->show( { .mode = m_mode,
                           .display = m_display,
                           .overlays = m_overlays,
                           .lod = m_lod,
                           .uv_set = m_uv_set,
                           .background = m_background,
                           .two_uv_sets = m_inspection && m_inspection->uv_set_count() > 1,
                           .has_bones = m_inspection && !m_inspection->bones().empty() } );
        m_doc.toggle_class( m_image_box, "mesh-view-hidden", !model );
        m_doc.toggle_class( m_uv->canvas(), "mesh-view-hidden", model );
        show_message();
    }

    void mesh_document::show_message()
    {
        const bool model = m_mode == view_mode::model;
        std::string message = meta_problem();
        const auto add = [ &message ]( std::string_view line ) {
            if( !line.empty() )
            {
                message += message.empty() ? "" : "\n";
                message += line;
            }
        };
        add( m_load ? m_texts( "mesh.loading" ) : std::string_view( m_load_problem ) );
        add( m_cooking ? m_texts( "mesh.cooking" ) : std::string_view( m_apply_problem ) );
        if( model && m_wire_truncated && m_overlays.wireframe )
        {
            add( m_texts.format( "mesh.wire_truncated", max_wire_edges ) );
        }
        if( !model && m_uv->truncated() )
        {
            add( m_texts.format( "mesh.uv_truncated", mesh_uv_view::max_edges ) );
        }
        m_doc.set_text( m_message, message );
        m_doc.toggle_class( m_message, "mesh-view-hidden", message.empty() );
    }

    void mesh_document::refresh_lines()
    {
        m_wire_truncated = false;
        if( !m_preview )
        {
            return;
        }
        scene::debug_draw lines;
        if( m_inspection )
        {
            if( m_overlays.wireframe )
            {
                m_wire_truncated = m_inspection->add_wireframe( lines, m_lod, wire_color, max_wire_edges );
            }
            if( m_overlays.bounds )
            {
                m_inspection->add_bounds( lines, bounds_color );
            }
            if( m_overlays.bones )
            {
                m_inspection->add_bones( lines, m_bone, bone_color, selected_bone_color );
            }
        }
        m_preview->set_lines( lines.take( 0.0f ) );
        show_message();
    }

    void mesh_document::resolve_materials()
    {
        m_slot_materials.clear();
        if( m_inspection && m_materials != nullptr )
        {
            for( const guid& asset_id : m_inspection->default_materials() )   // ゲームと同じ: 変換済みのメッシュのスロットの既定
            {
                m_slot_materials.push_back( asset_id ? m_materials->load( asset_id ) : render::material_asset{} );
            }
        }
        if( m_preview )
        {
            m_preview->set_materials( m_slot_materials );
        }
    }

    void mesh_document::refresh_uv()
    {
        if( !m_inspection )
        {
            m_uv->set_geometry( {}, {} );
            show_message();
            return;
        }
        const std::vector<glm::vec2> uvs = m_inspection->uvs( m_uv_set );
        std::vector<std::span<const u32>> parts;
        for( u32 s = 0; s < m_inspection->submeshes().size(); ++s )
        {
            parts.push_back( m_inspection->lod_indices( 0, s ) );
        }
        m_uv->set_geometry( uvs, parts );
        m_uv->set_selected( m_submesh );

        // ベースカラー: 選んだサブメッシュ(無ければ 1 つ目)のスロットのマテリアル(空・読めなければ既定のマテリアル)
        const i32 slot = m_inspection->material_slot( m_submesh );
        const render::gpu_material* material =
            slot >= 0 && static_cast<std::size_t>( slot ) < m_slot_materials.size() ? m_slot_materials[ static_cast<std::size_t>( slot ) ].get() : nullptr;
        m_materials_shown = std::ranges::none_of( m_slot_materials, []( const render::material_asset& m ) { return m && m.state() == asset::asset_state::loading; } );
        const asset::material_format::material shown = material != nullptr ? material->source : asset::default_material();
        const auto channel = []( float v ) { return static_cast<u8>( image::linear_to_srgb( v ) * 255.0f + 0.5f ); };
        const ui::color flat{ channel( shown.base_color[ 0 ] ), channel( shown.base_color[ 1 ] ), channel( shown.base_color[ 2 ] ), 255 };
        const guid texture_id = shown.base_color_texture;
        if( m_background == uv_background::base_color && texture_id.valid() && m_textures != nullptr )
        {
            if( !m_base_color || m_base_color->id() != texture_id )
            {
                m_base_color = m_textures->load( texture_id );
            }
        }
        else
        {
            m_base_color.reset();
        }
        const render::gpu_texture* ready = m_base_color ? m_base_color->get() : nullptr;
        m_base_color_shown = !m_base_color || m_base_color->ready() || m_base_color->failed();
        m_uv->set_background( m_background, ready != nullptr ? ready->bindless : 0u, flat );
        show_message();
    }

    // --- 1 フレーム ---

    void mesh_document::process_toolbar()
    {
        m_toolbar->process();
        const mesh_toolbar_events& e = m_toolbar->events();
        if( e.mode )
        {
            set_view_mode( *e.mode );
        }
        if( e.display )
        {
            set_display( *e.display );
        }
        if( e.overlays )
        {
            set_overlays( *e.overlays );
        }
        if( e.lod )
        {
            set_lod( *e.lod );
        }
        if( e.frame_all )
        {
            frame_all();
        }

        if( e.uv_set )
        {
            set_uv_set( *e.uv_set );
        }
        if( e.background )
        {
            set_uv_background( *e.background );
        }
    }

    void mesh_document::process_info()
    {
        const mesh_info_events& e = m_info->events();
        if( e.submesh )
        {
            select_submesh( *e.submesh );
        }
        if( e.lod )
        {
            set_lod( *e.lod );
        }
        if( e.bone )
        {
            select_bone( *e.bone );
        }
        if( e.reset_morphs )
        {
            reset_morphs();
        }
        if( e.morph )
        {
            set_morph_weight( e.morph->first, e.morph->second );
        }
    }

    // 3D: 左ドラッグで回る、中ボタンのドラッグで動かす、ホイールで寄る
    void mesh_document::process_model( const editor_frame& frame )
    {
        if( !m_preview || m_mode != view_mode::model )
        {
            m_middle_cursor = glm::vec2( -1.0f );
            return;
        }
        if( m_input.dragging( m_image_box ) )
        {
            m_preview->orbit( m_input.drag_delta() );
        }
        const ui::rect area = m_doc.bounds( m_image_box );
        const bool inside = area.contains( frame.raw.cursor ) && m_input.hovered( m_image_box );
        if( frame.raw.down( platform::mouse_button::middle ) )
        {
            if( m_middle_cursor.x >= 0.0f )
            {
                m_preview->pan( frame.raw.cursor - m_middle_cursor, area.height() );
                m_middle_cursor = frame.raw.cursor;
            }
            else if( frame.raw.pressed( platform::mouse_button::middle ) && inside )
            {
                m_middle_cursor = frame.raw.cursor;
            }
        }
        else
        {
            m_middle_cursor = glm::vec2( -1.0f );
        }
        if( inside && frame.input.wheel != 0.0f )
        {
            m_preview->zoom( frame.input.wheel );
        }
        if( m_input.double_clicked( m_image_box ) )
        {
            frame_all();
        }
    }

    void mesh_document::process( const editor_frame& frame )
    {
        process_toolbar();
        m_info->process();
        process_info();
        m_settings_panel->process();
        if( const std::optional<mesh_settings_edit>& edit = m_settings_panel->edited() )
        {
            set_settings( edit->settings, edit->undo_name );
        }
        if( m_settings_panel->apply_requested() )
        {
            if( auto saved = save(); !saved )
            {
                m_apply_problem = m_texts.format( "mesh.save_failed", saved.error().message );
                m_status_changed = true;
            }
        }
        process_model( frame );
        if( m_mode == view_mode::uv )
        {
            m_uv->process( frame.raw );
        }
    }

    void mesh_document::update( float )
    {
        if( std::exchange( m_status_changed, false ) )
        {
            show_settings();
            show_message();
        }
        if( m_load && m_load->done() )
        {
            finish_load();
        }
        const bool materials_loading =
            std::ranges::any_of( m_slot_materials, []( const render::material_asset& m ) { return m && m.state() == asset::asset_state::loading; } );
        if( ( m_base_color && !m_base_color_shown && ( m_base_color->ready() || m_base_color->failed() ) ) || ( !m_materials_shown && !materials_loading ) )
        {
            refresh_uv();   // UV の背景のマテリアル・テクスチャが読めた
        }
    }

    // 3D: 見えていて読めたメッシュなら枠の大きさで描く(隠れていれば描く先を捨てる)
    void mesh_document::submit_views( app::frame_context& frame, bool visible )
    {
        if( !m_preview )
        {
            return;
        }
        const bool shown = visible && m_mode == view_mode::model && m_inspection.has_value();
        const glm::vec2 size = shown ? glm::round( m_doc.bounds( m_image_box ).size() ) : glm::vec2( 0.0f );
        m_preview->submit( frame, glm::uvec2( glm::max( size, glm::vec2( 0.0f ) ) ) );
        const u32 texture = m_preview->has_image() ? m_preview->image() : 0;
        if( texture != m_image_texture || size != m_image_size )
        {
            m_image_texture = texture;
            m_image_size = size;
            ui::image_content content;
            content.texture = texture != 0 ? texture : shader::invalid_index;
            content.size = size;
            m_doc.set_image( m_image, content );
        }
    }
}
