#include "asset_operations.h"

#include "asset_import.h"
#include "asset_path.h"

#include "ne/asset/material_file.h"
#include "ne/asset/mesh_file.h"
#include "ne/asset/meta_file.h"
#include "ne/asset/texture_format.h"
#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/platform/platform.h"
#include "ne/render/gpu_mesh.h"

#include <algorithm>
#include <chrono>
#include <format>
#include <iterator>
#include <string>
#include <utility>

namespace ne::editor
{
    asset_operations::asset_operations( asset_operations_context context )
        : m_catalog( context.catalog ),
          m_texts( context.texts ),
          m_source_root( std::move( context.source_root ) ),
          m_workspace( context.workspace ),
          m_restored( std::move( context.restored ) ),
          m_cook( std::move( context.cook ) ),
          m_stylesheets( m_source_root ),
          m_history( [ this ]( asset_record& record, bool undo ) { return apply( record, undo ); },
                     [ this ]( const asset_record& record ) { discard( record ); } )
    {
        if( editable() && !context.trash_root.empty() )
        {
            open_trash( context.trash_root );
        }
    }

    asset_operations::~asset_operations()
    {
        m_history.clear();
        if( m_trash.empty() )
        {
            return;
        }
        m_lock.close();
        std::error_code ec;
        std::filesystem::remove_all( m_trash, ec );
        std::filesystem::remove( m_trash.parent_path(), ec );   // 空になれば(ほかのエディタが使っていれば残る)
    }

    // 前の起動の残り(.lock を消せた = 所有者がもういない)を消し、この起動のフォルダを作る
    void asset_operations::open_trash( const std::filesystem::path& trash_root )
    {
        std::error_code ec;
        for( const auto& item : std::filesystem::directory_iterator( trash_root, ec ) )
        {
            std::error_code locked;
            std::filesystem::remove( item.path() / ".lock", locked );
            if( !locked )
            {
                std::filesystem::remove_all( item.path(), locked );
            }
        }
        const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
        const std::filesystem::path folder = trash_root / std::format( "{:x}", static_cast<u64>( stamp ) );
        std::filesystem::create_directories( folder, ec );
        m_lock.open( folder / ".lock", std::ios::binary );
        if( m_lock )
        {
            m_trash = folder;
        }
    }

    bool asset_operations::pinned( std::string_view source ) const
    {
        return m_workspace != nullptr && m_workspace->pinned( m_source_root / utf8_to_path( source ) );
    }

    bool asset_operations::folder_pinned( std::string_view folder ) const
    {
        for( const asset::asset_entry* entry : m_catalog.entries_inside( folder ) )
        {
            if( pinned( entry->source ) )
            {
                return true;
            }
        }
        return false;
    }

    bool asset_operations::release_all( const asset_presence& presence )
    {
        std::vector<std::string> files;
        for( const std::string& path : presence.paths )
        {
            if( !presence.folder )
            {
                files.push_back( path );
                continue;
            }
            for( const asset::asset_entry* entry : m_catalog.entries_inside( path ) )
            {
                files.push_back( entry->source );
            }
        }
        for( const std::string& file : files )
        {
            if( m_workspace != nullptr && !m_workspace->release( m_source_root / utf8_to_path( file ) ) )
            {
                log_warning( "{}", m_texts.format( "assets.cannot_close", file ) );
                return false;
            }
        }
        return true;
    }

    void asset_operations::report( const ne::error& failure ) const
    {
        std::string_view key = "assets.error_unknown";
        switch( asset_file_error_of( failure ) )
        {
        case asset_file_error::no_source_root: key = "assets.error_no_source_root"; break;
        case asset_file_error::invalid_name: key = "assets.error_invalid_name"; break;
        case asset_file_error::same_place: key = "assets.error_same_place"; break;
        case asset_file_error::exists: key = "assets.error_exists"; break;
        case asset_file_error::missing: key = "assets.error_missing"; break;
        case asset_file_error::root_folder: key = "assets.error_root_folder"; break;
        case asset_file_error::unsupported: key = "assets.error_unsupported"; break;
        case asset_file_error::io: key = "assets.error_io"; break;
        case asset_file_error::unknown: break;
        }
        log_warning( "{}", m_texts.format( key, failure.message ) );
    }

