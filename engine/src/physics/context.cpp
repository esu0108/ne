#include "context_impl.h"

#include "ne/asset/mesh_file.h"
#include "ne/core/log.h"

#include <Jolt/Core/Factory.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <thread>

namespace ne::physics
{
    namespace
    {
        std::atomic<bool> g_alive = false;   // context は同時に1つだけ(Jolt の初期化は全体で1回)

        void trace( const char* format, ... )
        {
            char buffer[ 1024 ];
            va_list args;
            va_start( args, format );
            std::vsnprintf( buffer, sizeof( buffer ), format, args );
            va_end( args );
            log_info( "[Jolt] {}", buffer );
        }

#if defined( JPH_ENABLE_ASSERTS )
        bool assert_failed( const char* expression, const char* message, const char* file, JPH::uint line )
        {
            // ジョブの空きが無い: Jolt は少し待って取り直す(ワーカーが、待ち行列に残った実行済みのジョブを片付けると空く)。
            // 遅い Debug ビルドでワーカーが遅れると起きるので、止めずに続ける
            if( message != nullptr && std::strcmp( message, "No jobs available!" ) == 0 )
            {
                static std::atomic<bool> warned = false;
                if( !warned.exchange( true ) )
                {
                    log_warning( "[Jolt] ジョブの空きが足りません。ワーカーが空けるのを待ちます(以後は出しません)" );
                }
                return false;
            }
            log_error( "[Jolt] assert: {} {} ({}:{})", expression, message != nullptr ? message : "", file, line );
            return true;   // デバッガーで止める
        }
#endif
    }

    // .nmesh から Jolt の MeshShape を作る(ワーカーで動く)
    result<collision_mesh> collision_mesh::load( std::vector<std::byte> bytes, const guid& )
    {
        auto file = asset::mesh_file_view::open( bytes );
        if( !file )
        {
            return make_error( file.error().message );
        }
        const auto positions = file->positions();
        const auto indices = file->indices();

        JPH::VertexList vertices;
        vertices.reserve( positions.size() );
        for( const auto& p : positions )
        {
            vertices.push_back( JPH::Float3( p[ 0 ], p[ 1 ], p[ 2 ] ) );
        }
        JPH::IndexedTriangleList triangles;
        triangles.reserve( indices.size() / 3 );
        for( std::size_t i = 0; i + 2 < indices.size(); i += 3 )
        {
            triangles.push_back( JPH::IndexedTriangle( indices[ i ], indices[ i + 1 ], indices[ i + 2 ] ) );
        }

        JPH::MeshShapeSettings settings( std::move( vertices ), std::move( triangles ) );
        const JPH::ShapeSettings::ShapeResult shape_result = settings.Create();
        if( shape_result.HasError() )
        {
            return make_error( std::string( "メッシュコライダーを作れません: " ) + shape_result.GetError().c_str() );
        }
        return collision_mesh{ .shape = JPH::RefConst<JPH::Shape>( shape_result.Get() ) };
    }

    context::impl::~impl()
    {
        meshes.clear();        // 参照を手放してから
        mesh_assets.reset();   // 読み込み中のジョブを待ち、形を手放す
        jobs.reset();
    }

    mesh_lookup context::impl::find_mesh( const guid& id )
    {
        std::lock_guard lock( mesh_mutex );
        if( !mesh_assets )
        {
            if( meshes.emplace( id, asset::asset<collision_mesh>() ).second )
            {
                log_warning( "物理: メッシュコライダー {} を読めません(context_desc の assets と jobs が要る)", id.to_string() );
            }
            return { mesh_status::failed, {} };
        }
        auto it = meshes.find( id );
        if( it == meshes.end() )
        {
            it = meshes.emplace( id, mesh_assets->load( id ) ).first;
        }
        mesh_assets->update();   // 読み終わったものを受け取る
        if( const collision_mesh* mesh = it->second.get() )
        {
            return { mesh_status::ready, mesh->shape };
        }
        return { it->second.state() == asset::asset_state::loading ? mesh_status::loading : mesh_status::failed, {} };
    }

    // ---------------------------------------------------------------------------

    context::context() : m_impl( std::make_unique<impl>() ) {}

    context::~context()
    {
        m_impl.reset();   // スレッドを止めてから後片付けする
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
        g_alive = false;
    }

    result<std::unique_ptr<context>> context::create( const context_desc& desc )
    {
        if( g_alive.exchange( true ) )
        {
            return make_error( "physics::context は同時に1つだけ作れます" );
        }

        JPH::RegisterDefaultAllocator();
        JPH::Trace = &trace;
        JPH_IF_ENABLE_ASSERTS( JPH::AssertFailed = &assert_failed; )
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();

        u32 threads = desc.worker_threads;
        if( threads == 0 )
        {
            const u32 hardware = std::thread::hardware_concurrency();
            threads = hardware > 2 ? hardware - 2 : 1;
        }

        std::unique_ptr<context> created( new context() );
        created->m_impl->worker_threads = threads;
        if( desc.assets != nullptr && desc.jobs != nullptr )
        {
            created->m_impl->mesh_assets = std::make_unique<asset::file_assets<collision_mesh>>( *desc.assets, *desc.jobs );
        }
        // ジョブの数の上限は Jolt の推奨の 4 倍(1 つ 100 バイトほど)。実行済みのジョブは、ワーカーが待ち行列から
        // 取り出すまで空かないので、ワーカーが遅れたときの余裕にする
        created->m_impl->jobs =
            std::make_unique<JPH::JobSystemThreadPool>( 4 * JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, static_cast<int>( threads ) );
        log_info( "物理: Jolt Physics、計算のスレッド {}", threads );
        return created;
    }

    u32 context::worker_threads() const
    {
        return m_impl->worker_threads;
    }
}
