#include "ne/app/foliage_module.h"

#include "ne/app/frame_pipeline.h"
#include "ne/app/runtime.h"
#include "ne/render/render_feature.h"
#include "ne/terrain/foliage.h"

#include <array>
#include <atomic>
#include <mutex>
#include <vector>

namespace ne::app
{
    namespace
    {
        result<std::unique_ptr<runtime_module>> create_foliage_module( runtime& rt )
        {
            return std::unique_ptr<runtime_module>( std::make_unique<foliage_module>( rt ) );
        }

        // ゲームスレッドから描画スレッドへ渡す変更(届くまでためる)
        struct foliage_change
        {
            bool reset = false;                                   // 全部を入れ替える(instances が空なら消す)
            std::vector<terrain::foliage_instance> instances;     // reset のとき
            std::vector<u32> chunk_starts;                        // reset のとき(塊ごとの先頭)
            std::vector<terrain::foliage_patch> patches;          // reset でないとき
        };
    }

    const module_type foliage_module::type{ "ne.foliage", &create_foliage_module };

    struct foliage_module::impl
    {
        explicit impl( runtime& runtime_ref ) : rt( runtime_ref ), gpu( runtime_ref.device() ) {}

        runtime& rt;

        // ゲームスレッド
        terrain::foliage_set set;
        terrain::foliage_look look;
        std::array<terrain::foliage_look, frame_packet_count> packets;

        // ゲームスレッド → 描画スレッド
        std::mutex mutex;
        std::vector<foliage_change> changes;
        std::shared_ptr<const std::vector<terrain::foliage_kind>> new_kinds;   // 次に入れる種類(無ければ前のまま)
        std::atomic<u64> revision = 0;

        // 描画スレッド
        terrain::gpu_foliage gpu;
        std::vector<terrain::foliage_kind> kinds;
        std::vector<u8> kinds_resolved;   // 種類ごと: メッシュの既定のマテリアルを読み始めた
        u64 kinds_revision = 0;           // 種類か読み込みの具合が変わるたびに進む(terrain::foliage_view::kinds_revision)
        u64 materials_revision = 0;       // kinds_revision を進めたときの material_assets::revision()
        std::atomic<u32> loading = 0;

        void push( foliage_change change )
        {
            {
                std::lock_guard lock( mutex );
                if( change.reset )
                {
                    changes.clear();
                }
                changes.push_back( std::move( change ) );
            }
            revision.fetch_add( 1, std::memory_order_relaxed );
        }

        void collect()
        {
            terrain::foliage_changes taken = set.take_changes();
            if( taken.reset )
            {
                push( { .reset = true, .instances = std::vector<terrain::foliage_instance>( set.instances().begin(), set.instances().end() ),
                        .chunk_starts = std::vector<u32>( set.chunk_starts().begin(), set.chunk_starts().end() ), .patches = {} } );
                return;
            }
            if( taken.chunks.empty() )
            {
                return;
            }
            foliage_change change;
            change.patches.reserve( taken.chunks.size() );
            for( const u32 chunk : taken.chunks )
            {
                terrain::foliage_patch patch{ .first = set.chunk_first( chunk ), .instances = {} };
                const std::span<const terrain::foliage_instance> trees = set.chunk( chunk );
                patch.instances.reserve( trees.size() );
                for( const terrain::foliage_instance& t : trees )
                {
                    patch.instances.push_back( terrain::pack_foliage( t ) );
                }
                change.patches.push_back( std::move( patch ) );
            }
            push( std::move( change ) );
        }