    void asset_operations::report_moves( const moved_assets& moved ) const
    {
        for( const std::string& markup : moved.rewritten )
        {
            log_info( "{}", m_texts.format( "assets.log_rewritten", markup ) );
        }
        log_info( "{}", m_texts( "assets.log_names_kept" ) );
    }

    std::filesystem::path asset_operations::slot_path( u64 slot ) const
    {
        return m_trash / std::to_string( slot );
    }

    // --- ファイルと一覧を変える(履歴には残さない) ---

    bool asset_operations::relocate( const asset_relocation& change )
    {
        if( change.folder ? folder_pinned( change.from ) : pinned( change.from ) )
        {
            log_warning( "{}", m_texts.format( change.folder ? "assets.folder_in_use" : "assets.in_use", change.from ) );
            return false;
        }
        auto moved = change.folder ? relocate_asset_folder( m_source_root, change.from, change.to, &m_stylesheets )
                                   : relocate_asset_file( m_source_root, change.from, change.to, &m_stylesheets );
        if( !moved )
        {
            report( moved.error() );
            return false;
        }
        log_info( "{}", m_texts.format( change.folder ? "assets.log_folder_renamed" : "assets.log_moved", change.from, change.to ) );
        report_moves( moved.value() );
        if( change.folder )
        {
            m_catalog.move_folder( change.from, change.to, moved.value().moves );
        }
        else
        {
            m_catalog.apply( moved.value().moves );
        }
        if( m_workspace != nullptr )
        {
            m_workspace->moved( moved.value().moves );   // 開いているタブが付いていく
        }
        return true;
    }

    bool asset_operations::hide( asset_presence& presence )
    {
        if( !release_all( presence ) )
        {
            return false;
        }
        // 今の中身をコピーする(戻すときに一覧へ足す)
        presence.entries.clear();
        presence.folders.clear();
        for( const std::string& path : presence.paths )
        {
            if( presence.folder )
            {
                for( const asset::asset_entry* entry : m_catalog.entries_inside( path ) )
                {
                    presence.entries.push_back( *entry );
                }
                for( const auto& [ dir, contents ] : m_catalog.folders() )
                {
                    if( asset_path::is_inside( dir, path ) )
                    {
                        presence.folders.push_back( dir );
                    }
                }
            }
            else if( const asset::asset_entry* entry = m_catalog.find( path ) )
            {
                presence.entries.push_back( *entry );
            }
        }
        if( auto moved = move_asset_paths( m_source_root, slot_path( presence.slot ), presence.paths ); !moved )
        {
            report( moved.error() );
            return false;
        }
        for( const std::string& path : presence.paths )
        {
            if( presence.folder )
            {
                m_catalog.remove_folder( path );
            }
            else
            {
                (void)m_catalog.remove( path );
            }
        }
        return true;
    }

    bool asset_operations::show( const asset_presence& presence )
    {
        if( auto moved = move_asset_paths( slot_path( presence.slot ), m_source_root, presence.paths ); !moved )
        {
            report( moved.error() );
            return false;
        }
        for( const std::string& folder : presence.folders )
        {
            m_catalog.add_folder( folder );
        }
        for( const asset::asset_entry& entry : presence.entries )
        {
            (void)m_catalog.add( entry );
        }
        return true;
    }

    // --- 元に戻す・やり直す ---

