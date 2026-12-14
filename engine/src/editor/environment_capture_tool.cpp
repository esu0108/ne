#include "environment_capture_tool.h"

#include "ne/asset/radiance_hdr.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/render/environment.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include "asset_files.h"
#include "asset_path.h"
#include "editor_pipeline.h"

#include <algorithm>
#include <format>
#include <numbers>
#include <set>

namespace ne::editor
{
    namespace
    {
        constexpr u32 min_face_size = 16;
        constexpr u32 max_face_size = 2048;

        // ファイルの名前に使えない文字を _ に(空なら capture)
        std::string file_name_part( std::string_view name )
        {
            std::string out;
            for( const char c : name )
            {
                const bool invalid = static_cast<unsigned char>( c ) < 0x20 || std::string_view( "<>:\"/\\|?*" ).find( c ) != std::string_view::npos;
                out.push_back( invalid ? '_' : c );
            }
            while( !out.empty() && ( out.back() == ' ' || out.back() == '.' ) )
            {
                out.pop_back();
            }
            return out.empty() ? std::string( "capture" ) : out;
        }
    }

    std::vector<std::byte> environment_capture_tool::encode( std::span<const render::environment_capture_face, render::cube_face_count> faces,
                                                             u32 width, u32 height )
    {
        const render::environment_panorama panorama = render::cube_to_panorama( faces, width, height );
        return asset::write_radiance_hdr( panorama.width, panorama.height, panorama.radiance );
    }

    void environment_capture_tool::encode_task::execute( job::range, u32 ) { bytes = encode( faces, width, height ); }

    environment_capture_tool::environment_capture_tool( environment_capture_tool_desc desc )
        : m_desc( std::move( desc ) ), m_target( m_desc.device, "environment_capture" )
    {
    }

    environment_capture_tool::~environment_capture_tool() { cancel(); }

    bool environment_capture_tool::available() const { return m_desc.components.find( "environment_capture" ) != nullptr; }

    result<u32> environment_capture_tool::start( const std::filesystem::path& scene_file )
    {
        if( !available() )
        {
            return make_error( "ゲームが app::environment_module を使っていません(runtime_desc::modules に足すと環境マップを作れます)" );
        }
        const std::string scene_source = asset_path::of_file( m_desc.source_root, scene_file );
        if( scene_source.empty() )
        {
            return make_error( "シーンを元のアセットのフォルダに保存してから作ってください" );
        }
        const entt::registry& registry = m_desc.registry;
        const auto view = registry.view<const scene::environment_capture>();

        // 書くファイル: 決まっているものはそのまま、空なら <シーン>_<名前>.hdr(ほかの撮る所・すでにあるファイルと重ねない)
        std::set<std::string> used;
        for( const entt::entity e : view )
        {
            used.insert( view.get<const scene::environment_capture>( e ).file );
        }
        const std::string scene_stem = path_to_utf8( scene_file.stem() );
        const auto new_source = [ & ]( std::string_view name ) {
            const std::string base = std::format( "{}_{}", scene_stem, file_name_part( name ) );
            for( int i = 1;; ++i )
            {
                const std::filesystem::path file = scene_file.parent_path() / utf8_to_path( i == 1 ? base + ".hdr" : std::format( "{}_{}.hdr", base, i ) );
                std::string source = asset_path::of_file( m_desc.source_root, file );
                std::error_code ec;
                if( !used.contains( source ) && !std::filesystem::exists( file, ec ) )
                {
                    used.insert( source );
                    return source;
                }
            }
        };

        std::deque<shot> shots;
        for( const entt::entity e : view )
        {
            const scene::environment_capture& settings = view.get<const scene::environment_capture>( e );
            const scene::entity_name* name = registry.try_get<scene::entity_name>( e );
            shot& s = shots.emplace_back();
            s.entity = e;
            s.position = glm::vec3( scene::world_matrix( registry, e )[ 3 ] );
            s.face_size = std::clamp( settings.face_size, min_face_size, max_face_size );
            s.near_plane = std::max( settings.near_plane, 1e-3f );
            s.source = settings.file.empty() ? new_source( name ? name->value : std::string() ) : settings.file;
        }
        if( shots.empty() )
        {
            return make_error( "environment_capture を持つエンティティがありません" );
        }
        cancel();
        for( shot& s : shots )
        {
            s.request = m_next++;
        }
        m_shots = std::move( shots );
        m_silent = 0;
        return static_cast<u32>( m_shots.size() );
    }

    void environment_capture_tool::cancel()
    {
        if( m_encoding )
        {
            m_desc.jobs->wait( m_task );   // ジョブで作っているときだけ立つ
            m_encoding = false;
        }
        m_shots.clear();
    }

    void environment_capture_tool::fail( std::string_view message )
    {
        log_error( "環境マップを作れません: {}", message );
        cancel();
    }

