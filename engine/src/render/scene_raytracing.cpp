// シーンの加速構造: 入れるインスタンスの一覧を替わったときだけ集め直し(refresh)、BLAS を少しずつ作り(blas のパス)、
// TLAS を作り直す(instances と tlas のパス)。説明は ne/render/scene_raytracing.h
//
// 作る入力(インスタンスの並び)と作業用のバッファはグラフの一時リソースにせず、ここで持つ(大きくなったら作り直す)。
// 一時リソースはエイリアシングで同じメモリに重なり、D3D12 のデバッグレイヤーが加速構造の作成の入力を見分けられない(#926)

#include "ne/render/scene_raytracing.h"

#include "ne/core/log.h"
#include "ne/render/gpu_scene.h"

#include <algorithm>
#include <bit>
#include <optional>
#include <cstring>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ne::render
{
    namespace
    {
        constexpr rhi::acceleration_structure_flags build_flags = rhi::acceleration_structure_flags::prefer_fast_trace;
        constexpr u32 min_tlas_capacity = 64;

        constexpr u64 align_up( u64 value ) noexcept
        {
            return ( value + rhi::acceleration_structure_alignment - 1 ) / rhi::acceleration_structure_alignment *
                   rhi::acceleration_structure_alignment;
        }

        // 変形しない、形のあるメッシュだけ
        bool traceable( const gpu_mesh& mesh ) noexcept
        {
            return !mesh.skin && !mesh.morph_deltas && mesh.vertex_count > 0 && mesh.index_count > 0 && !mesh.submeshes.empty();
        }

        bool is_static( const gpu_scene::instance& instance ) noexcept
        {
            return ( instance.flags & shader::instance_flag_static ) != 0;
        }

        // TLAS に入れるインスタンスの入れ方。替われば集め直す(動いただけ・変形しただけなら同じ)
        struct traced_kind
        {
            u32 mesh = 0;            // gpu_scene::meshes() の番号
            bool dynamic = false;    // 静的でないか、変形する(マスク raytracing_mask_dynamic)
            bool deformed = false;   // 変形済みの頂点から、インスタンスごとの BLAS を作る

            bool operator==( const traced_kind& ) const = default;
        };

        // TLAS に入れるか(メッシュが読み終わっていて形がある。変形する物は deformed_objects、変形しない物は静的か dynamic_objects)
        std::optional<traced_kind> traced( const gpu_scene& gpu, u32 index, bool dynamic_objects, bool deformed_objects ) noexcept
        {
            const gpu_scene::instance& instance = gpu.instances()[ index ];
            if( instance.mesh_index >= gpu.meshes().size() )
            {
                return std::nullopt;
            }
            const gpu_scene::mesh_record& record = gpu.meshes()[ instance.mesh_index ];
            const gpu_mesh* mesh = record.mesh.get();
            if( !record.ready || !mesh || mesh->vertex_count == 0 || mesh->index_count == 0 || mesh->submeshes.empty() )
            {
                return std::nullopt;
            }
            const std::vector<shader::instance_deform>& deforms = gpu.instance_deforms();
            if( index < deforms.size() && deforms[ index ].base != shader::invalid_index )
            {
                return deformed_objects ? std::optional( traced_kind{ instance.mesh_index, true, true } ) : std::nullopt;
            }
            // 変形するメッシュがまだ変形していない(元のトランスフォーム)ときは入れない
            if( !traceable( *mesh ) || ( !dynamic_objects && !is_static( instance ) ) )
            {
                return std::nullopt;
            }
            return traced_kind{ instance.mesh_index, !is_static( instance ), false };
        }

        u32 triangles_of( const gpu_mesh& mesh ) noexcept
        {
            u32 triangles = 0;
            for( const gpu_submesh& submesh : mesh.submeshes )
            {
                triangles += submesh.index_count / 3;
            }
            return triangles;
        }

        // 変形するインスタンスの BLAS: 毎フレーム合わせ直し(refit)、ときどき作り直す
        constexpr rhi::acceleration_structure_flags deformed_flags =
            rhi::acceleration_structure_flags::prefer_fast_build | rhi::acceleration_structure_flags::allow_update;

        // LOD 0 のサブメッシュ submesh が、アルファで抜くマテリアルか(描画グループの draw_group_flag_alpha_mask。
        // gpu_scene::mesh_record::first_group から並ぶ。表に入っていなければ抜かない)
        bool submesh_masked( const gpu_scene& gpu, const gpu_scene::mesh_record& record, std::size_t submesh )
        {
            const std::vector<shader::draw_group>& groups = gpu.groups();
            return record.ready && record.first_group + submesh < groups.size() &&
                   ( groups[ record.first_group + submesh ].flags & shader::draw_group_flag_alpha_mask ) != 0;
        }

        // サブメッシュごとのアルファで抜くか(BLAS を作るときに覚える)
        std::vector<u8> alpha_masked_submeshes( const gpu_scene& gpu, u32 mesh_index )
        {
            const gpu_scene::mesh_record& record = gpu.meshes()[ mesh_index ];
            const gpu_mesh* mesh = record.mesh.get();
            std::vector<u8> masked( mesh ? mesh->submeshes.size() : 0, u8{ 0 } );
            for( std::size_t i = 0; i < masked.size(); ++i )
            {
                masked[ i ] = submesh_masked( gpu, record, i ) ? 1 : 0;
            }
            return masked;
        }

        // 覚えた masked が今のマテリアルと同じか(毎フレーム調べるので組を作らない)
        bool masks_match( const gpu_scene& gpu, u32 mesh_index, std::span<const u8> masked )
        {
            const gpu_scene::mesh_record& record = gpu.meshes()[ mesh_index ];
            const gpu_mesh* mesh = record.mesh.get();
            if( !mesh || mesh->submeshes.size() != masked.size() )
            {
                return false;
            }
            for( std::size_t i = 0; i < masked.size(); ++i )
            {
                if( submesh_masked( gpu, record, i ) != ( masked[ i ] != 0 ) )
                {
                    return false;
                }
            }
            return true;
        }

        // LOD 0 のサブメッシュの順(GeometryIndex() がサブメッシュの番号)。アルファで抜くサブメッシュ(masked)は不透明にしない
        // (RayQuery の候補になり、シェーダーがアルファを調べる)。頂点は vertices の first_vertex から
        // (変形しなければメッシュの位置、変形すれば変形済みの頂点の領域)
        void write_geometries( const gpu_mesh& mesh, std::span<const u8> masked, std::vector<rhi::blas_geometry>& out, rhi::buffer_handle vertices = {},
                               u32 first_vertex = 0 )
        {
            out.clear();
            for( std::size_t i = 0; i < mesh.submeshes.size(); ++i )
            {
                const gpu_submesh& submesh = mesh.submeshes[ i ];
                out.push_back( { .vertices = vertices ? vertices : mesh.positions,
                                 .vertex_offset = u64{ first_vertex } * sizeof( float ) * 3,
                                 .vertex_count = mesh.vertex_count,
                                 .vertex_stride = sizeof( float ) * 3,
                                 .indices = mesh.indices,
                                 .index_offset = u64{ submesh.index_offset } * sizeof( u32 ),
                                 .index_count = submesh.index_count,
                                 .opaque = i >= masked.size() || masked[ i ] == 0 } );
            }
        }
    }

    struct scene_raytracing::impl
    {
        // メッシュ(gpu_scene::meshes() の番号)ごとの BLAS
        struct blas_entry
        {
            mesh_asset mesh;              // gpu_scene と同じメッシュか(違えば作り直す)。空なら使っていない
            u64 content_hash = 0;
            std::vector<u8> masked;       // サブメッシュごとのアルファで抜くか(変われば作り直す)
            rhi::unique_acceleration_structure blas;
            u64 size = 0;
            u64 address = 0;
            bool built = false;           // 作るパスが動いた
            bool scheduled = false;       // このフレームに作る(TLAS に入れてよい)
            bool used = false;            // refresh() の作業用
        };

        // TLAS に入れるインスタンス
        struct candidate
        {
            u32 instance = 0;   // gpu_scene::instances() の番号
            traced_kind kind;
            entt::entity entity = entt::null;
        };

        // 変形するインスタンス(エンティティ)ごとの BLAS
        struct deformed_entry
        {
            rhi::unique_acceleration_structure blas;
            u64 size = 0;
            u64 address = 0;
            u32 mesh = 0;
            u32 base = shader::invalid_index;   // 作ったときの変形済みの頂点の場所(変われば作り直す)
            std::vector<u8> masked;             // サブメッシュごとのアルファで抜くか(変われば作り直す)
            u32 age = 0;                        // 作り直してからのフレーム
            bool built = false;
            bool scheduled = false;             // このフレームに作るか合わせ直す
            bool used = false;                  // refresh() の作業用
        };

        // このフレームの変形するインスタンスの BLAS の作業
        struct deformed_work
        {
            entt::entity entity = entt::null;
            const gpu_mesh* mesh = nullptr;   // gpu_scene のメッシュ(このフレームの間は生きている)
            u32 base = 0;
            bool rebuild = false;   // false なら合わせ直す
            u64 scratch_offset = 0;
        };

        // このフレームに作る BLAS
        struct blas_build
        {
            u32 mesh = 0;
            u64 scratch_offset = 0;
        };

        impl( rhi::device& owner, const scene_raytracing_settings& initial ) : device( owner ), settings( initial ) {}

        // このフレームの gpu_scene の変わり方
        enum class scene_change : u8
        {
            none,
            moved,     // TLAS に入っている物が動いただけ(行列を入れ直す)
            members,   // 入れる物が替わった(集め直す)
        };
        scene_change classify( const gpu_scene& gpu ) const;
        void refresh( const gpu_scene& gpu );
        u64 schedule_builds();   // 作業用のバッファの大きさを返す
        void add_blas_pass( render_graph& graph, u64 scratch_size );
        u64 schedule_deformed( const gpu_scene& gpu, bool every );   // 作業用のバッファの大きさを返す。every なら変わっていない物も合わせ直す
        void add_deformed_pass( render_graph& graph, rhi::buffer_handle vertices, u64 scratch_size );
        bool write_instances( const gpu_scene& gpu );   // TLAS に入れるものがあれば true
        bool reserve_tlas();
        // buffer の大きさが size に足りなければ、2 の累乗の大きさで作り直す
        bool reserve_buffer( rhi::unique_buffer& buffer, u64& capacity, u64 size, rhi::buffer_usage usage, std::string_view name );
        void add_tlas_passes( render_graph& graph );
        void count_statistics();

        rhi::device& device;
        scene_raytracing_settings settings;
        scene_raytracing_statistics statistics;

        std::vector<blas_entry> blases;
        std::vector<candidate> candidates;
        std::unordered_map<entt::entity, traced_kind> entities;   // candidates のエンティティ
        std::unordered_map<entt::entity, deformed_entry> deformed;
        bool dynamic_objects = false;   // 集めたときの settings.dynamic_objects
        bool deformed_objects = false;  // 集めたときの settings.deformed_objects
        u32 dynamic_count = 0;          // candidates の静的でない物(変形する物を含む)
        bool seen = false;
        u64 revision = 0;
        u32 instance_count = 0;
        bool tlas_dirty = false;

        rhi::unique_acceleration_structure tlas;
        u32 tlas_capacity = 0;
        u64 tlas_size = 0;
        u64 tlas_scratch = 0;
        bool tlas_valid = false;   // tlas に作った中身がある
        rhi::unique_buffer tlas_instances;
        u64 tlas_instances_capacity = 0;
        rhi::unique_buffer tlas_scratch_buffer;
        u64 tlas_scratch_capacity = 0;
        rhi::unique_buffer blas_scratch;
        u64 blas_scratch_capacity = 0;
        rhi::unique_buffer deformed_scratch;
        u64 deformed_scratch_capacity = 0;

        // このフレームの作業(execute のラムダが読む)
        std::vector<blas_build> builds;
        std::vector<deformed_work> deformed_works;
        bool deformed_pending = false;   // deformed_works のパスがまだ動いていない
        std::vector<rhi::raytracing_instance> instances;
        std::vector<rhi::blas_geometry> geometries;
    };

    // TLAS に入れるインスタンスが替わったか・動いたか(読まなかったフレームがあれば、替わったとみなす)。
    // TLAS に入らない物(変形する物など。毎フレーム changes() に入る)は見ない
    scene_raytracing::impl::scene_change scene_raytracing::impl::classify( const gpu_scene& gpu ) const
    {
        if( !seen || dynamic_objects != settings.dynamic_objects || deformed_objects != settings.deformed_objects )
        {
            return scene_change::members;
        }
        if( gpu.revision() == revision )
        {
            return scene_change::none;
        }
        if( gpu.revision() != revision + 1 || gpu.instance_count() != instance_count )
        {
            return scene_change::members;   // 消すと末尾のインスタンスが空いた番号へ動く
        }
        for( u32 m = 0; m < blases.size(); ++m )
        {
            if( blases[ m ].mesh && m < gpu.meshes().size() && !masks_match( gpu, m, blases[ m ].masked ) )
            {
                return scene_change::members;   // マテリアルのアルファで抜くかが変わった(BLAS を作り直す)
            }
        }
        scene_change found_change = scene_change::none;
        for( const gpu_scene::instance_change& change : gpu.changes() )
        {
            const std::optional<u32> index = gpu.find_instance( change.entity );
            const std::optional<traced_kind> now = index ? traced( gpu, *index, dynamic_objects, deformed_objects ) : std::nullopt;
            const auto found = entities.find( change.entity );
            if( found == entities.end() )
            {
                if( now )
                {
                    return scene_change::members;   // 入れる物が増えた
                }
                continue;
            }
            if( now != found->second )
            {
                return scene_change::members;   // 入れられなくなった・メッシュか静的かどうかが変わった
            }
            found_change = scene_change::moved;
        }
        return found_change;
    }

    // TLAS に入れるインスタンスを集め、そのメッシュの BLAS を用意する(要らなくなった BLAS は捨てる)
    void scene_raytracing::impl::refresh( const gpu_scene& gpu )
    {
        dynamic_objects = settings.dynamic_objects;
        deformed_objects = settings.deformed_objects;
        dynamic_count = 0;
        for( auto& [ entity, entry ] : deformed )
        {
            entry.used = false;
        }
        const std::vector<gpu_scene::mesh_record>& meshes = gpu.meshes();
        const std::vector<gpu_scene::instance>& all = gpu.instances();
        blases.resize( std::max( blases.size(), meshes.size() ) );
        for( blas_entry& entry : blases )
        {
            entry.used = false;
        }
        candidates.clear();
        entities.clear();
        for( u32 i = 0; i < all.size(); ++i )
        {
            const std::optional<traced_kind> found = traced( gpu, i, dynamic_objects, deformed_objects );
            if( !found )
            {
                continue;
            }
            const gpu_scene::instance& instance = all[ i ];
            if( found->deformed )
            {
                deformed_entry& own = deformed[ instance.entity ];
                if( own.mesh != instance.mesh_index )
                {
                    own = {};   // メッシュが替わった: 作り直す
                    own.mesh = instance.mesh_index;
                }
                own.used = true;
            }
            else
            {
                const gpu_scene::mesh_record& record = meshes[ instance.mesh_index ];
                blas_entry& entry = blases[ instance.mesh_index ];
                std::vector<u8> masked = alpha_masked_submeshes( gpu, instance.mesh_index );
                if( !( entry.mesh == record.mesh ) || entry.content_hash != record.mesh.get()->content_hash || entry.masked != masked )
                {
                    entry = {};
                    entry.mesh = record.mesh;
                    entry.content_hash = record.mesh.get()->content_hash;
                    entry.masked = std::move( masked );
                }
                entry.used = true;
            }
            candidates.push_back( { i, *found, instance.entity } );
            entities.emplace( instance.entity, *found );
            dynamic_count += found->dynamic ? 1u : 0u;
        }
        for( blas_entry& entry : blases )
        {
            if( !entry.used && entry.mesh )
            {
                entry = {};   // GPU の使用が終わってから解放される(この後の TLAS はもう指さない)
            }
        }
        while( !blases.empty() && !blases.back().mesh )
        {
            blases.pop_back();
        }
        std::erase_if( deformed, []( const auto& item ) { return !item.second.used; } );   // GPU の使用が終わってから解放される
        tlas_dirty = true;
    }

    // まだ作っていない BLAS を、メッシュの番号の順に上限まで選ぶ
    u64 scene_raytracing::impl::schedule_builds()
    {
        builds.clear();
        u64 scratch = 0;
        u32 triangles = 0;
        for( u32 m = 0; m < blases.size() && builds.size() < settings.max_blas_builds; ++m )
        {
            blas_entry& entry = blases[ m ];
            const gpu_mesh* mesh = entry.mesh.get();
            if( !mesh || entry.built )
            {
                continue;
            }
            const u32 count = triangles_of( *mesh );
            if( !builds.empty() && triangles + count > settings.max_blas_triangles )
            {
                break;
            }
            write_geometries( *mesh, entry.masked, geometries );
            const rhi::acceleration_structure_sizes sizes = device.blas_sizes( { .geometries = geometries, .flags = build_flags } );
            if( !entry.blas || entry.size < sizes.structure )
            {
                auto created = device.create_acceleration_structure(
                    { .kind = rhi::acceleration_structure_kind::bottom_level, .size = sizes.structure, .debug_name = "ne.scene_raytracing.blas" } );
                if( !created )
                {
                    log_error( "メッシュの BLAS を作成できません: {}", created.error().message );
                    entry = {};   // 次に静的な物が変わったときに、もう一度
                    continue;
                }
                entry.blas = rhi::unique_acceleration_structure( device, created.value() );
                entry.size = sizes.structure;
                entry.address = device.acceleration_structure_address( entry.blas.get() );
            }
            entry.scheduled = true;
            builds.push_back( { m, scratch } );
            scratch += align_up( sizes.scratch );
            triangles += count;
        }
        return scratch;
    }

    // BLAS の出力はグラフのリソースにしない(TLAS の作成だけが読む)。作ったらこのパスの中で UAV バリア
    void scene_raytracing::impl::add_blas_pass( render_graph& graph, u64 scratch_size )
    {
        if( !reserve_buffer( blas_scratch, blas_scratch_capacity, scratch_size, rhi::buffer_usage::unordered_access,
                             "ne.scene_raytracing.blas_scratch" ) )
        {
            for( const blas_build& build : builds )
            {
                blases[ build.mesh ].scheduled = false;
            }
            builds.clear();
            return;
        }
        struct pass_data
        {
            rg_buffer scratch;
        };
        graph.add_pass<pass_data>(
            "raytracing.blas", queue_type::graphics,
            [ & ]( rg_builder& builder, pass_data& data ) {
                for( const blas_build& build : builds )
                {
                    const gpu_mesh& mesh = *blases[ build.mesh ].mesh.get();
                    builder.read( graph.import_buffer( "mesh.positions", mesh.positions ) );
                    // 描画のインデックスバッファにも使うので、両方の状態にしておく(このフレームの後のパスで遷移しない)
                    const rg_buffer indices = graph.import_buffer( "mesh.indices", mesh.indices );
                    builder.read( indices );
                    builder.read( indices, rg_access::index_buffer );
                }
                data.scratch = builder.write( graph.import_buffer( "raytracing.blas_scratch", blas_scratch.get() ) );
                builder.side_effect();
            },
            [ self = this ]( const pass_data& data, rg_context& context ) {
                rhi::command_context& commands = context.commands();
                for( const blas_build& build : self->builds )
                {
                    blas_entry& entry = self->blases[ build.mesh ];
                    write_geometries( *entry.mesh.get(), entry.masked, self->geometries );
                    commands.build_blas( entry.blas.get(), { .geometries = self->geometries, .flags = build_flags }, context.buffer( data.scratch ),
                                         build.scratch_offset );
                }
                for( const blas_build& build : self->builds )
                {
                    blas_entry& entry = self->blases[ build.mesh ];
                    commands.uav_barrier( entry.blas.get() );
                    entry.built = true;
                }
            } );
    }

    // 変形するインスタンスの BLAS の作業を決める: まだ作っていない・変形済みの頂点の場所が変わった・deformed_rebuild_frames が
    // 経った物は作り直し、変形した物(changes() にある。every ならすべて)は合わせ直す
    u64 scene_raytracing::impl::schedule_deformed( const gpu_scene& gpu, bool every )
    {
        deformed_works.clear();
        for( auto& [ entity, entry ] : deformed )
        {
            entry.scheduled = false;
        }
        const rhi::buffer_handle vertices = gpu.tables().deformed_positions;
        if( deformed.empty() || !vertices )
        {
            return 0;
        }
        std::unordered_set<entt::entity> changed;
        if( !every )
        {
            for( const gpu_scene::instance_change& change : gpu.changes() )
            {
                changed.insert( change.entity );
            }
        }
        const std::vector<shader::instance_deform>& deforms = gpu.instance_deforms();
        u64 scratch = 0;
        for( const candidate& c : candidates )
        {
            if( !c.kind.deformed || c.instance >= deforms.size() || deforms[ c.instance ].base == shader::invalid_index )
            {
                continue;
            }
            deformed_entry& entry = deformed[ c.entity ];
            const u32 base = deforms[ c.instance ].base;
            const bool rebuild = !entry.built || entry.base != base || !masks_match( gpu, c.kind.mesh, entry.masked ) ||
                                 ( settings.deformed_rebuild_frames > 0 && entry.age + 1 >= settings.deformed_rebuild_frames );
            if( !rebuild && !every && !changed.contains( c.entity ) )
            {
                ++entry.age;
                continue;   // 変形していない
            }
            if( rebuild )
            {
                entry.masked = alpha_masked_submeshes( gpu, c.kind.mesh );   // 合わせ直しは作ったときと同じ組(不透明かどうかも)でないといけない
            }
            const gpu_mesh& mesh = *gpu.meshes()[ c.kind.mesh ].mesh.get();
            write_geometries( mesh, entry.masked, geometries, vertices, base );
            const rhi::acceleration_structure_sizes sizes = device.blas_sizes( { .geometries = geometries, .flags = deformed_flags } );
            if( rebuild && ( !entry.blas || entry.size < sizes.structure ) )
            {
                auto created = device.create_acceleration_structure( { .kind = rhi::acceleration_structure_kind::bottom_level,
                                                                       .size = sizes.structure,
                                                                       .debug_name = "ne.scene_raytracing.deformed_blas" } );
                if( !created )
                {
                    log_error( "変形するインスタンスの BLAS を作成できません: {}", created.error().message );
                    continue;   // 次のフレームにもう一度
                }
                entry.blas = rhi::unique_acceleration_structure( device, created.value() );
                entry.size = sizes.structure;
                entry.address = device.acceleration_structure_address( entry.blas.get() );
            }
            entry.scheduled = true;
            deformed_works.push_back( { c.entity, &mesh, base, rebuild, scratch } );
            scratch += align_up( rebuild ? sizes.scratch : sizes.update_scratch );
        }
        return scratch;
    }

    // 変形済みの頂点(このフレームに変形の compute shader が書いた)から作るか合わせ直す。読むと宣言して書き終わりを待つ
    void scene_raytracing::impl::add_deformed_pass( render_graph& graph, rhi::buffer_handle vertices, u64 scratch_size )
    {
        if( !reserve_buffer( deformed_scratch, deformed_scratch_capacity, scratch_size, rhi::buffer_usage::unordered_access,
                             "ne.scene_raytracing.deformed_scratch" ) )
        {
            for( const deformed_work& work : deformed_works )
            {
                deformed[ work.entity ].scheduled = false;
            }
            deformed_works.clear();
            return;
        }
        struct pass_data
        {
            rg_buffer vertices;
            rg_buffer scratch;
        };
        graph.add_pass<pass_data>(
            "raytracing.deformed_blas", queue_type::graphics,
            [ & ]( rg_builder& builder, pass_data& data ) {
                data.vertices = builder.read( graph.import_buffer( "gpu_scene.deformed_positions", vertices ) );
                std::unordered_set<const gpu_mesh*> meshes_read;
                for( const deformed_work& work : deformed_works )
                {
                    if( meshes_read.insert( work.mesh ).second )
                    {
                        const rg_buffer indices = graph.import_buffer( "mesh.indices", work.mesh->indices );
                        builder.read( indices );
                        builder.read( indices, rg_access::index_buffer );
                    }
                }
                data.scratch = builder.write( graph.import_buffer( "raytracing.deformed_scratch", deformed_scratch.get() ) );
                builder.side_effect();
            },
            [ self = this ]( const pass_data& data, rg_context& context ) {
                rhi::command_context& commands = context.commands();
                for( const deformed_work& work : self->deformed_works )
                {
                    deformed_entry& entry = self->deformed[ work.entity ];
                    write_geometries( *work.mesh, entry.masked, self->geometries, context.buffer( data.vertices ), work.base );
                    const rhi::blas_desc desc{ .geometries = self->geometries, .flags = deformed_flags };
                    if( work.rebuild )
                    {
                        commands.build_blas( entry.blas.get(), desc, context.buffer( data.scratch ), work.scratch_offset );
                    }
                    else
                    {
                        commands.update_blas( entry.blas.get(), desc, context.buffer( data.scratch ), work.scratch_offset );
                    }
                }
                self->deformed_pending = false;
                for( const deformed_work& work : self->deformed_works )
                {
                    deformed_entry& entry = self->deformed[ work.entity ];
                    commands.uav_barrier( entry.blas.get() );
                    if( work.rebuild )
                    {
                        entry.built = true;
                        entry.base = work.base;
                        entry.age = 0;
                    }
                    else
                    {
                        ++entry.age;
                    }
                }
            } );
    }

    // 作った(か、このフレームに作る)BLAS のあるインスタンスを並べる
    bool scene_raytracing::impl::write_instances( const gpu_scene& gpu )
    {
        const std::vector<shader::instance>& data = gpu.instance_data();
        instances.clear();
        statistics.dynamic_instances = 0;
        for( const candidate& c : candidates )
        {
            u64 address = 0;
            if( c.kind.deformed )
            {
                const auto found = deformed.find( c.entity );
                if( found == deformed.end() || ( !found->second.built && !found->second.scheduled ) )
                {
                    continue;
                }
                address = found->second.address;
            }
            else
            {
                const blas_entry& entry = blases[ c.kind.mesh ];
                if( !entry.built && !entry.scheduled )
                {
                    continue;
                }
                address = entry.address;
            }
            rhi::raytracing_instance& out = instances.emplace_back();
            static_assert( sizeof( out.transform ) == sizeof( data[ c.instance ].world.rows ) );
            std::memcpy( out.transform, data[ c.instance ].world.rows, sizeof( out.transform ) );
            out.set_id( c.instance );
            out.set_mask( static_cast<u8>( c.kind.dynamic ? shader::raytracing_mask_dynamic : shader::raytracing_mask_static ) );
            out.set_flags( rhi::raytracing_instance_flags::none );   // 不透明かはジオメトリごと(アルファで抜くサブメッシュだけ候補)
            statistics.dynamic_instances += c.kind.dynamic ? 1u : 0u;
            out.blas_address = address;
        }
        return !instances.empty();
    }

    // TLAS の大きさが足りなければ、2 の累乗のインスタンスの数で作り直す
    bool scene_raytracing::impl::reserve_tlas()
    {
        const u32 count = static_cast<u32>( instances.size() );
        if( tlas && count <= tlas_capacity )
        {
            return true;
        }
        const u32 capacity = std::bit_ceil( std::max( count, min_tlas_capacity ) );
        const rhi::acceleration_structure_sizes sizes = device.tlas_sizes( capacity, build_flags );
        auto created = device.create_acceleration_structure(
            { .kind = rhi::acceleration_structure_kind::top_level, .size = sizes.structure, .debug_name = "ne.scene_raytracing.tlas" } );
        if( !created )
        {
            log_error( "シーンの TLAS を作成できません: {}", created.error().message );
            return false;
        }
        tlas = rhi::unique_acceleration_structure( device, created.value() );
        tlas_capacity = capacity;
        tlas_size = sizes.structure;
        tlas_scratch = sizes.scratch;
        tlas_valid = false;
        return true;
    }

    bool scene_raytracing::impl::reserve_buffer( rhi::unique_buffer& buffer, u64& capacity, u64 size, rhi::buffer_usage usage,
                                                 std::string_view name )
    {
        if( buffer && size <= capacity )
        {
            return true;
        }
        const u64 rounded = std::bit_ceil( std::max<u64>( size, 4096 ) );
        auto created = device.create_buffer( { .size = rounded, .usage = usage, .debug_name = name } );
        if( !created )
        {
            log_error( "加速構造のバッファ {} を作成できません: {}", name, created.error().message );
            return false;
        }
        buffer = rhi::unique_buffer( device, created.value() );
        capacity = rounded;
        return true;
    }

    // インスタンスの並びを送り(instances)、TLAS を作る(tlas)
    void scene_raytracing::impl::add_tlas_passes( render_graph& graph )
    {
        const u32 count = static_cast<u32>( instances.size() );
        struct upload_data
        {
            rg_buffer instances;
        };
        const upload_data& upload = graph.add_pass<upload_data>(
            "raytracing.instances", queue_type::graphics,
            [ & ]( rg_builder& builder, upload_data& data ) {
                data.instances = builder.write( graph.import_buffer( "raytracing.instances", tlas_instances.get() ), rg_access::copy_dest );
            },
            [ self = this ]( const upload_data& data, rg_context& context ) {
                context.commands().update_buffer( context.buffer( data.instances ), 0, std::as_bytes( std::span( self->instances ) ) );
            } );

        struct build_data
        {
            rg_buffer instances;
            rg_buffer scratch;
            rg_acceleration_structure tlas;
        };
        graph.add_pass<build_data>(
            "raytracing.tlas", queue_type::graphics,
            [ & ]( rg_builder& builder, build_data& data ) {
                data.instances = builder.read( upload.instances );
                data.scratch = builder.write( graph.import_buffer( "raytracing.tlas_scratch", tlas_scratch_buffer.get() ) );
                data.tlas = builder.write( graph.import_acceleration_structure( "raytracing.tlas", tlas.get() ) );
            },
            [ self = this, count ]( const build_data& data, rg_context& context ) {
                context.commands().build_tlas( context.acceleration_structure( data.tlas ), context.buffer( data.instances ), 0, count,
                                               context.buffer( data.scratch ), 0, build_flags );
                self->tlas_valid = true;
                self->tlas_dirty = false;
            } );
    }

    void scene_raytracing::impl::count_statistics()
    {
        statistics.meshes = 0;
        statistics.pending_meshes = 0;
        statistics.memory =
            ( tlas ? tlas_size : 0 ) + tlas_instances_capacity + tlas_scratch_capacity + blas_scratch_capacity + deformed_scratch_capacity;
        statistics.deformed_instances = 0;
        for( const auto& [ entity, entry ] : deformed )
        {
            statistics.memory += entry.blas ? entry.size : 0;
            statistics.deformed_instances += entry.built || entry.scheduled ? 1u : 0u;
        }
        for( const blas_entry& entry : blases )
        {
            if( !entry.mesh )
            {
                continue;
            }
            ++( entry.built || entry.scheduled ? statistics.meshes : statistics.pending_meshes );
            statistics.memory += entry.blas ? entry.size : 0;
        }
    }

    rg_raytracing_scene rg_raytracing_scene::read( rg_builder& builder, render_graph& graph, const gpu_scene& gpu, rg_acceleration_structure graph_tlas )
    {
        const gpu_scene::draw_tables tables = gpu.tables();
        rg_raytracing_scene out{ .tlas = builder.read( graph_tlas ),
                                 .instances = builder.read( graph.import_buffer( "gpu_scene.instances", tables.instances ) ),
                                 .instance_meshes = builder.read( graph.import_buffer( "gpu_scene.instance_meshes", tables.instance_meshes ) ),
                                 .mesh_draws = builder.read( graph.import_buffer( "gpu_scene.mesh_draws", tables.mesh_draws ) ),
                                 .groups = builder.read( graph.import_buffer( "gpu_scene.groups", tables.groups ) ),
                                 .instance_deforms = builder.read( graph.import_buffer( "gpu_scene.instance_deforms", tables.instance_deforms ) ) };
        // 変形済みの頂点はこのフレームの変形の compute shader が書く(グラフで読むと宣言して、書き終わりを待つ)
        if( tables.deformed_positions )
        {
            out.deformed_positions = builder.read( graph.import_buffer( "gpu_scene.deformed_positions", tables.deformed_positions ) );
            out.deformed_attributes = builder.read( graph.import_buffer( "gpu_scene.deformed_attributes", tables.deformed_attributes ) );
        }
        return out;
    }

    shader::raytracing_scene rg_raytracing_scene::bind( const rg_context& context ) const noexcept
    {
        return { .tlas = context.bindless( tlas ),
                 .instances = context.bindless( instances ),
                 .instance_meshes = context.bindless( instance_meshes ),
                 .mesh_draws = context.bindless( mesh_draws ),
                 .groups = context.bindless( groups ),
                 .instance_deforms = context.bindless( instance_deforms ) };
    }

    scene_raytracing::scene_raytracing( rhi::device& device, const scene_raytracing_settings& options )
        : m_impl( std::make_unique<impl>( device, options ) )
    {
    }

    scene_raytracing::~scene_raytracing() = default;

    rg_scene_tlas scene_raytracing::add_passes( render_graph& graph, const gpu_scene& gpu )
    {
        impl& s = *m_impl;
        s.statistics.blas_builds = 0;
        s.statistics.tlas_build = false;
        if( !s.device.caps().inline_raytracing() )
        {
            return {};
        }
        // 前のフレームに作ることにしたもので、パスが動かなかったものは、もう一度選ぶ
        for( const impl::blas_build& build : s.builds )
        {
            if( build.mesh < s.blases.size() )
            {
                s.blases[ build.mesh ].scheduled = false;
            }
        }
        s.builds.clear();
        // 読まなかったフレームがあったか、前のフレームの合わせ直しが動かなかった: 変形する物はすべて合わせ直す
        const bool every_deformed = ( s.seen && gpu.revision() != s.revision + 1 && gpu.revision() != s.revision ) || s.deformed_pending;

        switch( s.classify( gpu ) )
        {
        case impl::scene_change::members:
            s.refresh( gpu );
            break;
        case impl::scene_change::moved:
            s.tlas_dirty = true;   // 行列を入れ直す
            break;
        case impl::scene_change::none:
            break;
        }
        s.seen = true;
        s.revision = gpu.revision();
        s.instance_count = gpu.instance_count();
        if( const u64 scratch = s.schedule_builds(); !s.builds.empty() )
        {
            s.add_blas_pass( graph, scratch );
        }
        if( !s.builds.empty() )
        {
            s.statistics.blas_builds = static_cast<u32>( s.builds.size() );
            s.tlas_dirty = true;
        }
        s.statistics.blas_updates = 0;
        if( const u64 scratch = s.schedule_deformed( gpu, every_deformed ); !s.deformed_works.empty() )
        {
            s.add_deformed_pass( graph, gpu.tables().deformed_positions, scratch );
        }
        s.deformed_pending = !s.deformed_works.empty();
        for( const impl::deformed_work& work : s.deformed_works )
        {
            ++( work.rebuild ? s.statistics.blas_builds : s.statistics.blas_updates );
            s.tlas_dirty = true;
        }
        if( s.dynamic_count > 0 )
        {
            s.tlas_dirty = true;   // 動く物の行列は毎フレーム変わりうる
        }

        bool building = false;
        if( s.tlas_dirty )
        {
            if( !s.write_instances( gpu ) )
            {
                s.tlas_valid = false;   // 入れるものが無い
                s.tlas_dirty = false;
                s.statistics.instances = 0;
                s.statistics.dynamic_instances = 0;
            }
            else if( s.reserve_tlas() &&
                     s.reserve_buffer( s.tlas_instances, s.tlas_instances_capacity, s.instances.size() * sizeof( rhi::raytracing_instance ),
                                       rhi::buffer_usage::shader_resource, "ne.scene_raytracing.instances" ) &&
                     s.reserve_buffer( s.tlas_scratch_buffer, s.tlas_scratch_capacity, s.tlas_scratch, rhi::buffer_usage::unordered_access,
                                       "ne.scene_raytracing.tlas_scratch" ) )
            {
                s.add_tlas_passes( graph );
                s.statistics.instances = static_cast<u32>( s.instances.size() );
                s.statistics.tlas_build = true;
                building = true;
            }
            else
            {
                s.tlas_valid = false;   // 作り直せなかった: 前の TLAS は捨てた BLAS を指しているかもしれないので使わない
            }
        }
        s.count_statistics();
        if( !s.tlas_valid && !building )
        {
            return {};
        }
        return { .tlas = graph.import_acceleration_structure( "raytracing.tlas", s.tlas.get() ), .complete = s.statistics.pending_meshes == 0 };
    }

    scene_raytracing_settings& scene_raytracing::settings() noexcept { return m_impl->settings; }
    const scene_raytracing_statistics& scene_raytracing::statistics() const noexcept { return m_impl->statistics; }
}