    // 1 つの変化を進める(undo なら戻す)。できたら見せるもの
    std::optional<asset_focus> asset_operations::apply_change( asset_change& change, bool undo )
    {
        if( const asset_relocation* r = std::get_if<asset_relocation>( &change ) )
        {
            const asset_relocation step = undo ? asset_relocation{ .folder = r->folder, .from = r->to, .to = r->from } : *r;
            return relocate( step ) ? std::optional<asset_focus>( asset_focus{ .path = step.to, .folder = step.folder } ) : std::nullopt;
        }
        if( const asset_content* c = std::get_if<asset_content>( &change ) )
        {
            if( !write_file_atomically( m_source_root / utf8_to_path( c->path ), undo ? c->before : c->after ) )
            {
                report( make_error( c->path, static_cast<i32>( asset_file_error::io ) ) );
                return std::nullopt;
            }
            if( m_cook )
            {
                m_cook( c->path );
            }
            return asset_focus{ .path = c->path };
        }
        asset_presence& p = std::get<asset_presence>( change );
        if( p.paths.empty() )
        {
            return std::nullopt;
        }
        // 作ったものを戻す・削除をやり直すと退避(その置き場を見せる)、ほかは退避から戻す(戻ってきたものを選ぶ)
        const bool hiding = p.created == undo;
        if( !( hiding ? hide( p ) : show( p ) ) )
        {
            return std::nullopt;
        }
        return hiding ? asset_focus{ .path = std::string( asset_path::parent( p.paths.front() ) ), .folder = true, .select = false }
                      : asset_focus{ .path = p.paths.front(), .folder = p.folder };
    }

    // 変化の並びを進める(undo なら後ろから戻す)。途中でできなければ、進めた分を逆に戻して false
    std::optional<asset_focus> asset_operations::apply_changes( std::vector<asset_change>& changes, bool undo )
    {
        std::vector<asset_change*> order;
        for( asset_change& c : changes )
        {
            order.push_back( &c );
        }
        if( undo )
        {
            std::ranges::reverse( order );
        }
        std::optional<asset_focus> focus;
        for( std::size_t i = 0; i < order.size(); ++i )
        {
            std::optional<asset_focus> step = apply_change( *order[ i ], undo );
            if( !step )
            {
                for( std::size_t back = i; back-- > 0; )
                {
                    (void)apply_change( *order[ back ], !undo );
                }
                return std::nullopt;
            }
            if( !focus || undo )
            {
                focus = std::move( step );   // 進めるときは初めのもの、戻すときは最後(= 初めの変化)
            }
        }
        return focus;
    }

    bool asset_operations::apply( asset_record& record, bool undo )
    {
        const std::optional<asset_focus> focus = apply_changes( record.changes, undo );
        if( !focus )
        {
            log_warning( "{}", m_texts.format( undo ? "assets.undo_failed" : "assets.redo_failed", record.name ) );
            return false;
        }
        log_info( "{}", m_texts.format( undo ? "assets.log_undone" : "assets.log_redone", record.name ) );
        if( m_restored )
        {
            m_restored( *focus );
        }
        return true;
    }

    void asset_operations::discard( const asset_record& record )
    {
        for( const asset_change& c : record.changes )
        {
            if( const asset_presence* p = std::get_if<asset_presence>( &c ); p != nullptr && !m_trash.empty() )
            {
                std::error_code ec;
                std::filesystem::remove_all( slot_path( p->slot ), ec );
            }
        }
    }

    // --- 元ファイル ---

    std::optional<std::string> asset_operations::create( std::string_view folder, const new_asset_kind& kind )
    {
        auto made = create_new_asset( m_source_root, folder, kind );
        if( !made )
        {
            report( made.error() );
            return std::nullopt;
        }
        asset_presence presence{ .created = true, .slot = m_next_slot++ };
        for( asset::asset_entry& entry : made.value() )
        {
            log_info( "{}", m_texts.format( "assets.log_created", entry.source ) );
            presence.paths.push_back( entry.source );
            if( m_cook )
            {
                m_cook( entry.source );
            }
            (void)m_catalog.add( std::move( entry ) );
        }
        if( presence.paths.empty() )
        {
            return std::nullopt;
        }
        std::string first = presence.paths.front();
        if( !m_trash.empty() )   // 戻すと退避する
        {
            m_history.record( { .name = m_texts.format( "assets.undo_create", first ), .changes = { std::move( presence ) } } );
        }
        return first;
    }

