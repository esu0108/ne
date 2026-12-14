#include "assets_panel.h"

#include "asset_path.h"
#include "ne/editor/asset_placement.h"
#include "editor_theme.h"
#include "new_asset.h"
#include "panel_helpers.h"

#include "ne/core/utf8.h"
#include "ne/asset/texture_format.h"
#include "ne/render/gpu_mesh.h"
#include "ne/ui/world_panel.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <system_error>
#include <utility>

namespace ne::editor
{
    namespace
    {
        // メニューの項目
        enum class menu_id : u32
        {
            copy_guid = 1,
            copy_path,
            reveal,
            place,
            open,
            rename,
            remove,
            new_folder,
            import,
            type_all = 100,
            type_first = 101,   // + 種類の番号
            new_first = 200,    // + new_asset_kinds() の番号
            usage_first = 300,  // + texture_format::all_usages の番号
        };

        constexpr u32 id_of( menu_id id ) noexcept
        {
            return static_cast<u32>( id );
        }

        ui::menu_item action( menu_id id, std::string_view label, std::string_view shortcut = {}, bool enabled = true )
        {
            return ui::menu_item::action( id_of( id ), std::string( label ), std::string( shortcut ), enabled );
        }

        constexpr std::string_view style = R"nss(
.assets-bar { gap: 6px; padding: 5px 6px; }
.assets-field { padding: 0 8px; border-radius: 5px; background: $field; border: 1px $border; }
.assets-field:focus { border-color: $accent; }
.assets-type { padding: 0 8px; gap: 4px; border-radius: 5px; cursor: pointer; font-size: 12px; color: $text-body; }
.assets-type:hover { background: $hover; }
.assets-type.on { background: $accent-33; color: $text; }
.assets-type-text { font-size: 12px; white-space: nowrap; }
.assets-view { border-radius: 5px; cursor: pointer; color: $text-body; }
.assets-view:hover { background: $hover; }
.assets-rename { gap: 6px; padding: 3px 6px; background: #121418; }
.assets-rename-label { font-size: 11px; color: $text-muted; white-space: nowrap; }
.assets-hidden { display: none; }
)nss";
    }

    glm::vec3 drop_point( const ui::world_camera& camera, glm::vec2 pixel ) noexcept
    {
        const ui::ray r = camera.ray_at( pixel );
        if( r.direction.y < -1e-4f )
        {
            const float t = -r.origin.y / r.direction.y;
            if( t > 0.0f && t < 500.0f )
            {
                return r.origin + r.direction * t;
            }
        }
        return camera.position + camera.forward * 5.0f;
    }

    assets_panel::assets_panel( const assets_context& context )
        : m_doc( context.doc ),
          m_input( context.input ),
          m_texts( context.texts ),
          m_clipboard( context.clipboard ),
          m_reveal( context.reveal ),
          m_openable( context.openable ),
          m_choose_imports( context.choose_imports ),
          m_catalog( context.assets ),
          m_operations( { .catalog = m_catalog,
                          .texts = context.texts,
                          .source_root = context.source_root,
                          .trash_root = context.trash_root,
                          .workspace = context.workspace,
                          .restored = [ this ]( const asset_focus& focus ) { show_focus( focus ); },
                          .cook = context.cook } ),
          m_content( context.content ),
          m_menu( context.root )
    {
        m_sheet = shared_style_sheet( m_doc, "editor_assets.nss", style );
        ui::layout_style& column = m_doc.edit_layout( m_content );
        column.direction = ui::flex_direction::column;
        create_top_bar();
        // 中ほど: パンくず・木・セル・下のフィールド
        m_list = std::make_unique<asset_list_view>( asset_list_context{ .doc = m_doc,
                                                                        .input = m_input,
                                                                        .parent = m_content,
                                                                        .catalog = m_catalog,
                                                                        .texts = m_texts,
                                                                        .has_database = context.assets != nullptr,
                                                                        .view = context.view } );
        create_rename_bar();
        show_view_button();
    }