        // 描画スレッド: 変更と種類を入れ、読み終わったメッシュの既定のマテリアルを読む
        void apply()
        {
            std::vector<foliage_change> taken;
            std::shared_ptr<const std::vector<terrain::foliage_kind>> taken_kinds;
            {
                std::lock_guard lock( mutex );
                taken.swap( changes );
                taken_kinds.swap( new_kinds );
            }
            for( foliage_change& change : taken )
            {
                if( change.reset )
                {
                    gpu.reset( change.instances, change.chunk_starts );
                }
                else
                {
                    for( terrain::foliage_patch& patch : change.patches )
                    {
                        gpu.update( std::move( patch ) );
                    }
                }
            }
            if( taken_kinds )
            {
                kinds = *taken_kinds;
                kinds_resolved.assign( kinds.size(), 0 );
                ++kinds_revision;
            }
            u32 waiting = 0;
            for( std::size_t i = 0; i < kinds.size(); ++i )
            {
                // LOD のメッシュが全部読み終わったら、マテリアルの無い LOD はメッシュの既定のマテリアルを読み始める
                terrain::foliage_kind& k = kinds[ i ];
                bool meshes_ready = true;
                for( const terrain::foliage_lod& lod : k.lods )
                {
                    if( lod.mesh.get() == nullptr )
                    {
                        meshes_ready = false;
                        waiting += lod.mesh && !lod.mesh.failed() ? 1u : 0u;
                    }
                }
                if( !meshes_ready )
                {
                    continue;
                }
                if( !kinds_resolved[ i ] )
                {
                    kinds_resolved[ i ] = 1;
                    for( terrain::foliage_lod& lod : k.lods )
                    {
                        if( lod.materials.empty() )
                        {
                            for( const guid& id : lod.mesh.get()->default_materials )
                            {
                                lod.materials.push_back( id.valid() ? rt.materials().load( id ) : render::material_asset{} );
                            }
                        }
                    }
                    ++kinds_revision;
                    revision.fetch_add( 1, std::memory_order_relaxed );
                }
                for( const terrain::foliage_lod& lod : k.lods )
                {
                    for( const render::material_asset& m : lod.materials )
                    {
                        if( m && !m.ready() && !m.failed() )
                        {
                            ++waiting;
                        }
                    }
                }
            }
            if( const u64 now = rt.materials().revision(); now != materials_revision )
            {
                materials_revision = now;
                ++kinds_revision;   // マテリアルの値を入れ替えた(種類の表に写してある)
            }
            if( waiting != loading.exchange( waiting, std::memory_order_relaxed ) )
            {
                ++kinds_revision;
                revision.fetch_add( 1, std::memory_order_relaxed );   // 読み終わった種類を描く
            }
        }
    };
    foliage_module::foliage_module( runtime& rt ) : m_impl( std::make_unique<impl>( rt ) ) {}

    foliage_module::~foliage_module() = default;

    terrain::foliage_set& foliage_module::set() noexcept { return m_impl->set; }
    terrain::foliage_look& foliage_module::look() noexcept { return m_impl->look; }

    void foliage_module::set_kinds( std::vector<terrain::foliage_kind> kinds )
    {
        {
            std::lock_guard lock( m_impl->mutex );
            m_impl->new_kinds = std::make_shared<const std::vector<terrain::foliage_kind>>( std::move( kinds ) );
        }
        m_impl->revision.fetch_add( 1, std::memory_order_relaxed );
    }

    void foliage_module::extract( const module_extract_context& context )
    {
        m_impl->collect();
        m_impl->packets[ context.packet_index ] = m_impl->look;
    }

    void foliage_module::prepare_view( u32 packet_index, render::render_view& view )
    {
        m_impl->apply();
        if( m_impl->gpu.empty() || m_impl->kinds.empty() )
        {
            return;
        }
        view.parameters.set( terrain::foliage_view{ .foliage = &m_impl->gpu, .kinds = m_impl->kinds, .kinds_revision = m_impl->kinds_revision, .look = m_impl->packets[ packet_index ] } );
    }

    u32 foliage_module::loading_count() const { return m_impl->loading.load( std::memory_order_relaxed ); }

    u64 foliage_module::asset_revision() const { return m_impl->revision.load( std::memory_order_relaxed ); }

    void foliage_module::clear_scene()
    {
        if( !m_impl->set.empty() )
        {
            m_impl->set.clear();
        }
        m_impl->collect();
    }

    void foliage_module::release_scene()
    {
        m_impl->set.clear();
        (void)m_impl->set.take_changes();
        std::lock_guard lock( m_impl->mutex );
        m_impl->changes.clear();
        m_impl->new_kinds.reset();
        // 種類のメッシュとマテリアルは、アセットの置き場より先に手放す(描画スレッドは止まっている)
        m_impl->kinds.clear();
        m_impl->gpu.clear();
    }
}