    std::vector<std::string> asset_operations::import_files( std::string_view folder, std::span<const std::filesystem::path> files )
    {
        asset_presence presence{ .created = true, .slot = m_next_slot++ };
        std::vector<std::string> imported;
        std::vector<std::filesystem::path> used;   // 取り込んだ .gltf が使う外のファイル
        std::vector<std::pair<std::filesystem::path, ne::error>> failed;
        for( const std::filesystem::path& file : files )
        {
            auto out = import_asset_file( m_source_root, folder, file );
            if( !out )
            {
                failed.emplace_back( file, std::move( out ).error() );
                continue;
            }
            imported_asset& done = out.value();
            log_info( "{}", m_texts.format( "assets.log_imported", done.entry.source ) );
            for( const std::string& warning : done.warnings )
            {
                log_warning( "{}", warning );
            }
            for( const std::filesystem::path& dependency : done.dependencies )
            {
                used.push_back( dependency.lexically_normal() );
            }
            imported.push_back( done.entry.source );
            if( m_cook )
            {
                m_cook( done.entry.source );
            }
            presence.paths.insert( presence.paths.end(), done.files.begin(), done.files.end() );
            (void)m_catalog.add( std::move( done.entry ) );
            for( asset::asset_entry& entry : done.created )   // モデルと一緒に作ったテクスチャ・マテリアル
            {
                if( m_cook )
                {
                    m_cook( entry.source );
                }
                (void)m_catalog.add( std::move( entry ) );
            }
        }
        for( const auto& [ file, error ] : failed )
        {
            if( std::ranges::find( used, file.lexically_normal() ) == used.end() )
            {
                report( error );
            }
        }
        if( !imported.empty() && !m_trash.empty() )   // 戻すと退避する
        {
            const std::string name = imported.size() == 1 ? m_texts.format( "assets.undo_import", imported.front() )
                                                          : m_texts.format( "assets.undo_import_many", imported.size() );
            m_history.record( { .name = name, .changes = { std::move( presence ) } } );
        }
        return imported;
    }

    bool asset_operations::write_file( std::string_view source, std::string_view contents, std::string_view undo_name )
    {
        if( !editable() || source.empty() )
        {
            report( make_error( std::string( source ), static_cast<i32>( asset_file_error::io ) ) );
            return false;
        }
        const std::filesystem::path path = m_source_root / utf8_to_path( source );
        std::error_code ec;
        const bool existed = std::filesystem::exists( path, ec );
        const std::string before = existed ? read_text_file( path ).value_or( std::string() ) : std::string();
        if( !write_file_atomically( path, contents ) )
        {
            report( make_error( std::string( source ), static_cast<i32>( asset_file_error::io ) ) );
            return false;
        }
        if( existed )
        {
            log_info( "{}", m_texts.format( "assets.log_overwritten", source ) );
            if( before != contents )
            {
                m_history.record( { .name = undo_name.empty() ? m_texts.format( "assets.undo_overwrite", source ) : std::string( undo_name ),
                                    .changes = { asset_content{ .path = std::string( source ), .before = std::move( before ), .after = std::string( contents ) } } } );
            }
        }
        else
        {
            auto entry = write_new_meta( path, source );
            if( !entry )
            {
                report( entry.error() );
                return false;
            }
            log_info( "{}", m_texts.format( "assets.log_created", source ) );
            (void)m_catalog.add( std::move( entry ).value() );
            if( !m_trash.empty() )   // 戻すと退避する
            {
                m_history.record( { .name = undo_name.empty() ? m_texts.format( "assets.undo_create", source ) : std::string( undo_name ),
                                    .changes = { asset_presence{ .created = true, .paths = { std::string( source ) }, .slot = m_next_slot++ } } } );
            }
        }
        if( m_cook )
        {
            m_cook( source );
        }
        return true;
    }

    std::optional<asset::texture_format::usage> asset_operations::texture_usage( std::string_view source ) const
    {
        if( !editable() )
        {
            return std::nullopt;
        }
        const auto meta = asset::meta_file::load( asset::meta_path_for( m_source_root / utf8_to_path( source ) ) );
        if( !meta )
        {
            return std::nullopt;
        }
        return asset::texture_format::parse_usage( meta->get( "usage", asset::texture_format::usage_name( asset::texture_format::default_usage ) ) );
    }