    assets_panel::~assets_panel()
    {
        m_list.reset();
        m_search.reset();
        m_rename.reset();
    }

    void assets_panel::create_top_bar()
    {
        // [検索 ……] [種類 ▾] [木 / セル]: [検索 ……] [種類 ▾] [木 / セル]
        const ui::node top = m_doc.create( m_content, "assets-bar", row_layout( 34.0f ) );
        ui::layout_style field;
        field.flex_grow = 1.0f;
        field.min_width = ui::length::px( 0.0f );
        field.height = ui::length::px( 24.0f );
        m_search = std::make_unique<ui::text_field>( m_doc, m_input, top, editor_field_options( 12.0f, m_clipboard, m_texts( "assets.search" ) ), field );
        m_doc.add_class( m_search->box(), "assets-field" );
        m_type_button = m_doc.create( top, "assets-type", row_layout( 24.0f ) );
        m_type_label = m_doc.create_text( m_type_button, m_texts( "assets.type_all" ) );
        m_doc.set_classes( m_type_label, "assets-type-text" );
        m_doc.create_icon( m_type_button, "chevron-down", fixed_size( 11.0f ) );
        ui::layout_style square = fixed_size( 24.0f );
        square.justify_content = ui::justify::center;
        square.align_items = ui::align::center;
        m_view_button = m_doc.create( top, "assets-view", square );
        m_tree_icon = m_doc.create_icon( m_view_button, "list", fixed_size( 14.0f ) );
        m_grid_icon = m_doc.create_icon( m_view_button, "grid", fixed_size( 14.0f ) );

    }

    void assets_panel::create_rename_bar()
    {
        // 名前を変えるフィールド(変えている間だけ)
        m_rename_bar = m_doc.create( m_content, "assets-rename assets-hidden", row_layout( 28.0f ) );
        m_doc.set_classes( m_doc.create_text( m_rename_bar, m_texts( "assets.rename_label" ) ), "assets-rename-label" );
        ui::layout_style rename_layout = grow_layout();
        rename_layout.height = ui::length::px( 22.0f );
        m_rename = std::make_unique<ui::text_field>( m_doc, m_input, m_rename_bar, editor_field_options( 12.0f, m_clipboard ), rename_layout );
        m_doc.add_class( m_rename->box(), "assets-field" );

    }

    void assets_panel::show_view_button()
    {
        const bool tree = m_list->view() == asset_view::tree;
        m_doc.toggle_class( m_tree_icon, "assets-hidden", tree );   // 押すと替わる先のアイコン
        m_doc.toggle_class( m_grid_icon, "assets-hidden", !tree );
    }

    void assets_panel::show_focus( const asset_focus& focus )
    {
        m_list->refresh();
        // 見せる置き場: 戻ってきたものならその置き場、無くなったものならそれがあったフォルダ(セルならそこへ移る。今いればそのまま)
        const std::string place = focus.select ? std::string( asset_path::parent( focus.path ) ) : focus.path;
        if( m_list->view() == asset_view::icons && place != m_list->current_folder() )
        {
            open_folder( place );
        }
        if( !focus.select )
        {
            return;
        }
        m_list->reveal( focus.path );
        m_list->refresh();
        m_list->choose( focus.folder ? std::nullopt : std::optional<std::string>( focus.path ),
                        focus.folder ? std::optional<std::string>( focus.path ) : std::nullopt );
    }

    bool assets_panel::typing() const noexcept
    {
        return m_search->focused() || ( m_renaming && m_rename->focused() );
    }

    void assets_panel::set_view( asset_view next_view )
    {
        if( next_view != m_list->view() )
        {
            m_list->set_view( next_view );
            m_view_changed = true;
            show_view_button();
        }
    }

    void assets_panel::open_folder( std::string_view path )
    {
        m_search->set_text( "" );
        m_list->open_folder( path );
    }

    void assets_panel::set_type_filter( std::string filter )
    {
        m_doc.set_text( m_type_label, filter.empty() ? m_texts( "assets.type_all" ) : std::string_view( filter ) );
        m_doc.toggle_class( m_type_button, "on", !filter.empty() );
        m_list->set_type( std::move( filter ) );
    }

