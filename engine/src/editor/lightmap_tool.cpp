#include "lightmap_tool.h"

#include "ne/app/irradiance_volume_module.h"
#include "ne/app/lightmap_module.h"
#include "ne/asset/extensions.h"
#include "ne/asset/lightmap_file.h"
#include "ne/asset/mesh_format.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"
#include "ne/render/gpu_mesh.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include "asset_files.h"
#include "asset_path.h"

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <format>
#include <span>
#include <unordered_set>

namespace ne::editor
{
    namespace
    {
        namespace lmf = asset::lightmap_format;

        // ページの 1 辺(4 の倍数。ne.lightmaps と .nlmap の範囲)
        u32 page_resolution_of( const scene::lightmaps& settings )
        {
            return std::clamp( settings.page_resolution / 4 * 4, 4u, lmf::max_resolution );
        }

        // 割り当てを各エンティティに書き、外れた物のものは消す(ベイクの間に消えたエンティティは飛ばす)
        void assign( entt::registry& registry, std::span<const app::lightmap_target> targets )
        {
            std::unordered_set<entt::entity> assigned;
            for( const app::lightmap_target& t : targets )
            {
                if( !registry.valid( t.entity ) )
                {
                    continue;
                }
                registry.emplace_or_replace<scene::lightmap_instance>( t.entity,
                                                                       scene::lightmap_instance{ .page = t.placement.page, .scale_offset = t.placement.scale_offset } );
                assigned.insert( t.entity );
            }
            std::vector<entt::entity> stale;
            for( const entt::entity e : registry.view<scene::lightmap_instance>() )
            {
                if( !assigned.contains( e ) )
                {
                    stale.push_back( e );
                }
            }
            for( const entt::entity e : stale )
            {
                registry.remove<scene::lightmap_instance>( e );
            }
        }
    }

    lightmap_tool::lightmap_tool( lightmap_tool_desc desc ) : m_desc( std::move( desc ) ) {}

    bool lightmap_tool::available() const
    {
        return m_desc.components.find( "lightmaps" ) != nullptr || m_desc.components.find( "irradiance_volume" ) != nullptr;
    }

    std::optional<float> lightmap_tool::progress() const noexcept
    {
        return baking() ? std::optional<float>( m_progress ) : std::nullopt;
    }

    entt::entity lightmap_tool::settings_entity() const
    {
        const auto view = m_desc.registry.view<const scene::lightmaps>();
        return view.empty() ? entt::entity( entt::null ) : view.front();
    }

    std::vector<lightmap_tool::volume_bake> lightmap_tool::plan_volumes( const std::filesystem::path& scene_file ) const
    {
        std::vector<volume_bake> out;
        if( m_desc.components.find( "irradiance_volume" ) == nullptr )
        {
            return out;
        }
        const entt::registry& registry = m_desc.registry;
        // 静的な物の範囲(読み込んだメッシュの AABB をワールドの箱に)
        std::vector<math::box> statics;
        for( const auto [ entity, renderer, world ] : registry.view<const scene::mesh_renderer, const scene::world_transform>().each() )
        {
            const render::gpu_mesh* mesh = renderer.static_object ? renderer.mesh.get() : nullptr;
            if( mesh == nullptr )
            {
                continue;
            }
            const math::box local{ glm::make_vec3( mesh->bounds.aabb_min ), glm::make_vec3( mesh->bounds.aabb_max ) };
            statics.push_back( math::transform_box( world.matrix(), local ) );
        }
        u32 first = 0;
        for( const auto [ entity, volume, world ] : registry.view<const scene::irradiance_volume, const scene::world_transform>().each() )
        {
            if( !volume.enabled )
            {
                continue;
            }
            volume_bake bake{ .entity = entity, .file = {}, .layout = {}, .world = world.matrix(), .probes = {}, .first = first };
            bake.file = std::filesystem::path( scene_file )
                            .replace_filename( utf8_to_path( std::format( "{}_irradiance{}", path_to_utf8( scene_file.stem() ), out.size() ) ) )
                            .replace_extension( asset::extensions::irradiance_volume );
            bake.layout = render::place_irradiance_volume( app::irradiance_volume_shape_of( volume, bake.world ), statics );
            bake.probes = render::irradiance_probe_set_of( bake.layout, bake.world );
            first += static_cast<u32>( bake.probes.positions.size() );
            out.push_back( std::move( bake ) );
        }
        return out;
    }