    void environment_capture_tool::update( app::frame_context& frame )
    {
        if( m_encoding )
        {
            if( !m_task.done() )
            {
                return;
            }
            m_encoding = false;
            finish( m_task.bytes );
        }
        if( !capturing() )
        {
            m_target.resize( glm::uvec2( 0 ), frame );   // 描く先を返す(描き終えてから)
            return;
        }
        shot& s = m_shots.front();
        m_target.resize( glm::uvec2( s.face_size ), frame );
        if( !m_target.valid() )
        {
            fail( "描く先を作れません" );
            return;
        }
        receive( frame.rendered );
        if( s.received == render::cube_face_count )
        {
            start_encoding( s );
            return;
        }
        if( !s.submitted )
        {
            submit( frame.packet, s );
            s.submitted = true;
            return;
        }
        if( ++m_silent > m_desc.max_silent_frames )
        {
            fail( "結果が届きません" );
        }
    }

    void environment_capture_tool::submit( app::frame_packet& packet, const shot& s ) const
    {
        const scene::camera lens{ .vertical_fov = std::numbers::pi_v<float> * 0.5f, .near_plane = s.near_plane };
        for( u32 face = 0; face < render::cube_face_count; ++face )
        {
            render::view_parameters parameters;
            parameters.set( render::environment_capture_request{ .request = s.request, .face = face } );
            parameters.set( render::still_view{} );
            packet.offscreen_views.push_back( app::offscreen_view{ .pipeline = view_pipelines::scene,
                                                                   .target = m_target.target(),
                                                                   .view_key = view_key( face ),
                                                                   .view = render::cube_face_view( face, s.position ),
                                                                   .lens = lens,
                                                                   .parameters = std::move( parameters ),
                                                                   .changed = true } );
        }
    }

    void environment_capture_tool::receive( std::span<const app::render_result> rendered )
    {
        shot& s = m_shots.front();
        for( const app::render_result& r : rendered )
        {
            const render::environment_capture_results* results = r.frame_outputs.find<render::environment_capture_results>();
            if( results == nullptr )
            {
                continue;
            }
            for( const render::environment_capture_face& face : results->faces )
            {
                if( face.request != s.request || face.face >= render::cube_face_count || face.width == 0 || s.faces[ face.face ].width != 0 )
                {
                    continue;
                }
                s.faces[ face.face ] = face;   // 描いた大きさのまま(面の大きさと違ってもパノラマにするときに読み替える)
                ++s.received;
                m_silent = 0;
            }
        }
    }

    void environment_capture_tool::start_encoding( shot& s )
    {
        if( m_desc.jobs == nullptr )
        {
            finish( encode( s.faces, s.face_size * 4, s.face_size * 2 ) );
            return;
        }
        m_task.faces = std::move( s.faces );
        m_task.width = s.face_size * 4;
        m_task.height = s.face_size * 2;
        m_task.bytes.clear();
        m_desc.jobs->submit( m_task );
        m_encoding = true;
    }

    void environment_capture_tool::finish( std::span<const std::byte> bytes )
    {
        const shot finished = std::move( m_shots.front() );
        m_shots.pop_front();
        m_silent = 0;
        if( auto saved = save( finished, bytes ); !saved )
        {
            fail( saved.error().message );
        }
    }

    result<void> environment_capture_tool::save( const shot& s, std::span<const std::byte> bytes )
    {
        auto written = write_baked_source( m_desc.source_root / utf8_to_path( s.source ), s.source, bytes );
        if( !written )
        {
            return written.error();
        }
        entt::registry& registry = m_desc.registry;
        if( registry.valid( s.entity ) && registry.all_of<scene::environment_capture>( s.entity ) &&
            registry.get<scene::environment_capture>( s.entity ).file != s.source )
        {
            registry.patch<scene::environment_capture>( s.entity, [ & ]( scene::environment_capture& c ) { c.file = s.source; } );
        }
        std::erase_if( m_pending, [ & ]( const pending& p ) { return p.id == written.value(); } );
        m_pending.push_back( { written.value(), s.entity } );
        log_info( "環境マップを作りました: {}", s.source );
        if( !m_desc.cook || !m_desc.cook( s.source ) )
        {
            // エディタでは変換できない(GPU でベイクする): 待たずに今入れる(次のビルドで変換されると読める)
            const asset::asset_entry entry{ .id = written.value(), .source = s.source };
            assets_cooked( std::span( &entry, 1 ) );
        }
        return {};
    }

    void environment_capture_tool::assets_cooked( std::span<const asset::asset_entry> cooked )
    {
        if( m_pending.empty() )
        {
            return;
        }
        const reflect::type_info* type = m_desc.components.types().find<asset::asset<render::gpu_environment>>();
        for( const asset::asset_entry& entry : cooked )
        {
            const auto it = std::ranges::find( m_pending, entry.id, &pending::id );
            if( it == m_pending.end() )
            {
                continue;
            }
            const entt::entity e = it->entity;
            m_pending.erase( it );
            entt::registry& registry = m_desc.registry;
            if( type == nullptr || type->asset_load == nullptr || !registry.valid( e ) )
            {
                continue;
            }
            if( registry.all_of<scene::environment_capture>( e ) )
            {
                registry.patch<scene::environment_capture>( e, [ & ]( scene::environment_capture& c ) { type->asset_load( &c.environment, entry.id ); } );
            }
            if( registry.all_of<scene::environment_light>( e ) )
            {
                registry.patch<scene::environment_light>( e, [ & ]( scene::environment_light& l ) { type->asset_load( &l.environment, entry.id ); } );
            }
        }
    }
}