    // --- 操作 ---

    void assets_panel::create( std::string_view folder, std::size_t kind )
    {
        const std::span<const new_asset_kind> kinds = new_asset_kinds();
        if( kind >= kinds.size() )
        {
            return;
        }
        const std::optional<std::string> made = m_operations.create( folder, kinds[ kind ] );
        if( !made )
        {
            return;
        }
        m_list->reveal( *made );   // 木で見えるように
        m_list->refresh();
        m_list->choose( made, std::nullopt );
        if( const asset::asset_entry* entry = m_catalog.find( *made ) )
        {
            m_requests.push_back( { .entry = entry, .kind = asset_request_kind::open } );
        }
    }

    bool assets_panel::import_files( std::string_view folder, std::span<const std::filesystem::path> files )
    {
        const std::vector<std::string> imported = m_operations.import_files( folder, files );
        if( imported.empty() )
        {
            return false;
        }
        m_list->reveal( imported.front() );   // 木で見えるように
        m_list->refresh();
        m_list->choose( imported.front(), std::nullopt );
        return true;
    }

    void assets_panel::cooked( std::span<const asset::asset_entry> entries )
    {
        bool changed = false;
        for( const asset::asset_entry& entry : entries )
        {
            // 子アセット(スケルトン・アニメーション。"<元ファイル>#<名前>")は元ファイルで確認する
            const std::string_view file = std::string_view( entry.source ).substr( 0, entry.source.find( '#' ) );
            std::error_code ec;
            if( m_operations.editable() && std::filesystem::exists( m_operations.source_root() / utf8_to_path( file ), ec ) )
            {
                (void)m_catalog.add( entry );   // 同じ名前なら中身を置き換える(選んでいるものはそのまま)
                changed = true;
            }
        }
        if( changed )
        {
            m_list->refresh();
        }
    }

    bool assets_panel::rename( const asset::asset_entry& entry, std::string_view new_name )
    {
        const std::optional<std::string> next = m_operations.rename( entry.source, new_name );
        if( next )
        {
            m_list->refresh();
            m_list->choose( next, std::nullopt );
        }
        return next.has_value();
    }

    bool assets_panel::move( const asset::asset_entry& entry, std::string_view folder )
    {
        return move_items( { asset_item{ .path = entry.source } }, folder );   // 動くと entry は無くなる(名前をコピーしてから)
    }

    bool assets_panel::remove( const asset::asset_entry& entry )
    {
        const std::string source = entry.source;   // 消すと entry は無くなる
        if( !m_operations.remove( source ) )
        {
            return false;
        }
        if( m_renaming && !m_renaming->folder && m_renaming->path == source )
        {
            end_rename();
        }
        m_list->refresh();
        return true;
    }

    // 選んでいるものをまとめて(元に戻すも 1 回)
    bool assets_panel::remove_selection()
    {
        const std::vector<asset_item> items( m_list->selection().begin(), m_list->selection().end() );
        if( items.empty() || !m_operations.remove_many( items ) )
        {
            return false;
        }
        if( m_renaming && std::ranges::any_of( items, [ & ]( const asset_item& item ) { return asset_path::is_inside( m_renaming->path, item.path ); } ) )
        {
            end_rename();
        }
        for( const asset_item& item : items )
        {
            if( item.folder )
            {
                m_list->folder_removed( item.path );
            }
        }
        m_list->refresh();
        return true;
    }

    bool assets_panel::move_selection( std::string_view folder )
    {
        return move_items( std::vector<asset_item>( m_list->selection().begin(), m_list->selection().end() ), folder );
    }