    result<lightmap_bake_plan> lightmap_tool::start( const std::filesystem::path& scene_file )
    {
        if( !available() )
        {
            return make_error( "ゲームが app::lightmap_module も app::irradiance_volume_module も使っていません(runtime_desc::modules に足すとベイクできます)" );
        }
        lightmap_bake_plan plan;
        plan.file = std::filesystem::path( scene_file ).replace_extension( asset::extensions::lightmaps );
        if( asset_path::of_file( m_desc.source_root, plan.file ).empty() )
        {
            return make_error( "シーンを元のアセットのフォルダに保存してからベイクしてください" );
        }

        entt::registry& registry = m_desc.registry;
        const bool uses_lightmaps = m_desc.components.find( "lightmaps" ) != nullptr;
        entt::entity holder = uses_lightmaps ? settings_entity() : entt::entity( entt::null );
        const scene::lightmaps settings = holder != entt::null ? registry.get<scene::lightmaps>( holder ) : scene::lightmaps{};
        const app::lightmap_layout layout = uses_lightmaps ? app::plan_lightmaps( registry, settings ) : app::lightmap_layout{};
        if( layout.loading > 0 )
        {
            return make_error( std::format( "メッシュを {} 個読み込んでいます。読み終えてからベイクしてください", layout.loading ) );
        }
        std::vector<volume_bake> volumes = plan_volumes( scene_file );
        if( layout.targets.empty() && volumes.empty() )
        {
            return make_error( "ライトマップを使う物も照度のボリュームもありません(mesh_renderer の static_object と、メッシュのメタファイルの lightmap_uv = auto)" );
        }
        if( layout.page_count > lmf::max_pages )
        {
            return make_error( std::format( "ページが {} 枚になります({} 枚まで)。texels_per_meter を小さくするか page_resolution を大きくしてください",
                                            layout.page_count, lmf::max_pages ) );
        }

        cancel();
        if( holder == entt::null && !layout.targets.empty() )   // 設定と結果を持つ所を作る
        {
            holder = registry.create();
            registry.emplace<scene::entity_name>( holder, "Lightmaps" );
            registry.emplace<scene::transform>( holder );
            registry.emplace<scene::lightmaps>( holder, settings );
            (void)scene::move_to_index( registry, holder, ~0u );   // ルートの最後
        }

        m_bake = { .request = m_next++, .page_resolution = page_resolution_of( settings ), .page_count = layout.page_count, .targets = {} };
        for( const app::lightmap_target& t : layout.targets )
        {
            m_bake.targets.push_back( { .mesh = registry.get<scene::mesh_renderer>( t.entity ).mesh,
                                        .world = registry.get<scene::world_transform>( t.entity ).matrix(),
                                        .page = t.placement.page,
                                        .scale_offset = t.placement.scale_offset } );
        }
        m_layout = layout.targets;   // 書くのは変換し終えてから(assets_cooked())
        m_file = plan.file;
        m_pages.assign( layout.page_count, std::nullopt );
        for( const volume_bake& v : volumes )
        {
            m_bake.probes.insert( m_bake.probes.end(), v.probes.positions.begin(), v.probes.positions.end() );
        }
        m_volumes = std::move( volumes );
        m_probe_sh.assign( m_bake.probes.size(), shader::sh_l1::zero() );
        m_probe_back.assign( m_bake.probes.size(), 1.0f );
        m_progress = 0.0f;
        m_silent = 0;
        m_waiting = 0;
        plan.targets = static_cast<u32>( layout.targets.size() );
        plan.pages = layout.page_count;
        plan.resolution = m_bake.page_resolution;
        plan.volumes = static_cast<u32>( m_volumes.size() );
        plan.probes = static_cast<u32>( m_bake.probes.size() );
        return plan;
    }

