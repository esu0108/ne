// ne.foliage(opaque)・ne.foliage_shadows(after_opaque)。説明は ne/terrain/render_features.h、
// シェーダーは foliage_cull.hlsl(カリング)・foliage.hlsl(描く)

#include "ne/core/log.h"
#include "ne/render/depth_pyramid.h"
#include "ne/render/render_feature.h"
#include "ne/render/shadow_cascades.h"
#include "ne/render/slots.h"
#include "ne/terrain/foliage.h"
#include "ne/terrain/gpu_terrain.h"
#include "ne/terrain/render_features.h"

#include "gbuffer_targets.h"
#include "overlay_constants.h"
#include "interop/foliage.h"
#include "ne/interop/gpu_scene.h"
#include "ne/interop/material.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ne::terrain
{
    namespace
    {
        using namespace ne::render;
        using detail::find_targets;
        using detail::publish_targets;
        using detail::slot_targets;

        static_assert( sizeof( gpu_foliage_instance ) == sizeof( shader::foliage_instance ) );
        static_assert( max_foliage_instances == shader::foliage_max_instances );
        static_assert( max_shadow_cascades <= shader::foliage_max_views );

        const foliage_view* find_foliage( const render_view& view )
        {
            const foliage_view* source = view.parameters.find<foliage_view>();
            if( source == nullptr || source->foliage == nullptr || source->foliage->empty() || source->kinds.empty() )
            {
                return nullptr;
            }
            return source;
        }

        // 種類の表(種類・描くもの・マテリアル)と、描くものの範囲(インデックスバッファと、不透明か葉の板かごと)。
        // 種類か LOD の距離が変わったときだけ作り(table_cache)、GPU のバッファに残す
        struct foliage_tables
        {
            struct draw_range
            {
                rhi::buffer_handle indices;   // メッシュのインデックスバッファ
                u32 first_draw = 0;
                u32 draw_count = 0;
                bool masked = false;          // 葉の板(透かし・両面)のパイプラインで描く
                bool shadows = true;
                u32 kind = 0;
            };

            std::vector<shader::foliage_kind> kinds;
            std::vector<shader::foliage_draw> draws;
            std::vector<shader::material> materials;
            std::vector<draw_range> ranges;
            u32 bucket_count = 0;
            float reach = 0.0f;          // 倍率 1 のモデルが根元から届く距離の最大(塊をふるうときに広げる)
            float max_distance = 0.0f;   // 描く距離の最大
            // GPU のバッファ(kinds・draws・materials と同じ中身)
            rhi::unique_buffer kinds_buffer;
            rhi::unique_buffer draws_buffer;
            rhi::unique_buffer materials_buffer;

            explicit operator bool() const noexcept { return !draws.empty(); }
        };

        // LOD のマテリアル(スロットごと。読み終わっていなければ無し)。空・失敗したスロットはエンジンの既定。masked はスロットごとの葉の板
        struct lod_materials
        {
            std::vector<shader::material> values;
            std::vector<bool> masked;
        };
        std::optional<lod_materials> resolve_materials( const foliage_lod& lod, const gpu_mesh& mesh )
        {
            const std::size_t slot_count = std::max<std::size_t>( mesh.material_slots.size(), 1 );
            lod_materials out;
            for( std::size_t i = 0; i < slot_count; ++i )
            {
                const material_asset* material = i < lod.materials.size() ? &lod.materials[ i ] : nullptr;
                if( material != nullptr && *material && !material->ready() && !material->failed() )
                {
                    return std::nullopt;
                }
                const gpu_material* m = material != nullptr ? material->get() : nullptr;
                out.values.push_back( m != nullptr ? m->gpu : default_gpu_material() );
                out.masked.push_back( m != nullptr && ( m->group_flags & ( shader::draw_group_flag_alpha_mask | shader::draw_group_flag_double_sided ) ) != 0 );
            }
            return out;
        }

        // 種類の LOD(読み終わっていなければ空): メッシュと、そのメッシュの LOD の番号と、使い始める距離(倍率 1)
        struct lod_source
        {
            const gpu_mesh* mesh = nullptr;
            const foliage_lod* lod = nullptr;
            u32 mesh_lod = 0;
            float distance = 0.0f;
        };

        // lod_factor: 画面の高さの半分 × 投影の倍率 ÷ 許す画素数(lod_selection と同じ)。LOD が 1 つの種類は、メッシュの LOD l を誤差 × lod_factor の距離から使う
        std::vector<lod_source> lod_sources( const foliage_kind& kind, float lod_factor )
        {
            std::vector<lod_source> out;
            if( kind.lods.size() == 1 )
            {
                const gpu_mesh* mesh = kind.lods[ 0 ].mesh.get();
                if( mesh == nullptr || mesh->lods.empty() )
                {
                    return {};
                }
                for( u32 l = 0; l < mesh->lods.size() && l < shader::foliage_max_lods; ++l )
                {
                    out.push_back( { mesh, &kind.lods[ 0 ], l, l == 0 ? 0.0f : mesh->lods[ l ].error * lod_factor } );
                }
                return out;
            }
            for( const foliage_lod& lod : kind.lods )
            {
                const gpu_mesh* mesh = lod.mesh.get();
                if( mesh == nullptr || mesh->lods.empty() )
                {
                    return {};   // どれかが読み込み中なら種類ごと待つ
                }
                if( out.size() < shader::foliage_max_lods )
                {
                    out.push_back( { mesh, &lod, 0, out.empty() ? 0.0f : std::max( lod.distance, out.back().distance ) } );
                }
            }
            return out;
        }

        foliage_tables make_tables( rhi::device& device, std::span<const foliage_kind> source, float lod_factor, i32 forced_lod )
        {
            foliage_tables t;
            for( const foliage_kind& kind : source )
            {
                shader::foliage_kind k{};
                k.max_distance = std::max( kind.max_distance, 0.0f );
                k.fade_start = k.max_distance * ( 1.0f - std::clamp( kind.fade, 0.0f, 1.0f ) );
                k.shadows = kind.shadows ? 1u : 0u;
                k.ground_follow = std::max( kind.ground_follow, 0.0f );
                k.triplanar = kind.triplanar > 0.0f ? 1.0f / kind.triplanar : 0.0f;
                k.overlay = kind.terrain_overlay ? 1u : 0u;
                const u32 kind_index = static_cast<u32>( t.kinds.size() );
                std::vector<lod_source> lods = lod_sources( kind, lod_factor );
                // LOD ごとのマテリアル(どれかが読み込み中なら、この種類は描かない)
                std::vector<lod_materials> materials;
                for( const lod_source& lod : lods )
                {
                    std::optional<lod_materials> m = resolve_materials( *lod.lod, *lod.mesh );
                    if( !m )
                    {
                        lods.clear();
                        break;
                    }
                    materials.push_back( std::move( *m ) );
                }
                if( !lods.empty() )
                {
                    const u32 count = forced_lod >= 0 ? std::min<u32>( static_cast<u32>( forced_lod ) + 1, static_cast<u32>( lods.size() ) )
                                                      : static_cast<u32>( lods.size() );
                    k.lod_count = count;
                    k.first_bucket = t.bucket_count;
                    // 境界は全部の LOD を囲む球(普通は LOD 0 が一番大きい)
                    const gpu_mesh& first = *lods[ 0 ].mesh;
                    k.bounds_center = glm::vec3( first.bounds.center[ 0 ], first.bounds.center[ 1 ], first.bounds.center[ 2 ] );
                    k.bounds_radius = first.bounds.radius;
                    for( const lod_source& lod : lods )
                    {
                        const glm::vec3 c( lod.mesh->bounds.center[ 0 ], lod.mesh->bounds.center[ 1 ], lod.mesh->bounds.center[ 2 ] );
                        k.bounds_radius = std::max( k.bounds_radius, glm::distance( c, k.bounds_center ) + lod.mesh->bounds.radius );
                    }
                    // 地面に沿わせると、沿わせる部分(根元から横に ground_follow の 3 倍くらいまで)が斜面の傾き(ground_slope まで)の分だけ上下する
                    k.bounds_radius += std::min( k.bounds_radius, 3.0f * k.ground_follow ) * std::max( kind.ground_slope, 0.0f );
                    // シェーダーの境界球(根元の真上 bounds_center.y に、半径 bounds_radius + 横のずれ)を、根元からの球で囲む
                    t.reach = std::max( t.reach, std::abs( k.bounds_center.y ) + k.bounds_radius + glm::length( glm::vec2( k.bounds_center.x, k.bounds_center.z ) ) );
                    t.max_distance = std::max( t.max_distance, k.max_distance );
                    for( u32 l = 0; l < count; ++l )
                    {
                        // 固定する LOD は 0 m から使う(それより細かい LOD も 0 m。一番粗いものが選ばれる)
                        k.lod_distance[ l >> 2 ][ static_cast<int>( l & 3 ) ] = forced_lod >= 0 ? 0.0f : lods[ l ].distance;
                    }
                    std::vector<u32> first_material( count );
                    for( u32 l = 0; l < count; ++l )
                    {
                        first_material[ l ] = static_cast<u32>( t.materials.size() );
                        t.materials.insert( t.materials.end(), materials[ l ].values.begin(), materials[ l ].values.end() );
                    }
                    // 不透明のサブメッシュ、葉の板のサブメッシュの順に、LOD の順で並べる。同じインデックスバッファの続きは 1 つの範囲
                    // (パイプラインとインデックスバッファごとに 1 回の ExecuteIndirect。1 つのメッシュの LOD なら種類ごとに 2 回まで)
                    for( const bool masked : { false, true } )
                    {
                        for( u32 l = 0; l < count; ++l )
                        {
                            const lod_source& lod = lods[ l ];
                            const u32 slot_count = static_cast<u32>( materials[ l ].values.size() );
                            for( const gpu_submesh& sub : lod.mesh->lods[ lod.mesh_lod ].submeshes )
                            {
                                const u32 slot = std::min<u32>( sub.material_index, slot_count - 1 );
                                if( materials[ l ].masked[ slot ] != masked )
                                {
                                    continue;
                                }
                                foliage_tables::draw_range* range = t.ranges.empty() ? nullptr : &t.ranges.back();
                                if( range == nullptr || range->indices != lod.mesh->indices || range->masked != masked ||
                                    range->first_draw + range->draw_count != t.draws.size() || range->kind != kind_index )
                                {
                                    t.ranges.push_back( { .indices = lod.mesh->indices,
                                                          .first_draw = static_cast<u32>( t.draws.size() ),
                                                          .draw_count = 0,
                                                          .masked = masked,
                                                          .shadows = kind.shadows,
                                                          .kind = kind_index } );
                                    range = &t.ranges.back();
                                }
                                t.draws.push_back( { .positions = device.bindless_index( lod.mesh->positions ),
                                                     .attributes = device.bindless_index( lod.mesh->attributes ),
                                                     .material = first_material[ l ] + slot,
                                                     .bucket = t.bucket_count + l,
                                                     .first_index = sub.index_offset,
                                                     .index_count = sub.index_count,
                                                     .lod = l,
                                                     .flags = ( masked ? shader::foliage_draw_masked : 0u ) | ( kind_index << shader::foliage_draw_kind_shift ) } );
                                ++range->draw_count;
                            }
                        }
                    }
                    t.bucket_count += count;
                }
                t.kinds.push_back( k );
            }
            return t;
        }

        // 表を GPU のバッファにする(失敗したら表を空にする)
        void upload_tables( rhi::device& device, foliage_tables& t, std::string_view name )
        {
            const auto create = [ & ]( rhi::unique_buffer& out, std::span<const std::byte> data, std::string_view suffix ) {
                const std::string debug_name = std::format( "{}.{}", name, suffix );
                auto created = device.create_buffer( { .size = std::max<u64>( data.size(), 4 ), .usage = rhi::buffer_usage::shader_resource, .debug_name = debug_name },
                                                     data );
                if( !created )
                {
                    log_error( "植物の表のバッファを作成できません: {}", created.error().message );
                    return false;
                }
                out = rhi::unique_buffer( device, created.value() );
                return true;
            };
            if( !create( t.kinds_buffer, std::as_bytes( std::span( t.kinds ) ), "kinds" ) || !create( t.draws_buffer, std::as_bytes( std::span( t.draws ) ), "draws" ) ||
                !create( t.materials_buffer, std::as_bytes( std::span( t.materials ) ), "materials" ) )
            {
                t.draws.clear();
            }
        }

        // 種類の表を、種類(foliage_view::kinds_revision)・LOD の距離の倍率・固定の LOD が変わったときだけ作り直す
        class table_cache
        {
        public:
            explicit table_cache( std::string_view name ) : m_name( name ) {}

            // 描くものが無ければ nullptr。前の表はグラフが使い終わるまで shared_ptr で残る
            std::shared_ptr<const foliage_tables> get( rhi::device& device, const foliage_view& source, float lod_factor, i32 forced_lod )
            {
                const key k{ source.kinds_revision, source.kinds.data(), source.kinds.size(), lod_factor, forced_lod };
                if( !m_tables || !( k == m_key ) )
                {
                    auto tables = std::make_shared<foliage_tables>( make_tables( device, source.kinds, lod_factor, forced_lod ) );
                    if( *tables )
                    {
                        upload_tables( device, *tables, m_name );
                    }
                    m_tables = std::move( tables );
                    m_key = k;
                }
                return *m_tables ? m_tables : nullptr;
            }

        private:
            struct key
            {
                u64 revision = 0;
                const foliage_kind* kinds = nullptr;
                std::size_t kind_count = 0;
                float lod_factor = 0.0f;
                i32 forced_lod = -1;
                bool operator==( const key& ) const = default;
            };

            std::string_view m_name;
            std::shared_ptr<const foliage_tables> m_tables;
            key m_key;
        };

        // 塊をふるって、視点ごとの仕事(続いた 64 本まで)を並べる。残った塊が続いていれば、まとめて区切る(半端なグループを減らす)
        std::vector<shader::foliage_job> make_jobs( std::span<const gpu_foliage::chunk> chunks, const foliage_tables& tables,
                                                    const shader::foliage_cull_frame& frame, u32 view_count )
        {
            std::vector<shader::foliage_job> jobs;
            const float grown_reach = tables.reach * ( 1.0f + frame.far_grow );
            // 風で揺れる分は、一番大きい木の揺れをどの塊にも足す(揺れは高いほど大きい)
            float largest_scale = 0.0f;
            for( const gpu_foliage::chunk& c : chunks )
            {
                largest_scale = std::max( largest_scale, c.max_scale );
            }
            const float sway = shader::foliage_wind::reach( grown_reach * largest_scale, frame.wind );
            for( u32 v = 0; v < view_count; ++v )
            {
                const shader::foliage_cull_view& view = frame.views[ v ];
                std::array<glm::vec4, 12> planes;   // 使う面だけ
                u32 plane_count = 0;
                const auto use = [ & ]( const glm::vec4& plane ) {
                    if( glm::vec3( plane ) != glm::vec3( 0.0f ) )
                    {
                        planes[ plane_count++ ] = plane;
                    }
                };
                std::ranges::for_each( view.planes, use );
                if( view.shadow != 0 )
                {
                    std::ranges::for_each( view.receivers, use );
                }
                const glm::vec4* used = planes.data();
                const float max_distance = view.max_distance > 0.0f ? std::min( view.max_distance, tables.max_distance ) : tables.max_distance;
                u32 first = 0;
                u32 end = 0;
                const auto flush = [ & ] {
                    for( ; first < end; first += shader::foliage_group_size )
                    {
                        jobs.push_back( { .first = first, .count = std::min<u32>( end - first, shader::foliage_group_size ), .view = v, .padding = 0 } );
                    }
                };
                // 毎フレーム塊の数 × 視点の数だけ回る(広い場面では約 3 万塊 × 5)。最適化しないビルドでも重くならないよう、関数を呼ばずに書く
                const glm::vec3 eye = frame.lod_camera;
                for( const gpu_foliage::chunk& c : chunks )
                {
                    if( c.max_scale <= 0.0f )
                    {
                        continue;
                    }
                    const float radius = c.radius + grown_reach * c.max_scale + sway;
                    const float x = c.center.x - eye.x;
                    const float y = c.center.y - eye.y;
                    const float z = c.center.z - eye.z;
                    const float range = max_distance + radius;
                    bool outside = x * x + y * y + z * z > range * range;
                    for( u32 p = 0; p < plane_count && !outside; ++p )
                    {
                        const glm::vec4& plane = used[ p ];
                        outside = plane.x * c.center.x + plane.y * c.center.y + plane.z * c.center.z + plane.w < -radius;
                    }
                    if( outside )
                    {
                        continue;
                    }
                    if( c.first != end )
                    {
                        flush();
                        first = c.first;
                    }
                    end = c.first + c.count;
                }
                flush();
            }
            return jobs;
        }

        // カリングの結果(視点ごとに、組の表・可視リスト・引数が並ぶ)
        struct foliage_culled
        {
            rg_buffer instances;
            rg_buffer kinds;
            rg_buffer draws;
            rg_buffer buckets;
            rg_buffer visible;
            rg_buffer arguments;
            rg_buffer materials;
            explicit operator bool() const noexcept { return static_cast<bool>( arguments ); }
        };

        // 描くときの値
        struct draw_params
        {
            u32 view = 0;                        // カリングの視点の番号
            bool shadow = false;                 // 影(b1 の view_projection はカスケード。影を落とさない種類は描かない)
            rhi::pipeline_handle opaque;         // 不透明のサブメッシュのパイプライン
            rhi::pipeline_handle masked;         // 葉の板(透かし・両面)のパイプライン
            float color_variation = 0.0f;
            float time = 0.0f;
            float previous_time = 0.0f;
            float wind = 0.0f;
            glm::vec2 wind_direction = { 1.0f, 0.0f };
            // b1(影のパスは view_projection、GBuffer のパスは地形の覆い。覆いのバッファは無ければ無効で、番号は execute で入れる)
            shader::foliage_frame frame{ .view_projection = glm::mat4( 1.0f ),
                                         .shade_cover = shader::invalid_index,
                                         .moss_cover = shader::invalid_index,
                                         .heights = shader::invalid_index };
            rg_buffer shade_cover;
            rg_buffer moss_cover;
            rg_buffer heights;   // 地形の高さ(ground_follow の種類に使う。地形が無ければ無効)

            // パスで読むバッファ(無効なものは除く)
            void read( rg_builder& builder ) const
            {
                for( const rg_buffer buffer : { shade_cover, moss_cover, heights } )
                {
                    if( buffer )
                    {
                        builder.read( buffer );
                    }
                }
            }
        };

        // 遠くの木を大きくする値(foliage_look::far_grow。描くときとカリングで同じ)
        template <class Frame>
        void set_far_grow( Frame& frame, const foliage_look& look )
        {
            frame.far_grow = std::max( look.far_grow, 0.0f );
            frame.grow_start = std::max( look.grow_start, 0.0f );
            frame.grow_end = std::max( look.grow_end, frame.grow_start + 1.0f );
        }

        // 風の強さ(描くときとカリングで同じ)
        float wind_of( const foliage_look& look ) { return std::clamp( look.wind, 0.0f, 1.0f ); }

        // カリングの定数のうち、メインのカメラと影で同じもの(視点 views は呼ぶ側が入れる)
        shader::foliage_cull_frame cull_frame_of( const render_view& view, const foliage_look& look )
        {
            shader::foliage_cull_frame frame{};
            frame.lod_camera = view.camera.position;
            frame.lod_band = std::clamp( look.lod_band, 0.0f, 0.9f );
            set_far_grow( frame, look );
            frame.wind = wind_of( look );
            return frame;
        }

        // 風と色の値(ビューの時刻と foliage_look から)
        draw_params look_params( const render_view& view, const foliage_look& look )
        {
            draw_params p;
            p.color_variation = std::clamp( look.color_variation, 0.0f, 1.0f );
            p.time = static_cast<float>( view.time );
            p.previous_time = p.time - view.delta_time;
            p.wind = wind_of( look );
            p.wind_direction = glm::length( look.wind_direction ) > 1e-4f ? glm::normalize( look.wind_direction ) : glm::vec2( 1.0f, 0.0f );
            p.frame.lod_camera = view.camera.position;
            set_far_grow( p.frame, look );
            return p;
        }

        // カリングの 3 つの compute と、描く間接描画のシグネチャ(ne.foliage・ne.foliage_shadows がそれぞれ持つ)
        class foliage_culler
        {
        public:
            static result<foliage_culler> create( const feature_context& context )
            {
                foliage_culler c;
                for( auto [ name, out ] : { std::pair{ "ne.foliage_count.cs", &c.m_count }, std::pair{ "ne.foliage_prefix.cs", &c.m_prefix },
                                            std::pair{ "ne.foliage_write.cs", &c.m_write } } )
                {
                    auto pipeline = context.create_compute_pipeline( name );
                    if( !pipeline )
                    {
                        return pipeline.error();
                    }
                    *out = std::move( pipeline ).value();
                }
                const rhi::indirect_argument arguments[] = {
                    { rhi::indirect_argument_type::constants, 0, 1 },   // shader::foliage_draw_constants::draw_id
                    { rhi::indirect_argument_type::draw_indexed },
                };
                rhi::command_signature_desc desc;
                desc.arguments = arguments;
                desc.stride = sizeof( shader::foliage_arguments );
                desc.debug_name = "ne.foliage.signature";
                auto signature = rhi::adopt( context.device, context.device.create_command_signature( desc ) );
                if( !signature )
                {
                    return signature.error();
                }
                c.m_signature = std::move( signature ).value();
                return c;
            }

            // pyramid: 隠れた物を捨てるための、一番奥の深度のピラミッド(メインのカメラだけ。無効なら調べない)
            foliage_culled cull( render_graph& graph, std::string_view name, gpu_foliage& foliage, const foliage_tables& tables,
                                 const shader::foliage_cull_frame& frame, u32 view_count, rg_texture pyramid ) const
            {
                const u32 count = foliage.count();
                const rg_buffer instances = foliage.import( graph );
                std::vector<shader::foliage_job> jobs = make_jobs( foliage.chunks(), tables, frame, view_count );
                const u32 job_count = static_cast<u32>( jobs.size() );
                const shader::foliage_cull_constants constants{ .instances = shader::invalid_index,
                                                                .instance_count = count,
                                                                .kinds = shader::invalid_index,
                                                                .kind_count = static_cast<u32>( tables.kinds.size() ),
                                                                .draws = shader::invalid_index,
                                                                .draw_count = static_cast<u32>( tables.draws.size() ),
                                                                .bucket_count = tables.bucket_count,
                                                                .view_count = view_count,
                                                                .visible_stride = count * 2,   // 1 本は 1 つの視点に 2 つまで
                                                                .jobs = shader::invalid_index,
                                                                .job_count = job_count,
                                                                .pyramid = shader::invalid_index };

                // 1. 種類の表を取り込み、組の表を 0 にし、仕事を送る
                struct table_data
                {
                    rg_buffer kinds;
                    rg_buffer draws;
                    rg_buffer materials;
                    rg_buffer buckets;
                    rg_buffer jobs;
                };
                table_data uploaded;
                uploaded.kinds = graph.import_buffer( graph.arena().join( { name, ".kinds" } ), tables.kinds_buffer.get() );
                uploaded.draws = graph.import_buffer( graph.arena().join( { name, ".draws" } ), tables.draws_buffer.get() );
                uploaded.materials = graph.import_buffer( graph.arena().join( { name, ".materials" } ), tables.materials_buffer.get() );
                // 大きさは 2 倍ずつ(仕事の数はカメラの動きで毎フレーム変わる。グラフがバッファを使い回せるように)
                const u64 job_bytes = std::bit_ceil( std::max<u64>( job_count, 1024 ) ) * sizeof( shader::foliage_job );
                const u64 bucket_bytes = u64( tables.bucket_count ) * view_count * 3 * sizeof( u32 );
                const table_data cleared = graph
                                       .add_pass<table_data>(
                                           graph.arena().join( { name, ".clear" } ), queue_type::graphics,
                                           [ & ]( rg_builder& builder, table_data& d ) {
                                               d.buckets = builder.write( builder.create_buffer( graph.arena().join( { name, ".buckets" } ), { std::max<u64>( bucket_bytes, 4 ) } ),
                                                                          rg_access::copy_dest );
                                               d.jobs = builder.write( builder.create_buffer( graph.arena().join( { name, ".jobs" } ), { job_bytes } ),
                                                                       rg_access::copy_dest );
                                           },
                                           [ zeros = std::vector<u32>( bucket_bytes / 4 ), jobs = std::move( jobs ) ]( const table_data& d, rg_context& context ) {
                                               context.commands().update_buffer( context.buffer( d.buckets ), 0, std::as_bytes( std::span( zeros ) ) );
                                               if( !jobs.empty() )
                                               {
                                                   context.commands().update_buffer( context.buffer( d.jobs ), 0, std::as_bytes( std::span( jobs ) ) );
                                               }
                                           } );
                uploaded.buckets = cleared.buckets;
                uploaded.jobs = cleared.jobs;

                // 2. 数える → 3. 先頭と引数 → 4. 可視リストに書く
                struct cull_data
                {
                    rg_buffer instances;
                    rg_buffer kinds;
                    rg_buffer draws;
                    rg_buffer buckets;
                    rg_buffer visible;
                    rg_buffer arguments;
                    rg_buffer jobs;
                    rg_texture pyramid;
                };
                // 1 本ずつ調べるパス(数える・書く)が読むもの
                const auto read_tests = [ & ]( rg_builder& builder, cull_data& d ) {
                    d.instances = builder.read( instances );
                    d.kinds = builder.read( uploaded.kinds );
                    d.draws = builder.read( uploaded.draws );
                    d.jobs = builder.read( uploaded.jobs );
                    if( pyramid )
                    {
                        d.pyramid = builder.read( pyramid );
                    }
                };
                const auto bind = [ constants ]( const cull_data& d, rg_context& context ) {
                    shader::foliage_cull_constants bound = constants;
                    bound.instances = context.bindless( d.instances );
                    bound.kinds = context.bindless( d.kinds );
                    bound.draws = context.bindless( d.draws );
                    bound.jobs = d.jobs ? context.bindless( d.jobs ) : shader::invalid_index;
                    bound.pyramid = d.pyramid ? context.bindless( d.pyramid ) : shader::invalid_index;
                    return bound;
                };
                cull_data counted = graph.add_pass<cull_data>(
                    graph.arena().join( { name, ".count" } ), queue_type::graphics,
                    [ & ]( rg_builder& builder, cull_data& d ) {
                        read_tests( builder, d );
                        d.buckets = builder.write( uploaded.buckets );
                    },
                    [ pipeline = m_count.get(), bind, frame, job_count ]( const cull_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        const rhi::buffer_handle uavs[] = { context.buffer( d.buckets ) };
                        commands.set_pipeline( pipeline );
                        commands.set_constants( bind( d, context ) );
                        commands.set_constant_buffer( frame );
                        commands.set_unordered_access( uavs );
                        dispatch_jobs( commands, job_count );
                    } );
                const u64 visible_bytes = std::max<u64>( u64( constants.visible_stride ) * view_count * sizeof( u32 ), 4 );
                const u64 argument_bytes = u64( tables.draws.size() ) * view_count * sizeof( shader::foliage_arguments );
                cull_data prefixed = graph.add_pass<cull_data>(
                    graph.arena().join( { name, ".prefix" } ), queue_type::graphics,
                    [ & ]( rg_builder& builder, cull_data& d ) {
                        d.instances = builder.read( instances );
                        d.kinds = builder.read( uploaded.kinds );
                        d.draws = builder.read( uploaded.draws );
                        d.buckets = builder.write( counted.buckets );
                        d.visible = builder.write( builder.create_buffer( graph.arena().join( { name, ".visible" } ), { visible_bytes } ) );   // 書くのは次のパス
                        d.arguments = builder.write( builder.create_buffer( graph.arena().join( { name, ".arguments" } ), { argument_bytes } ) );
                    },
                    [ pipeline = m_prefix.get(), bind, frame ]( const cull_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        const rhi::buffer_handle uavs[] = { context.buffer( d.buckets ), context.buffer( d.visible ), context.buffer( d.arguments ) };
                        commands.set_pipeline( pipeline );
                        commands.set_constants( bind( d, context ) );
                        commands.set_constant_buffer( frame );
                        commands.set_unordered_access( uavs );
                        commands.dispatch( 1 );
                    } );
                cull_data written = graph.add_pass<cull_data>(
                    graph.arena().join( { name, ".write" } ), queue_type::graphics,
                    [ & ]( rg_builder& builder, cull_data& d ) {
                        read_tests( builder, d );
                        d.buckets = builder.write( prefixed.buckets );
                        d.visible = builder.write( prefixed.visible );
                    },
                    [ pipeline = m_write.get(), bind, frame, job_count ]( const cull_data& d, rg_context& context ) {
                        rhi::command_context& commands = context.commands();
                        const rhi::buffer_handle uavs[] = { context.buffer( d.buckets ), context.buffer( d.visible ) };
                        commands.set_pipeline( pipeline );
                        commands.set_constants( bind( d, context ) );
                        commands.set_constant_buffer( frame );
                        commands.set_unordered_access( uavs );
                        dispatch_jobs( commands, job_count );
                    } );
                return { .instances = instances,
                         .kinds = uploaded.kinds,
                         .draws = uploaded.draws,
                         .buckets = written.buckets,
                         .visible = written.visible,
                         .arguments = prefixed.arguments,
                         .materials = uploaded.materials };
            }

            // 描くパスの setup で呼ぶ
            static void read( rg_builder& builder, const foliage_culled& culled )
            {
                builder.read( culled.instances );
                builder.read( culled.kinds );
                builder.read( culled.draws );
                builder.read( culled.buckets );
                builder.read( culled.visible );
                builder.read( culled.materials );
                builder.read( culled.arguments, rg_access::indirect_argument );
            }

            // 描くパスの execute で呼ぶ。不透明のパイプライン、葉の板のパイプラインの順に置き(置くたびにルート定数と b1 も置き直す)、
            // 描くものの範囲ごとにインデックスバッファを置いて ExecuteIndirect する
            void draw( rg_context& context, const foliage_culled& culled, const foliage_tables& tables, const draw_params& params ) const
            {
                rhi::command_context& commands = context.commands();
                const shader::foliage_draw_constants constants{ .draw_id = 0,
                                                                .instances = context.bindless( culled.instances ),
                                                                .draws = context.bindless( culled.draws ),
                                                                .buckets = context.bindless( culled.buckets ),
                                                                .visible = context.bindless( culled.visible ),
                                                                .materials = context.bindless( culled.materials ),
                                                                .bucket_offset = params.view * tables.bucket_count,
                                                                .color_variation = params.color_variation,
                                                                .time = params.time,
                                                                .previous_time = params.previous_time,
                                                                .wind_direction = params.wind_direction,
                                                                .wind = params.wind,
                                                                .kinds = context.bindless( culled.kinds ) };
                shader::foliage_frame frame = params.frame;
                if( params.shade_cover )
                {
                    frame.shade_cover = context.bindless( params.shade_cover );
                }
                if( params.moss_cover )
                {
                    frame.moss_cover = context.bindless( params.moss_cover );
                }
                if( params.heights )
                {
                    frame.heights = context.bindless( params.heights );
                }
                const u32 draw_count = static_cast<u32>( tables.draws.size() );
                for( const bool masked : { false, true } )
                {
                    bool bound = false;
                    for( const foliage_tables::draw_range& range : tables.ranges )
                    {
                        if( range.masked != masked || ( params.shadow && !range.shadows ) )
                        {
                            continue;
                        }
                        if( !bound )
                        {
                            commands.set_pipeline( masked ? params.masked : params.opaque );
                            commands.set_constants( constants );
                            commands.set_constant_buffer( frame );
                            bound = true;
                        }
                        commands.set_index_buffer( range.indices );
                        commands.execute_indirect( m_signature.get(), range.draw_count, context.buffer( culled.arguments ),
                                                   u64( params.view * draw_count + range.first_draw ) * sizeof( shader::foliage_arguments ) );
                    }
                }
            }

        private:
            static void dispatch_jobs( rhi::command_context& commands, u32 job_count )
            {
                if( job_count > 0 )
                {
                    commands.dispatch( std::min<u32>( job_count, shader::foliage_max_groups_x ), rhi::group_count( job_count, shader::foliage_max_groups_x ) );
                }
            }

            rhi::unique_pipeline m_count;
            rhi::unique_pipeline m_prefix;
            rhi::unique_pipeline m_write;
            rhi::unique_handle<rhi::command_signature_handle> m_signature;
        };

        shader::foliage_cull_view cull_view_of( const math::frustum& frustum )
        {
            shader::foliage_cull_view v{};
            for( u32 i = 0; i < 6; ++i )
            {
                v.planes[ i ] = frustum.planes[ i ];
                v.receivers[ i ] = glm::vec4( 0.0f, 0.0f, 0.0f, 1.0f );   // 使わない
            }
            return v;
        }

        // lod_selection::from() と同じ(画面の高さの半分 × 投影の倍率 ÷ 許す画素数)
        float lod_factor_of( const render_view& view )
        {
            const float projection = std::abs( view.camera.unjittered_projection[ 1 ][ 1 ] );
            return projection * static_cast<float>( view.height ) * 0.5f / std::max( view.parameters.get<render::lod_settings>().pixel_error, 1e-3f );
        }

        // 地形の覆い(森の中の暗さと苔。foliage_look::shade_cover・moss_cover)を取り込み、b1 の値を入れる。地形が無ければ使わない
        void ground_covers( render_graph& graph, const render_view& view, const foliage_look& look, draw_params& params )
        {
            const terrain_view* source = view.parameters.find<terrain_view>();
            if( source == nullptr || source->terrain == nullptr )
            {
                return;
            }
            const auto import = [ & ]( i32 index ) {
                return index >= 0 && static_cast<u32>( index ) < max_covers ? source->terrain->import_cover( graph, static_cast<u32>( index ) ) : rg_buffer{};
            };
            params.shade_cover = import( look.shade_cover );
            params.moss_cover = import( look.moss_cover );
            const cell_paint_desc& cells = source->terrain->cell_grid();
            params.frame.cells_x = cells.cells_x;
            params.frame.cells_z = cells.cells_z;
            params.frame.cell_origin = cells.origin;
            params.frame.cell_size = std::max( cells.cell_size, 1e-3f );
            params.frame.shade = std::clamp( look.shade, 0.0f, 1.0f );
            params.frame.moss_color = look.moss_color;
            params.frame.moss_height = std::max( look.moss_height, 0.0f );
            detail::fill_overlay( params.frame.overlay, source->overlay );
        }

        // 地形の高さ(foliage_kind::ground_follow の種類を地面に沿わせる)を取り込み、b1 の値を入れる。地形が無ければ使わない
        void ground_heights( render_graph& graph, const render_view& view, draw_params& params )
        {
            const terrain_view* source = view.parameters.find<terrain_view>();
            if( source == nullptr || source->terrain == nullptr || source->terrain->empty() )
            {
                return;
            }
            gpu_terrain& gpu = *source->terrain;
            params.heights = gpu.import( graph );
            params.frame.samples_x = gpu.samples_x();
            params.frame.samples_z = gpu.samples_z();
            params.frame.spacing = std::max( gpu.desc().spacing, 1e-3f );
            params.frame.height_origin = gpu.desc().origin;
        }

        i32 forced_lod_of( const render_view& view )
        {
            return view.parameters.get<render::lod_settings>().forced;
        }

        // -----------------------------------------------------------------------------------------
        // ne.foliage: GBuffer に描き足す
        // -----------------------------------------------------------------------------------------
        class foliage_feature_impl final : public render_feature
        {
        public:
            // 組ごとに 不透明・葉の板 のパイプライン
            struct pipelines
            {
                rhi::unique_pipeline opaque;
                rhi::unique_pipeline masked;   // 葉の板: 裏も描き、アルファで抜く
            };

            foliage_feature_impl( rhi::device& device, foliage_culler culler, depth_pyramid pyramid, pipelines depth, pipelines gbuffer, pipelines gbuffer_equal )
                : m_device( device ), m_culler( std::move( culler ) ), m_pyramid( std::move( pyramid ) ), m_depth( std::move( depth ) ), m_gbuffer( std::move( gbuffer ) ),
                  m_gbuffer_equal( std::move( gbuffer_equal ) )
            {
            }

            // occlusion: 先に描いた深度(地形と、シーンの建物など)に隠れた物を捨てる(既定でオン。切れば画面の外と遠い物だけ捨てる)
            void parameters( parameter_list& list ) override
            {
                list.add( "depth_prepass", m_depth_prepass );
                list.add( "occlusion", m_occlusion );
            }

            // デプスプリパス(foliage.depth): GBuffer と同じ頂点シェーダーで深度だけを書く(ディザと葉の板のアルファで抜く)
            void build_depth( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                m_prepared.reset();
                const rg_texture depth = blackboard.find( slots::scene_depth );
                if( !m_depth_prepass || !depth || !prepare( graph, view, depth ) )
                {
                    return;
                }
                const prepared_draws& p = *m_prepared;
                add_draw_pass( graph, "foliage.depth", p, with( p.params, m_depth ), {}, depth, false );
                blackboard.set( slots::scene_depth, depth );
                m_prepassed = true;
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const bool prepassed = std::exchange( m_prepassed, false );
                const slot_targets targets = find_targets( graph, blackboard, "ne.foliage" );
                if( !targets )
                {
                    m_prepared.reset();
                    return;
                }
                if( !m_prepared && !prepare( graph, view, targets.depth ) )
                {
                    return;
                }
                const prepared_draws p = *m_prepared;
                m_prepared.reset();
                // プリパスを描いたなら深度が等しいピクセルだけ(深度は書かない)
                add_draw_pass( graph, "foliage.gbuffer", p, with( p.params, prepassed ? m_gbuffer_equal : m_gbuffer ), targets.colors, targets.depth, prepassed );
                publish_targets( blackboard, targets );
            }

        private:
            // 選んだ物(build_depth() と build() で同じものを描く)
            struct prepared_draws
            {
                std::shared_ptr<const foliage_tables> tables;
                foliage_culled culled;
                draw_params params;
            };

            // depth: ここまでに描いた深度(隠れているかを調べる)
            bool prepare( render_graph& graph, const render_view& view, rg_texture depth )
            {
                const foliage_view* source = find_foliage( view );
                if( source == nullptr )
                {
                    return false;
                }
                std::shared_ptr<const foliage_tables> tables = m_tables.get( m_device, *source, lod_factor_of( view ), forced_lod_of( view ) );
                if( !tables )
                {
                    return false;
                }
                shader::foliage_cull_frame frame = cull_frame_of( view, source->look );
                frame.views[ 0 ] = cull_view_of( math::extract_frustum( view.camera.view_projection ) );
                const rg_texture pyramid = m_occlusion ? m_pyramid.add( graph, depth, "foliage.occlusion", depth_pyramid::keep::farthest ) : rg_texture{};
                const foliage_culled culled = m_culler.cull( graph, "foliage", *source->foliage, *tables, frame, 1, pyramid );
                draw_params params = look_params( view, source->look );
                ground_covers( graph, view, source->look, params );
                ground_heights( graph, view, params );
                m_prepared = prepared_draws{ .tables = std::move( tables ), .culled = culled, .params = params };
                return true;
            }

            static draw_params with( draw_params params, const pipelines& set )
            {
                params.opaque = set.opaque.get();
                params.masked = set.masked.get();
                return params;
            }

            void add_draw_pass( render_graph& graph, std::string_view name, const prepared_draws& p, const draw_params& params,
                                std::span<const rg_texture> colors, rg_texture depth, bool read_only_depth )
            {
                struct pass_data
                {
                };
                graph.add_pass<pass_data>(
                    name, queue_type::graphics,
                    [ & ]( rg_builder& builder, pass_data& ) {
                        foliage_culler::read( builder, p.culled );
                        params.read( builder );
                        for( const rg_texture target : colors )
                        {
                            builder.color_target( target, rhi::load_op::load );
                        }
                        builder.depth_target( depth, { .load = rhi::load_op::load, .read_only = read_only_depth } );
                    },
                    [ this, culled = p.culled, tables = p.tables, params ]( const pass_data&, rg_context& context ) {
                        m_culler.draw( context, culled, *tables, params );
                    } );
            }

            rhi::device& m_device;
            foliage_culler m_culler;
            depth_pyramid m_pyramid;
            table_cache m_tables{ "ne.foliage" };
            pipelines m_depth;           // プリパス(深度だけ)
            pipelines m_gbuffer;         // プリパスなし(深度も書く)
            pipelines m_gbuffer_equal;   // プリパスの後(深度が等しいピクセルだけ。深度は書かない)
            std::optional<prepared_draws> m_prepared;
            bool m_prepassed = false;
            bool m_depth_prepass = true;
            bool m_occlusion = true;
        };

        // -----------------------------------------------------------------------------------------
        // ne.foliage_shadows: 平行光源のカスケードに描き足す
        // -----------------------------------------------------------------------------------------
        class foliage_shadows_feature_impl final : public render_feature
        {
        public:
            foliage_shadows_feature_impl( rhi::device& device, foliage_culler culler, graphics_shaders opaque, graphics_shaders masked )
                : m_device( device ), m_culler( std::move( culler ) ), m_shaders{ std::move( opaque ), std::move( masked ) }
            {
            }

            void build( render_graph& graph, rg_blackboard& blackboard, const render_view& view ) override
            {
                const foliage_view* source = find_foliage( view );
                const directional_shadow_views* views = blackboard.find( slots::directional_shadow_views );
                const rg_texture map = blackboard.find( slots::directional_shadow );
                if( source == nullptr || !source->look.shadows || views == nullptr || !map || views->set.count == 0 )
                {
                    return;
                }
                if( !update_pipelines( graph, *views ) )
                {
                    return;
                }
                const std::shared_ptr<const foliage_tables> tables = m_tables.get( m_device, *source, lod_factor_of( view ), forced_lod_of( view ) );
                if( !tables )
                {
                    return;
                }
                const u32 count = std::min<u32>( views->set.count, shader::foliage_max_views );
                const u32 offset = view.parameters.get<render::lod_settings>().shadow_offset;
                shader::foliage_cull_frame frame = cull_frame_of( view, source->look );
                for( u32 i = 0; i < count; ++i )
                {
                    math::frustum frustum = math::extract_frustum( views->set.cascades[ i ].view_projection );
                    frustum.planes[ 4 ] = { 0.0f, 0.0f, 0.0f, 1.0f };   // 光源の手前の物も影を落とす(深度クリップなしで押し込む)
                    frame.views[ i ] = cull_view_of( frustum );
                    frame.views[ i ].shadow = 1;
                    std::ranges::copy( views->set.cascades[ i ].receivers, std::begin( frame.views[ i ].receivers ) );
                    frame.views[ i ].lod_offset = offset;
                }
                const foliage_culled culled = m_culler.cull( graph, "foliage_shadow", *source->foliage, *tables, frame, count, {} );
                draw_params base = look_params( view, source->look );
                base.shadow = true;
                base.color_variation = 0.0f;
                base.opaque = m_pipelines[ 0 ].get();
                base.masked = m_pipelines[ 1 ].get();
                ground_heights( graph, view, base );

                struct pass_data
                {
                };
                for( u32 i = 0; i < count; ++i )
                {
                    graph.add_pass<pass_data>(
                        std::format( "foliage.shadow{}", i ), queue_type::graphics,
                        [ & ]( rg_builder& builder, pass_data& ) {
                            foliage_culler::read( builder, culled );
                            base.read( builder );
                            builder.depth_target( map, { .load = rhi::load_op::load, .array_slice = i } );
                        },
                        [ this, culled, tables, params = cascade_params( base, i, views->set.cascades[ i ].view_projection ) ]( const pass_data&, rg_context& context ) {
                            m_culler.draw( context, culled, *tables, params );
                        } );
                }
                blackboard.set( slots::directional_shadow, map );
            }

        private:
            static draw_params cascade_params( draw_params params, u32 cascade, const glm::mat4& view_projection )
            {
                params.view = cascade;
                params.frame.view_projection = view_projection;
                return params;
            }

            // 深度バイアスは ne.directional_shadows と同じにする(変わったら作り直す)。不透明と葉の板(アルファで抜く)の 2 つ
            bool update_pipelines( render_graph& graph, const directional_shadow_views& views )
            {
                if( m_pipelines[ 0 ] && m_depth_bias == views.depth_bias && m_slope_scaled_depth_bias == views.slope_scaled_depth_bias )
                {
                    return true;
                }
                for( std::size_t i = 0; i < m_pipelines.size(); ++i )
                {
                    auto created = m_shaders[ i ].create_pipeline( m_device, { .depth_format = rhi::format::d32_float,
                                                                               .cull = rhi::cull_mode::none,
                                                                               .depth_test = true,
                                                                               .depth_write = true,
                                                                               .depth_clip = false,
                                                                               .depth_bias = views.depth_bias,
                                                                               .slope_scaled_depth_bias = views.slope_scaled_depth_bias,
                                                                               .debug_name = i == 0 ? "ne.foliage_shadows" : "ne.foliage_shadows_mask" } );
                    if( !created )
                    {
                        graph.error( created.error().message );
                        return false;
                    }
                    m_pipelines[ i ] = std::move( created ).value();
                }
                m_depth_bias = views.depth_bias;
                m_slope_scaled_depth_bias = views.slope_scaled_depth_bias;
                return true;
            }

            rhi::device& m_device;
            foliage_culler m_culler;
            table_cache m_tables{ "ne.foliage_shadows" };
            std::array<graphics_shaders, 2> m_shaders;   // 不透明、葉の板
            std::array<rhi::unique_pipeline, 2> m_pipelines;
            i32 m_depth_bias = 0;
            float m_slope_scaled_depth_bias = 0.0f;
        };

        result<std::unique_ptr<render_feature>> create_foliage( const feature_context& context )
        {
            auto culler = foliage_culler::create( context );
            if( !culler )
            {
                return culler.error();
            }
            // 不透明は表だけ、葉の板は裏も描く。プリパスと GBuffer は同じ頂点シェーダー(深度が同じ値になり、等しいかで比べられる)
            const auto make = [ & ]( std::string_view opaque_ps, std::string_view masked_ps, rhi::graphics_pipeline_desc desc,
                                     std::string_view name ) -> result<foliage_feature_impl::pipelines> {
                desc.cull = rhi::cull_mode::back;
                const std::string opaque_name( name );
                desc.debug_name = opaque_name.c_str();
                auto opaque = context.create_graphics_pipeline( "ne.foliage.vs", opaque_ps, desc );
                if( !opaque )
                {
                    return opaque.error();
                }
                desc.cull = rhi::cull_mode::none;   // 葉の板は裏からも見える
                const std::string masked_name = opaque_name + "_mask";
                desc.debug_name = masked_name.c_str();
                auto masked = context.create_graphics_pipeline( "ne.foliage.vs", masked_ps, desc );
                if( !masked )
                {
                    return masked.error();
                }
                return foliage_feature_impl::pipelines{ std::move( opaque ).value(), std::move( masked ).value() };
            };
            auto depth = make( "ne.foliage_depth.ps", "ne.foliage_depth_mask.ps",
                               { .depth_format = rhi::format::d32_float, .depth_test = true, .depth_write = true }, "ne.foliage_depth" );
            if( !depth )
            {
                return depth.error();
            }
            rhi::graphics_pipeline_desc desc{ .depth_format = rhi::format::d32_float, .depth_test = true, .depth_write = true };
            std::ranges::copy( detail::gbuffer_formats, desc.render_target_formats.begin() );
            auto gbuffer = make( "ne.foliage.ps", "ne.foliage_mask.ps", desc, "ne.foliage" );
            if( !gbuffer )
            {
                return gbuffer.error();
            }
            desc.depth_compare = rhi::compare_op::equal;
            desc.depth_write = false;
            auto gbuffer_equal = make( "ne.foliage.ps", "ne.foliage_mask.ps", desc, "ne.foliage_equal" );
            if( !gbuffer_equal )
            {
                return gbuffer_equal.error();
            }
            auto pyramid = depth_pyramid::create( context );
            if( !pyramid )
            {
                return pyramid.error();
            }
            return std::make_unique<foliage_feature_impl>( context.device, std::move( culler ).value(), std::move( pyramid ).value(), std::move( depth ).value(), std::move( gbuffer ).value(),
                                                           std::move( gbuffer_equal ).value() );
        }

        result<std::unique_ptr<render_feature>> create_foliage_shadows( const feature_context& context )
        {
            auto culler = foliage_culler::create( context );
            if( !culler )
            {
                return culler.error();
            }
            auto opaque = context.load_graphics_shaders( "ne.foliage_shadow.vs" );
            if( !opaque )
            {
                return opaque.error();
            }
            auto masked = context.load_graphics_shaders( "ne.foliage_shadow_mask.vs", "ne.foliage_shadow_mask.ps" );
            if( !masked )
            {
                return masked.error();
            }
            return std::make_unique<foliage_shadows_feature_impl>( context.device, std::move( culler ).value(), std::move( opaque ).value(),
                                                                   std::move( masked ).value() );
        }
    }

    const render::feature_type foliage_feature{ "ne.foliage", &create_foliage, { render::render_phase::opaque } };
    const render::feature_type foliage_shadows_feature{ "ne.foliage_shadows", &create_foliage_shadows, { render::render_phase::after_opaque } };
}