    // 動かして(1 つの操作)、動いた先で選ぶ。動いたフォルダは開いている・今いる状態も付いていく
    bool assets_panel::move_items( const std::vector<asset_item>& items, std::string_view folder )
    {
        const std::optional<std::vector<asset_relocation>> moved = m_operations.move_many( items, folder );
        if( !moved )
        {
            return false;
        }
        std::vector<asset_item> next;
        for( const asset_relocation& r : *moved )
        {
            if( r.folder )
            {
                m_list->folder_renamed( r.from, r.to );
            }
            m_list->reveal( r.to );
            next.push_back( { .path = r.to, .folder = r.folder } );
        }
        m_list->refresh();
        m_list->select_items( std::move( next ) );   // 動いた先で選んだまま
        return true;
    }

    bool assets_panel::write_file( std::string_view source, std::string_view contents, std::string_view undo_name )
    {
        return m_operations.write_file( source, contents, undo_name );
    }

    bool assets_panel::create_folder( std::string_view parent )
    {
        const std::optional<std::string> made = m_operations.create_folder( parent );
        if( !made )
        {
            return false;
        }
        m_list->reveal( *made );
        m_list->refresh();
        m_list->choose( std::nullopt, made );
        begin_rename_folder( *made );   // 続けて名前を付ける
        return true;
    }

    bool assets_panel::rename_folder( std::string_view folder, std::string_view new_name )
    {
        const std::string from( folder );
        const std::optional<std::string> next = m_operations.rename_folder( from, new_name );
        if( !next )
        {
            return false;
        }
        m_list->folder_renamed( from, *next );
        m_list->refresh();
        m_list->choose( std::nullopt, next );
        return true;
    }

    bool assets_panel::remove_folder( std::string_view folder )
    {
        const std::string path( folder );
        if( !m_operations.remove_folder( path ) )
        {
            return false;
        }
        m_list->folder_removed( path );
        m_list->refresh();
        return true;
    }

    // --- 名前のフィールド ---

    void assets_panel::begin_rename_bar( std::string_view text, std::size_t select_end )
    {
        m_rename->set_text( text );
        m_rename->select( 0, static_cast<u32>( select_end ) );
        m_doc.remove_class( m_rename_bar, "assets-hidden" );
        m_input.set_focus( m_rename->box() );
        m_rename_commit.reset();
    }

    void assets_panel::begin_rename( const asset::asset_entry& entry )
    {
        m_renaming = rename_target{ .path = entry.source, .folder = false };
        const std::string_view name = asset_path::name( entry.source );
        const std::size_t dot = name.rfind( '.' );
        begin_rename_bar( name, dot == std::string_view::npos || dot == 0 ? name.size() : dot );   // 拡張子の前まで
    }

    void assets_panel::begin_rename_folder( std::string_view folder )
    {
        if( folder.empty() )
        {
            return;   // ルート(assets)は変えない
        }
        m_renaming = rename_target{ .path = std::string( folder ), .folder = true };
        const std::string_view name = asset_path::name( folder );
        begin_rename_bar( name, name.size() );
    }

    void assets_panel::end_rename()
    {
        m_renaming.reset();
        m_doc.add_class( m_rename_bar, "assets-hidden" );
        if( m_rename->focused() )
        {
            m_input.set_focus( {} );
        }
    }

    // 名前のフィールド: Enter で決める、Esc か外を押すとやめる
    void assets_panel::process_rename( const editor_frame& frame )
    {
        if( !m_renaming )
        {
            if( m_active && !typing() && !m_menu.is_open() && m_operations.editable() && m_list->selection().size() == 1 &&
                frame.input.pressed( platform::key::f2 ) )
            {
                if( const asset::asset_entry* entry = m_list->chosen_entry() )
                {
                    begin_rename( *entry );
                }
                else if( const std::optional<std::string> folder = m_list->chosen_folder() )
                {
                    begin_rename_folder( *folder );
                }
            }
            return;
        }
        m_rename->process();
        if( m_rename->submitted() )
        {
            const rename_target target = *m_renaming;
            const std::string next = m_rename->text();
            end_rename();
            if( next == asset_path::name( target.path ) )
            {
                return;
            }
            if( target.folder )
            {
                (void)rename_folder( target.path, next );
            }
            else if( const asset::asset_entry* entry = m_catalog.find( target.path ) )
            {
                (void)rename( *entry, next );
            }
            return;
        }
        if( m_rename_commit.left( *m_rename ) || frame.input.pressed( platform::key::escape ) )
        {
            end_rename();
        }
    }