    void lightmap_tool::cancel()
    {
        m_bake = {};
        m_pages.clear();
        m_layout.clear();
        m_volumes.clear();
        m_probe_sh.clear();
        m_probe_back.clear();
    }

    void lightmap_tool::fail( std::string_view message )
    {
        log_error( "ライトマップをベイクできません: {}", message );
        cancel();
    }

    bool lightmap_tool::update( std::span<const app::render_result> rendered, render::view_parameters& parameters )
    {
        if( !baking() )
        {
            return false;
        }
        bool received = false;
        for( const app::render_result& r : rendered )
        {
            const render::lightmap_bake_results* results = r.frame_outputs.find<render::lightmap_bake_results>();
            if( results == nullptr )
            {
                continue;
            }
            for( const render::lightmap_bake_result& baked : results->results )
            {
                if( baked.request == m_bake.request && baking() )
                {
                    received = true;
                    receive( baked );
                }
            }
        }
        if( !baking() )
        {
            return false;   // 終わった・失敗した
        }
        m_silent = received ? 0 : m_silent + 1;
        if( m_silent > m_desc.max_silent_frames )
        {
            fail( "結果が届きません(シーンのパネルを出し、ゲームのパイプラインに ne.lightmaps を入れてください)" );
            return false;
        }
        if( m_waiting > m_desc.max_waiting_frames )
        {
            fail( "加速構造がそろいません(ゲームのパイプラインに ne.scene_raytracing を入れてください)" );
            return false;
        }
        parameters.set( m_bake );
        return true;
    }

    void lightmap_tool::receive( const render::lightmap_bake_result& r )
    {
        switch( r.state )
        {
        case render::lightmap_bake_state::failed:
            fail( r.error );
            return;
        case render::lightmap_bake_state::waiting:
            ++m_waiting;
            break;
        case render::lightmap_bake_state::baking:
        case render::lightmap_bake_state::finished:
            m_waiting = 0;
            break;
        }
        m_progress = r.progress;
        if( r.values && r.values->page < m_pages.size() )
        {
            m_pages[ r.values->page ] = *r.values;
        }
        if( r.probes && std::size_t( r.probes->first ) + r.probes->sh.size() <= m_probe_sh.size() && r.probes->back_ratio.size() == r.probes->sh.size() )
        {
            std::ranges::copy( r.probes->sh, m_probe_sh.begin() + r.probes->first );
            std::ranges::copy( r.probes->back_ratio, m_probe_back.begin() + r.probes->first );
        }
        if( r.state == render::lightmap_bake_state::finished )
        {
            if( auto saved = save(); !saved )
            {
                fail( saved.error().message );
                return;
            }
            cancel();
        }
    }

    result<void> lightmap_tool::save()
    {
        if( !m_pages.empty() )
        {
            if( auto saved = save_lightmaps(); !saved )
            {
                return saved;
            }
        }
        const float inside_ratio = render::lightmap_bake_settings{}.inside_ratio;
        for( volume_bake& v : m_volumes )
        {
            const std::size_t count = v.probes.positions.size();
            render::irradiance_volume_data data = render::finish_irradiance_volume(
                std::move( v.layout ), v.world, v.probes, std::span( m_probe_sh ).subspan( v.first, count ), std::span( m_probe_back ).subspan( v.first, count ),
                inside_ratio );
            const std::vector<std::byte> bytes = render::write_irradiance_volume( data );   // GUID は ne_cook がメタファイルのものに
            const std::string source = asset_path::of_file( m_desc.source_root, v.file );
            auto written = write_baked_source( v.file, source, bytes );
            if( !written )
            {
                return written.error();
            }
            m_pending_volumes.emplace_back( v.entity, written.value() );
            if( m_desc.cook && !m_desc.cook( source ) )
            {
                log_warning( "照度のボリュームの変換を頼めませんでした: {}(次のビルドで変換されます)", source );
            }
            log_info( "照度のボリュームをベイクしました: {}(ブリック {} 個、プローブ {} 個)", path_to_utf8( v.file.filename() ), data.layout.bricks.size(), count );
        }
        return {};
    }