    bool asset_operations::set_texture_usage( std::string_view source, asset::texture_format::usage usage )
    {
        const asset::asset_entry* entry = m_catalog.find( source );
        if( !editable() || entry == nullptr || entry->type != "texture" )
        {
            return false;
        }
        const std::filesystem::path meta_path = asset::meta_path_for( m_source_root / utf8_to_path( source ) );
        auto meta = asset::meta_file::load( meta_path );
        if( !meta )
        {
            report( make_error( std::string( source ), static_cast<i32>( asset_file_error::io ) ) );
            return false;
        }
        const std::string_view name = asset::texture_format::usage_name( usage );
        meta->set( "usage", name );
        if( !write_file_atomically( meta_path, meta->serialize() ) )
        {
            report( make_error( std::string( source ), static_cast<i32>( asset_file_error::io ) ) );
            return false;
        }
        log_info( "{}", m_texts.format( "assets.log_usage", source, name ) );
        if( m_cook )
        {
            m_cook( source );
        }
        return true;
    }

    std::optional<std::string> asset_operations::rename( std::string_view source, std::string_view new_name )
    {
        if( !asset_path::valid_name( new_name ) )
        {
            report( make_error( std::string( new_name ), static_cast<i32>( asset_file_error::invalid_name ) ) );
            return std::nullopt;
        }
        std::filesystem::path name = utf8_to_path( new_name );
        if( !name.has_extension() )
        {
            name += utf8_to_path( source ).extension();   // 拡張子が無ければ元のもの
        }
        asset_relocation change{ .from = std::string( source ), .to = asset_path::join( asset_path::parent( source ), path_to_generic_utf8( name ) ) };
        if( !relocate( change ) )
        {
            return std::nullopt;
        }
        std::string to = change.to;
        m_history.record( { .name = m_texts.format( "assets.undo_rename", change.from, change.to ), .changes = { std::move( change ) } } );
        return to;
    }

    std::optional<std::string> asset_operations::move( std::string_view source, std::string_view folder )
    {
        const std::optional<std::vector<asset_relocation>> moved = move_many( { asset_item{ .path = std::string( source ) } }, folder );
        return moved ? std::optional<std::string>( moved->front().to ) : std::nullopt;
    }

    // まとめて動かす(1 つの操作。元ファイルもフォルダも)。飛ばすもの: 同じフォルダにあるもの、選んだフォルダの中のもの(フォルダごと動く)、
    // 行き先のフォルダ自身とその先祖(自分の中へは動かせない)。途中でできなければ、動かした分を戻す
    std::optional<std::vector<asset_relocation>> asset_operations::move_many( const std::vector<asset_item>& items, std::string_view folder )
    {
        std::vector<asset_change> changes;
        std::vector<asset_relocation> out;
        for( const asset_item& item : items )
        {
            const bool inside = std::ranges::any_of( items, [ & ]( const asset_item& other ) {
                return other.folder && other.path != item.path && asset_path::is_inside( item.path, other.path );
            } );
            if( inside || asset_path::parent( item.path ) == folder || ( item.folder && ( item.path.empty() || asset_path::is_inside( folder, item.path ) ) ) )
            {
                continue;
            }
            asset_relocation change{ .folder = item.folder, .from = item.path, .to = asset_path::join( folder, asset_path::name( item.path ) ) };
            if( !relocate( change ) )
            {
                (void)apply_changes( changes, true );
                return std::nullopt;
            }
            out.push_back( change );
            changes.push_back( std::move( change ) );
        }
        if( changes.empty() )
        {
            return std::nullopt;   // 何も動かさなかった
        }
        const asset_relocation& first = out.front();
        std::string name = out.size() == 1 ? m_texts.format( "assets.undo_move", first.from, first.to )
                                           : m_texts.format( "assets.undo_move_many", out.size(), folder.empty() ? m_texts( "assets.root" ) : folder );
        m_history.record( { .name = std::move( name ), .changes = std::move( changes ) } );
        return out;
    }