    // --- 1 フレーム ---

    void assets_panel::process( const editor_frame& frame )
    {
        const platform::input_state& raw = frame.raw;
        m_requests.clear();
        m_view_changed = false;
        const auto press = std::ranges::find_if( raw.pointer_events, []( const platform::pointer_event& p ) { return p.down; } );
        if( press != raw.pointer_events.end() && !m_menu.is_open() )
        {
            m_active = m_doc.bounds( m_content ).contains( press->position );
        }
        process_rename( frame );
        m_search->process();
        if( m_search->changed() )
        {
            m_list->set_query( ascii_lower( m_search->text() ) );
        }
        m_menu.process();
        handle_menu();
        if( m_input.clicked( m_type_button ) )
        {
            open_type_menu();
        }
        if( m_input.clicked( m_view_button ) )
        {
            set_view( m_list->view() == asset_view::tree ? asset_view::icons : asset_view::tree );
        }
        handle_list( m_list->process( raw ), raw );
        if( m_list->query().empty() && !m_search->text().empty() )
        {
            m_search->set_text( "" );   // 一覧がフォルダへ移って検索をやめた
        }
        handle_keys( frame.input );
        for( const platform::file_drop& drop : raw.file_drops )   // エクスプローラーから
        {
            (void)import_files( folder_at( drop.position ), drop.paths );
        }
        if( m_drag && ( !m_input.press_target().valid() || !( m_drag->folder ? m_catalog.has_folder( m_drag->path ) : dragging() != nullptr ) ) )
        {
            m_drag.reset();   // 取り消した(Esc)・無くなった
        }
        m_list->refresh();
        m_list->update( m_input.focus() );
    }

    void assets_panel::handle_list( const std::vector<asset_list_event>& events, const platform::input_state& raw )
    {
        for( const asset_list_event& e : events )
        {
            const asset_row* row = e.index ? &m_list->rows()[ *e.index ] : nullptr;
            switch( e.kind )
            {
            case asset_list_event_kind::activate: activate( *row->entry ); break;
            case asset_list_event_kind::context_menu:
                if( row == nullptr )
                {
                    open_folder_menu( m_list->current_folder(), e.position, e.source );   // 何も無い所: 今のフォルダ
                }
                else if( m_list->selection().size() > 1 )
                {
                    open_selection_menu( e.position, e.source );   // 選んでいるものの上: まとめて
                }
                else if( row->entry != nullptr )
                {
                    open_item_menu( *row->entry, e.position, e.source );
                }
                else
                {
                    open_folder_menu( row->folder, e.position, e.source );
                }
                break;
            case asset_list_event_kind::drag_start:
                m_drag = row->entry != nullptr ? asset_item{ .path = row->entry->source } : asset_item{ .path = row->folder, .folder = true };
                break;
            case asset_list_event_kind::drag_end:
                if( const std::optional<asset_item> dragged = std::exchange( m_drag, std::nullopt ) )
                {
                    const asset::asset_entry* entry = dragged->folder ? nullptr : m_catalog.find( dragged->path );
                    if( !drop_on_folder( *dragged, raw.cursor ) && entry != nullptr )   // パネルの外で離した: シーンなどへ(アセットだけ)
                    {
                        m_requests.push_back( { .entry = entry, .kind = asset_request_kind::drop, .position = raw.cursor } );
                    }
                    return;   // 並びが変わったかもしれない
                }
                break;
            }
        }
    }

    void assets_panel::activate( const asset::asset_entry& entry )
    {
        if( is_model( &entry ) && m_openable && m_openable( entry ) )   // モデルはタブで開く(置くのはドラッグか右クリック)
        {
            m_requests.push_back( { .entry = &entry, .kind = asset_request_kind::open } );
        }
        else if( is_placeable( &entry ) )
        {
            m_requests.push_back( { .entry = &entry, .kind = asset_request_kind::place } );
        }
        else if( m_openable && m_openable( entry ) )
        {
            m_requests.push_back( { .entry = &entry, .kind = asset_request_kind::open } );
        }
    }