    result<void> lightmap_tool::save_lightmaps()
    {
        std::vector<std::byte> color;
        std::vector<std::byte> direction;
        for( std::size_t page = 0; page < m_pages.size(); ++page )
        {
            const std::optional<render::lightmap_page_values>& values = m_pages[ page ];
            if( !values || values->resolution != m_bake.page_resolution ||
                values->color.size() != lmf::color_page_bytes( m_bake.page_resolution ) ||
                values->direction.size() != lmf::direction_page_bytes( m_bake.page_resolution, lmf::direction_encoding::rgba8 ) )
            {
                return make_error( std::format( "ページ {} の値が届いていません", page ) );
            }
            color.insert( color.end(), values->color.begin(), values->color.end() );
            direction.insert( direction.end(), values->direction.begin(), values->direction.end() );
        }
        const lmf::lightmap_info info{ .page_count = static_cast<u32>( m_pages.size() ),
                                       .resolution = m_bake.page_resolution,
                                       .direction = lmf::direction_encoding::rgba8,
                                       .reserved = 0 };
        const std::vector<std::byte> bytes = asset::write_lightmap_file( info, color, direction, guid{} );   // GUID は ne_cook がメタファイルのものに
        const std::string source = asset_path::of_file( m_desc.source_root, m_file );
        auto written = write_baked_source( m_file, source, bytes );   // ベイクし直すなら前の GUID のまま(シーンの data はそのまま指せる)
        if( !written )
        {
            return written.error();
        }
        m_pending = written.value();
        m_pending_layout = std::move( m_layout );
        if( m_desc.cook && !m_desc.cook( source ) )
        {
            log_warning( "ライトマップの変換を頼めませんでした: {}(次のビルドで変換されます)", source );
        }
        log_info( "ライトマップをベイクしました: {}(ページ {} 枚、{}×{})", path_to_utf8( m_file.filename() ), info.page_count, info.resolution,
                  info.resolution );
        return {};
    }

    void lightmap_tool::assets_cooked( std::span<const asset::asset_entry> cooked )
    {
        const reflect::type_info* volume_type = m_desc.components.types().find<asset::asset<render::irradiance_volume_data>>();
        for( const asset::asset_entry& entry : cooked )
        {
            const auto pending = std::ranges::find( m_pending_volumes, entry.id, &std::pair<entt::entity, guid>::second );
            if( pending == m_pending_volumes.end() )
            {
                continue;
            }
            const entt::entity volume = pending->first;
            m_pending_volumes.erase( pending );
            if( volume_type != nullptr && volume_type->asset_load && m_desc.registry.valid( volume ) &&
                m_desc.registry.all_of<scene::irradiance_volume>( volume ) )
            {
                m_desc.registry.patch<scene::irradiance_volume>( volume, [ & ]( scene::irradiance_volume& v ) { volume_type->asset_load( &v.data, entry.id ); } );
            }
        }
        if( m_pending == guid{} )
        {
            return;
        }
        for( const asset::asset_entry& entry : cooked )
        {
            if( entry.id != m_pending )
            {
                continue;
            }
            m_pending = {};
            assign( m_desc.registry, m_pending_layout );
            m_pending_layout.clear();
            const reflect::type_info* type = m_desc.components.types().find<asset::asset<render::gpu_lightmap>>();
            const entt::entity holder = settings_entity();
            if( type != nullptr && type->asset_load && holder != entt::null )
            {
                m_desc.registry.patch<scene::lightmaps>( holder, [ & ]( scene::lightmaps& s ) { type->asset_load( &s.data, entry.id ); } );
            }
            return;
        }
    }
}
