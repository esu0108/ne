#include "nav_tool.h"

#include "ne/asset/extensions.h"
#include "ne/asset/meta_file.h"
#include "ne/core/file.h"
#include "ne/nav/components.h"
#include "ne/nav/crowd.h"
#include "ne/nav/debug_draw.h"
#include "ne/nav/scene_input.h"
#include "ne/scene/components.h"
#include "ne/scene/hierarchy.h"

#include "asset_files.h"
#include "asset_path.h"

#include <format>
#include <system_error>

namespace ne::editor
{
    nav_tool::nav_tool( nav_tool_desc desc ) : m_desc( std::move( desc ) ) {}
    nav_tool::~nav_tool() = default;

    bool nav_tool::available() const { return m_desc.components.find( "nav_mesh_settings" ) != nullptr; }

    entt::entity nav_tool::settings_entity() const
    {
        const auto view = m_desc.registry.view<const nav::nav_mesh_settings>();
        return view.empty() ? entt::entity( entt::null ) : view.front();
    }

    const nav::nav_mesh* nav_tool::mesh() const
    {
        if( const nav::nav_mesh* playing = m_desc.runtime_mesh ? m_desc.runtime_mesh() : nullptr )
        {
            return playing;
        }
        return m_baked ? &*m_baked : nav::baked_nav_mesh( m_desc.registry );
    }

    result<nav_bake_report> nav_tool::bake( const std::filesystem::path& scene_file )
    {
        if( !available() )
        {
            return make_error( "ゲームが app::nav_module を使っていません(runtime_desc::modules に足すと NavMesh を焼けます)" );
        }
        nav_bake_report report;
        report.file = std::filesystem::path( scene_file ).replace_extension( asset::extensions::navmesh );
        const std::string source = asset_path::of_file( m_desc.source_root, report.file );
        if( source.empty() )
        {
            return make_error( "シーンを元のアセットのフォルダに保存してから焼いてください" );
        }

        // 作り方とエージェントはシーンの nav_mesh_settings(無ければ既定)
        entt::registry& registry = m_desc.registry;
        const entt::entity holder = settings_entity();
        const nav::nav_mesh_settings settings = holder != entt::null ? registry.get<nav::nav_mesh_settings>( holder ) : nav::nav_mesh_settings{};
        const nav::build_input input = nav::collect_build_input( registry, m_desc.assets, &report.warnings );
        auto built = nav::build_nav_mesh( input, settings.agent, settings.build, &m_desc.jobs, &report.stats );
        if( !built )
        {
            return built.error();
        }
        const std::vector<std::byte> bytes = built->write();
        if( auto written = write_file_atomically( report.file, bytes ); !written )
        {
            return written.error();
        }

        // 同じファイルを焼き直すなら前の GUID のまま(シーンの baked はそのまま指せる)
        const std::filesystem::path meta_path = asset::meta_path_for( report.file );
        std::error_code ec;
        guid id;
        if( std::filesystem::exists( meta_path, ec ) )
        {
            auto meta = asset::meta_file::load( meta_path );
            if( !meta )
            {
                return meta.error();
            }
            id = meta->id();
        }
        else
        {
            auto entry = write_new_meta( report.file, source );
            if( !entry )
            {
                return make_error( std::format( "メタファイルを書けません: {}", source ) );
            }
            id = entry->id;
        }
        m_pending = id;
        if( m_desc.cook )
        {
            m_desc.cook( source );
        }

        if( holder == entt::null )   // 焼いたものを指す所を作る
        {
            const entt::entity e = registry.create();
            registry.emplace<scene::entity_name>( e, "NavMesh" );
            registry.emplace<scene::transform>( e );
            registry.emplace<nav::nav_mesh_settings>( e );
            (void)scene::move_to_index( registry, e, ~0u );   // ルートの最後
        }
        m_baked = std::move( built ).value();
        find_path();
        return report;
    }

    void nav_tool::assets_cooked( std::span<const asset::asset_entry> cooked )
    {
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
            const reflect::type_info* type = m_desc.components.types().find<asset::asset<nav::nav_mesh>>();
            const entt::entity holder = settings_entity();
            if( type != nullptr && type->asset_load && holder != entt::null )
            {
                m_desc.registry.patch<nav::nav_mesh_settings>( holder, [ & ]( nav::nav_mesh_settings& s ) { type->asset_load( &s.baked, entry.id ); } );
            }
            return;
        }
    }

    void nav_tool::set_testing_path( bool test_running )
    {
        m_testing = test_running;
        if( !test_running )
        {
            m_from.reset();
            m_to.reset();
            m_path = {};
        }
    }

    void nav_tool::find_path()
    {
        m_path = {};
        const nav::nav_mesh* current = mesh();
        if( current != nullptr && m_from && m_to )
        {
            m_path = nav::nav_query( *current ).find_path( *m_from, *m_to );
        }
    }

    bool nav_tool::update( const platform::input_state& input, const ui::world_camera& camera, bool pointer )
    {
        if( !m_testing || !pointer || !input.pressed( platform::mouse_button::left ) || input.down( platform::key::alt ) )
        {
            return false;   // Alt+左ドラッグはカメラを回す
        }
        const nav::nav_mesh* current = mesh();
        const ui::ray r = camera.ray_at( input.cursor );
        if( const std::optional<glm::vec3> hit = current != nullptr ? current->intersect( r.origin, r.direction ) : std::nullopt )
        {
            const entt::entity agent = m_desc.selected != nullptr ? m_desc.selected->entity() : entt::entity( entt::null );
            if( agent != entt::null && m_desc.registry.valid( agent ) && m_desc.registry.all_of<nav::nav_agent>( agent ) )
            {
                nav::set_destination( m_desc.registry, agent, *hit );   // 選んでいるエージェントの目的地
                m_from.reset();
                m_to = *hit;
                m_path = {};
                return true;
            }
            if( !m_from || m_to )
            {
                m_from = *hit;
                m_to.reset();
            }
            else
            {
                m_to = *hit;
            }
            find_path();
        }
        return true;   // 経路を試している間は、左クリックで選ばない
    }

    void nav_tool::draw( scene::debug_draw& lines )
    {
        const nav::nav_mesh* current = mesh();
        if( m_shown && current != nullptr )
        {
            nav::draw_nav_mesh( *current, lines );
        }
        if( m_shown )   // シーンの off-mesh link(焼く前のものも)
        {
            nav::draw_nav_links( nav::collect_links( m_desc.registry ), lines );
        }
        if( m_agents_shown )
        {
            nav::draw_nav_agents( m_desc.registry, current != nullptr ? current->agent().radius : nav::agent_type{}.radius, lines );
            nav::draw_nav_obstacles( m_desc.registry, lines );
        }
        if( !m_testing )
        {
            return;
        }
        const scene::debug_style marker{ .color = glm::vec4( 1.0f, 0.9f, 0.2f, 1.0f ), .depth_test = false, .width = 3.0f };
        for( const std::optional<glm::vec3>& p : { m_from, m_to } )
        {
            if( p )
            {
                lines.circle( *p + glm::vec3( 0.0f, 0.1f, 0.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ), 0.35f, marker );
            }
        }
        nav::draw_nav_path( m_path, lines, m_path.complete ? glm::vec4( 1.0f, 0.9f, 0.2f, 1.0f ) : glm::vec4( 1.0f, 0.4f, 0.2f, 1.0f ) );
    }
}