    // ドラッグしているもの(アセットかフォルダ)を離した所: フォルダの行ならそこへ動かす。パネルの中で離したら true(外へは出さない)
    bool assets_panel::drop_on_folder( const asset_item& dragged, glm::vec2 cursor )
    {
        const ui::node hit = m_doc.hit_test( cursor );
        if( !hit.valid() || !m_doc.within( hit, m_content ) )
        {
            return false;
        }
        const std::optional<u32> index = m_list->row_at( cursor );
        if( !index || m_list->rows()[ *index ].entry != nullptr || !m_operations.editable() )
        {
            return true;
        }
        const std::string folder = m_list->rows()[ *index ].folder;
        if( m_list->is_selected( dragged ) )
        {
            (void)move_selection( folder );   // 選んでいるものをまとめて
        }
        else
        {
            (void)move_items( { dragged }, folder );
        }
        return true;   // アセットの上・何も無い所・パネルのほかの所では何もしない
    }

    std::string assets_panel::folder_at( glm::vec2 point ) const
    {
        if( m_doc.bounds( m_content ).contains( point ) )
        {
            if( const std::optional<u32> index = m_list->row_at( point ) )
            {
                const asset_row& row = m_list->rows()[ *index ];
                return row.entry != nullptr ? std::string( asset_path::parent( row.entry->source ) ) : row.folder;
            }
        }
        return m_list->current_folder();
    }

    // Ctrl+C: 主のアセットの GUID をコピー。Ctrl+A: 並んでいるものを全部選ぶ。Delete: 選んでいるものを削除
    void assets_panel::handle_keys( const platform::input_state& input )
    {
        if( !m_active || typing() || m_menu.is_open() )
        {
            return;
        }
        for( const platform::text_event& t : input.text_events )
        {
            if( t.type != platform::text_event::kind::key )
            {
                continue;
            }
            if( t.pressed_key == platform::key::c && t.control )
            {
                if( const asset::asset_entry* entry = m_list->chosen_entry() )
                {
                    copy_text( entry->id.to_string() );
                }
            }
            else if( t.pressed_key == platform::key::a && t.control )
            {
                m_list->select_all();
            }
            else if( t.pressed_key == platform::key::delete_key && !m_list->selection().empty() && m_operations.removable() )
            {
                (void)remove_selection();
                return;
            }
        }
    }

    std::string assets_panel::source_path( const asset::asset_entry& entry ) const
    {
        const std::filesystem::path& root = m_operations.source_root();
        return root.empty() ? entry.source : path_to_utf8( ( root / utf8_to_path( entry.source ) ).lexically_normal() );
    }

    void assets_panel::copy_text( std::string_view text )
    {
        if( m_clipboard != nullptr )
        {
            m_clipboard->set_text( text );
        }
    }

    // --- メニュー ---

    ui::menu_item assets_panel::new_submenu() const
    {
        std::vector<ui::menu_item> children;
        children.push_back( action( menu_id::new_folder, m_texts( "assets.new_folder" ) ) );
        children.push_back( ui::menu_item::divider() );
        const std::span<const new_asset_kind> kinds = new_asset_kinds();
        for( u32 i = 0; i < kinds.size(); ++i )
        {
            children.push_back( ui::menu_item::action( id_of( menu_id::new_first ) + i, std::string( m_texts( kinds[ i ].label_key ) ) ) );
        }
        return ui::menu_item::submenu( std::string( m_texts( "assets.new" ) ), std::move( children ), m_operations.editable() );
    }

    void assets_panel::add_import_item( std::vector<ui::menu_item>& entries ) const
    {
        if( m_choose_imports )
        {
            entries.push_back( action( menu_id::import, m_texts( "assets.import" ), {}, m_operations.editable() ) );
        }
    }