    bool asset_operations::remove( std::string_view source )
    {
        return remove_many( { asset_item{ .path = std::string( source ) } } );
    }

    // まとめて削除(1 つの操作)。選んだフォルダの中のものは、フォルダごと消えるので飛ばす
    bool asset_operations::remove_many( const std::vector<asset_item>& items )
    {
        if( !removable() )
        {
            log_warning( "{}", m_texts.format( "assets.cannot_remove", items.empty() ? std::string() : items.front().path ) );
            return false;
        }
        asset_presence files{ .slot = m_next_slot++ };
        asset_presence folders{ .folder = true, .slot = m_next_slot++ };
        for( const asset_item& item : items )
        {
            if( item.folder && item.path.empty() )
            {
                report( make_error( std::string(), static_cast<i32>( asset_file_error::root_folder ) ) );
                return false;
            }
            const bool inside = std::ranges::any_of( items, [ & ]( const asset_item& other ) {
                return other.folder && other.path != item.path && asset_path::is_inside( item.path, other.path );
            } );
            if( !inside )
            {
                ( item.folder ? folders : files ).paths.push_back( item.path );
            }
        }
        const std::size_t count = files.paths.size() + folders.paths.size();
        std::vector<asset_change> changes;
        for( asset_presence* p : { &files, &folders } )
        {
            if( p->paths.empty() )
            {
                continue;
            }
            if( !hide( *p ) )
            {
                (void)apply_changes( changes, true );   // 退避した分を戻す
                return false;
            }
            for( const std::string& path : p->paths )
            {
                log_info( "{}", m_texts.format( p->folder ? "assets.log_folder_removed" : "assets.log_removed", path ) );
            }
            changes.push_back( std::move( *p ) );
        }
        if( changes.empty() )
        {
            return false;
        }
        std::string name;
        if( count != 1 )
        {
            name = m_texts.format( "assets.undo_remove_many", count );
        }
        else
        {
            const asset_presence& only = std::get<asset_presence>( changes.front() );
            name = m_texts.format( only.folder ? "assets.undo_remove_folder" : "assets.undo_remove", only.paths.front() );
        }
        m_history.record( { .name = std::move( name ), .changes = std::move( changes ) } );
        return true;
    }

    // --- フォルダ ---

    std::optional<std::string> asset_operations::create_folder( std::string_view parent )
    {
        auto made = create_asset_folder( m_source_root, parent );
        if( !made )
        {
            report( made.error() );
            return std::nullopt;
        }
        std::string folder = std::move( made ).value();
        log_info( "{}", m_texts.format( "assets.log_folder_created", folder ) );
        m_catalog.add_folder( folder );
        if( !m_trash.empty() )
        {
            m_history.record( { .name = m_texts.format( "assets.undo_create_folder", folder ),
                                .changes = { asset_presence{ .folder = true, .created = true, .paths = { folder }, .slot = m_next_slot++ } } } );
        }
        return folder;
    }

    std::optional<std::string> asset_operations::rename_folder( std::string_view folder, std::string_view new_name )
    {
        if( folder.empty() )
        {
            report( make_error( std::string(), static_cast<i32>( asset_file_error::root_folder ) ) );
            return std::nullopt;
        }
        if( !asset_path::valid_name( new_name ) )
        {
            report( make_error( std::string( new_name ), static_cast<i32>( asset_file_error::invalid_name ) ) );
            return std::nullopt;
        }
        asset_relocation change{ .folder = true, .from = std::string( folder ), .to = asset_path::join( asset_path::parent( folder ), new_name ) };
        if( !relocate( change ) )
        {
            return std::nullopt;
        }
        std::string to = change.to;
        m_history.record( { .name = m_texts.format( "assets.undo_rename_folder", change.from, change.to ), .changes = { std::move( change ) } } );
        return to;
    }

    bool asset_operations::remove_folder( std::string_view folder )
    {
        return remove_many( { asset_item{ .path = std::string( folder ), .folder = true } } );
    }
}