    void assets_panel::open_item_menu( const asset::asset_entry& entry, glm::vec2 position, ui::input_source source )
    {
        m_menu_kind = menu_kind::item;
        m_menu_source = entry.source;
        m_menu_folder = std::string( asset_path::parent( entry.source ) );
        const bool editable = m_operations.editable();
        std::vector<ui::menu_item> entries;
        entries.push_back( action( menu_id::copy_guid, m_texts( "assets.copy_guid" ), "Ctrl+C" ) );
        entries.push_back( action( menu_id::copy_path, m_texts( "assets.copy_path" ) ) );
        if( m_reveal )
        {
            entries.push_back( action( menu_id::reveal, m_texts( "assets.reveal" ), {}, editable ) );
        }
        const bool openable = m_openable && m_openable( entry );
        if( is_placeable( &entry ) || openable )
        {
            entries.push_back( ui::menu_item::divider() );
        }
        if( is_placeable( &entry ) )
        {
            entries.push_back( action( menu_id::place, m_texts( "assets.place" ) ) );
        }
        if( openable && ( !is_placeable( &entry ) || is_model( &entry ) ) )   // モデルは置くことも開くこともできる
        {
            entries.push_back( action( menu_id::open, m_texts( "assets.open" ) ) );
        }
        if( entry.type == "texture" && entry.source.find( '#' ) == std::string::npos )   // 画像のテクスチャ(子アセットは除く)
        {
            const std::optional<asset::texture_format::usage> current = m_operations.texture_usage( entry.source );
            std::vector<ui::menu_item> usages;
            for( u32 i = 0; i < std::size( asset::texture_format::all_usages ); ++i )
            {
                const asset::texture_format::usage usage = asset::texture_format::all_usages[ i ];
                const std::string_view name = asset::texture_format::usage_name( usage );
                usages.push_back( ui::menu_item::check( id_of( menu_id::usage_first ) + i, std::string( m_texts( std::format( "assets.usage_{}", name ) ) ),
                                                        current == usage ) );
            }
            entries.push_back( ui::menu_item::divider() );
            entries.push_back( ui::menu_item::submenu( std::string( m_texts( "assets.usage" ) ), std::move( usages ), editable ) );
        }
        entries.push_back( ui::menu_item::divider() );
        entries.push_back( action( menu_id::rename, m_texts( "assets.rename" ), "F2", editable ) );
        entries.push_back( action( menu_id::remove, m_texts( "assets.remove" ), {}, m_operations.removable() ) );
        entries.push_back( ui::menu_item::divider() );
        entries.push_back( new_submenu() );
        add_import_item( entries );
        m_menu.open( std::move( entries ), position, source );
    }

    // いくつも選んでいるもの: まとめて削除だけ
    void assets_panel::open_selection_menu( glm::vec2 position, ui::input_source source )
    {
        m_menu_kind = menu_kind::selection;
        m_menu.open( { action( menu_id::remove, m_texts.format( "assets.remove_many", m_list->selection().size() ), "Del", m_operations.removable() ) }, position,
                     source );
    }

    void assets_panel::open_folder_menu( std::string_view folder, glm::vec2 position, ui::input_source source )
    {
        m_menu_kind = menu_kind::folder;
        m_menu_folder = std::string( folder );
        std::vector<ui::menu_item> entries{ new_submenu() };
        add_import_item( entries );
        if( !folder.empty() )   // ルート(assets)は変えない
        {
            const bool editable = m_operations.editable();
            entries.push_back( ui::menu_item::divider() );
            entries.push_back( action( menu_id::rename, m_texts( "assets.rename" ), "F2", editable ) );
            entries.push_back( action( menu_id::remove, m_texts( "assets.remove" ), {}, m_operations.removable() ) );
        }
        m_menu.open( std::move( entries ), position, source );
    }

    void assets_panel::open_type_menu()
    {
        m_menu_kind = menu_kind::type;
        m_menu_types = m_catalog.types();
        std::vector<ui::menu_item> entries;
        entries.push_back( ui::menu_item::check( id_of( menu_id::type_all ), std::string( m_texts( "assets.type_all" ) ), m_list->type().empty() ) );
        entries.push_back( ui::menu_item::divider() );
        for( std::size_t i = 0; i < m_menu_types.size(); ++i )
        {
            entries.push_back( ui::menu_item::check( id_of( menu_id::type_first ) + static_cast<u32>( i ), m_menu_types[ i ], m_menu_types[ i ] == m_list->type() ) );
        }
        const ui::rect r = m_doc.bounds( m_type_button );
        m_menu.open( std::move( entries ), glm::vec2( r.min.x, r.max.y ), ui::input_source::pointer );
    }

    void assets_panel::handle_menu()
    {
        const std::optional<u32> id = m_menu.selected();
        if( !id )
        {
            return;
        }
        m_active = true;
        const menu_kind kind = std::exchange( m_menu_kind, menu_kind::none );
        if( kind == menu_kind::type )
        {
            if( *id == id_of( menu_id::type_all ) )
            {
                set_type_filter( {} );
            }
            else if( *id >= id_of( menu_id::type_first ) && *id - id_of( menu_id::type_first ) < m_menu_types.size() )
            {
                set_type_filter( m_menu_types[ *id - id_of( menu_id::type_first ) ] );
            }
            return;
        }
        if( kind == menu_kind::none )
        {
            return;
        }
        if( kind == menu_kind::selection )
        {
            if( *id == id_of( menu_id::remove ) )
            {
                (void)remove_selection();
            }
            return;
        }
        // 新規作成・インポート(アセットの上ならその置き場、フォルダの上ならそのフォルダ)
        if( *id == id_of( menu_id::new_folder ) )
        {
            (void)create_folder( m_menu_folder );
            return;
        }
        if( *id >= id_of( menu_id::new_first ) && *id - id_of( menu_id::new_first ) < new_asset_kinds().size() )
        {
            create( m_menu_folder, *id - id_of( menu_id::new_first ) );
            return;
        }
        if( *id == id_of( menu_id::import ) )
        {
            if( m_choose_imports )
            {
                const std::vector<std::filesystem::path> files = m_choose_imports();   // 選び終わるまで止まる
                (void)import_files( m_menu_folder, files );
            }
            return;
        }
        if( kind == menu_kind::folder )
        {
            handle_folder_menu( *id );
        }
        else
        {
            handle_item_menu( *id );
        }
    }

    void assets_panel::handle_folder_menu( u32 id )
    {
        if( id == id_of( menu_id::rename ) )
        {
            begin_rename_folder( m_menu_folder );
        }
        else if( id == id_of( menu_id::remove ) )
        {
            (void)remove_folder( m_menu_folder );
        }
    }

    void assets_panel::handle_item_menu( u32 id )
    {
        const asset::asset_entry* entry = m_catalog.find( m_menu_source );
        if( entry == nullptr )
        {
            return;
        }
        if( id >= id_of( menu_id::usage_first ) && id - id_of( menu_id::usage_first ) < std::size( asset::texture_format::all_usages ) )
        {
            (void)m_operations.set_texture_usage( entry->source, asset::texture_format::all_usages[ id - id_of( menu_id::usage_first ) ] );
            return;
        }
        switch( static_cast<menu_id>( id ) )
        {
        case menu_id::copy_guid: copy_text( entry->id.to_string() ); break;
        case menu_id::copy_path: copy_text( source_path( *entry ) ); break;
        case menu_id::reveal:
            if( m_reveal && m_operations.editable() )
            {
                (void)m_reveal( m_operations.source_root() / utf8_to_path( entry->source ) );
            }
            break;
        case menu_id::place: m_requests.push_back( { .entry = entry, .kind = asset_request_kind::place } ); break;
        case menu_id::open: m_requests.push_back( { .entry = entry, .kind = asset_request_kind::open } ); break;
        case menu_id::rename: begin_rename( *entry ); break;
        case menu_id::remove: (void)remove( *entry ); break;   // 元に戻せるので確認しない
        default: break;
        }
    }
}
