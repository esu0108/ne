#include "ne/app/runtime.h"

#include "ne/app/gpu_work.h"
#include "ne/app/sub_windows.h"

#include "ne/asset/asset_database.h"
#include "ne/job/job.h"
#include "ne/core/log.h"
#include "ne/platform/gamepad.h"
#include "ne/platform/platform.h"
#include "ne/render/gpu_scene.h"
#include "ne/render/gpu_texture.h"
#include "ne/render/indirect_renderer.h"
#include "ne/render/material_assets.h"
#include "ne/render/mesh_assets.h"
#include "ne/render/render_pipeline.h"
#include "ne/render/renderer.h"
#include "ne/render/shared_resources.h"
#include "ne/rhi/swap_chain.h"
#include "ne/scene/component_registry.h"
#include "ne/scene/debug_draw.h"
#include "ne/scene/frame_schedule.h"
#include "ne/scene/scene.h"
#include "ne/scene/scene_file.h"

#include <algorithm>
#include <format>
#include <memory>
#include <optional>

namespace ne::app
{
    namespace
    {
        // 作れたら out に入れる。失敗ならそのエラー
        template <class T>
        result<void> take( result<std::unique_ptr<T>> created, std::unique_ptr<T>& out )
        {
            if( !created )
            {
                return created.error();
            }
            out = std::move( created ).value();
            return {};
        }
    }

    // メンバーの順が作る順(破棄は逆順)
    struct runtime::parts
    {
        std::unique_ptr<job::scheduler> jobs;
        std::unique_ptr<rhi::device> device;
        std::optional<asset::asset_database> assets;
        std::filesystem::path shader_directory;
        std::unique_ptr<platform::window> window;
        std::unique_ptr<platform::gamepad_service> gamepads;   // ウィンドウより先に壊す(起こす先にしている)
        std::unique_ptr<rhi::swap_chain> swap_chain;
        std::optional<render::texture_assets> textures;
        std::optional<render::mesh_assets> meshes;
        std::optional<render::material_assets> materials;
        std::optional<scene::scene_assets> prefabs;   // プレハブ(シーンのファイル。ゲームスレッドで使う)
        std::optional<render::gpu_scene> gpu_scene;
        std::unique_ptr<render::indirect_renderer> indirect;
        render::feature_registry features;   // パイプラインが参照する(機能の追加と置き換え)
        // 全部のパイプラインの機能が共有するリソース(BRDF の表など。作り直したパイプラインも同じものを使う)
        std::shared_ptr<render::shared_resources> shared = std::make_shared<render::shared_resources>();
        std::unique_ptr<render::render_pipeline> pipeline;
        std::optional<render::renderer> renderer;
        struct view_slot
        {
            std::unique_ptr<render::render_pipeline> pipeline;
            std::unique_ptr<render::renderer> renderer;
        };
        std::vector<view_slot> views;   // テクスチャに描くビュー(runtime_desc::view_pipelines)
        app::gpu_work work;             // 描画スレッドの外から頼む GPU の作業(app::run() のフレームで記録する)
        sub_windows windows;            // ツールウィンドウ(メインのウィンドウより先に壊す。描くツールは app::run() が終わるときに捨ててある)
        scene::component_registry components;   // メッシュを読む関数が meshes を、モジュールが登録した関数がモジュールを参照する
        // モジュール(作るのはシーンの後。シーンより前に宣言してあるので、破棄ではシーンが先に消えてアセットへの参照を手放す)
        std::vector<std::pair<const module_type*, std::unique_ptr<runtime_module>>> modules;
        scene::debug_draw debug;
        std::optional<scene::scene> scene;
        std::optional<scene::simulation> simulation;
        scene::frame_schedule schedule;
        frame_pacing pacing;
        gpu_timing measurement;
        asset_reloader* reloader = nullptr;
        audio::audio_device* audio_output = nullptr;   // runtime_desc::audio_output(持たない)

        result<void> create_foundation( const runtime_desc& desc );   // ジョブ、デバイス、アセットの一覧
        result<void> create_output( const runtime_desc& desc );       // ウィンドウ、スワップチェーン
        result<void> create_rendering( const runtime_desc& desc );    // アセットの置き場、常駐描画シーン、間接描画、パイプライン、renderer
        void register_components();                                   // scene のコンポーネントと、メッシュ・プレハブを読む関数
        result<void> create_modules( runtime& rt, const runtime_desc& desc );
        render::feature_context make_feature_context() const { return { *device, shader_directory, jobs.get(), shared }; }

        ~parts()
        {
            for( auto& [ type, module ] : modules )   // シーンにつないだもの(物理の世界など)はシーンより先に
            {
                module->release_scene();
            }
            if( device )
            {
                device->wait_idle();   // GPU が使い終えてからリソースを破棄する
            }
            // 描画の機能(パイプラインと、ビューの状態を持つ renderer)は、モジュールのアセットの参照を持つ(ne.light_probes の
            // ライトプローブのインデックス・ブリックの置き場など)。メンバーの並びではモジュールより後に壊れるので、ここで先に壊す
            views.clear();
            windows.release_rendering();
            renderer.reset();
            pipeline.reset();
        }
    };

    runtime::runtime() : m_parts( std::make_unique<parts>() ) {}

    runtime::~runtime() = default;

    result<std::unique_ptr<runtime>> runtime::create( const runtime_desc& desc )
    {
        if( auto initialized = platform::initialize(); !initialized )
        {
            return initialized.error();
        }
        std::unique_ptr<runtime> created( new runtime() );
        parts& p = *created->m_parts;
        for( auto stage : { &parts::create_foundation, &parts::create_output, &parts::create_rendering } )
        {
            if( auto made = ( p.*stage )( desc ); !made )
            {
                return made.error();
            }
        }
        p.scene.emplace();
        p.simulation.emplace( desc.simulation );
        p.pacing = desc.pacing;
        p.pacing.settle_frames = std::max( p.pacing.settle_frames, 1u );
        p.measurement = desc.measurement;
        p.measurement.samples = std::max( p.measurement.samples, 1u );
        p.audio_output = desc.audio_output;
        p.register_components();
        if( auto made = p.create_modules( *created, desc ); !made )
        {
            return made.error();
        }
        return created;
    }

    result<void> runtime::parts::create_foundation( const runtime_desc& desc )
    {
        if( auto made = take( job::scheduler::create( { .worker_threads = desc.worker_threads, .external_threads = 2 } ), jobs ); !made )   // ゲームと描画のスレッド
        {
            return made;
        }
        if( auto made = take( rhi::device::create( desc.device ), device ); !made )
        {
            return made;
        }
        const std::filesystem::path exe_dir = platform::executable_directory();
        if( desc.assets )
        {
            auto database = asset::asset_database::load( desc.asset_directory.empty() ? exe_dir / "assets" : desc.asset_directory );
            if( !database )
            {
                return database.error();
            }
            assets.emplace( std::move( database ).value() );
        }
        else
        {
            assets.emplace();
        }
        shader_directory = desc.shader_directory.empty() ? exe_dir / "shaders" : desc.shader_directory;
        return {};
    }

    result<void> runtime::parts::create_output( const runtime_desc& desc )
    {
        platform::window_desc hidden = desc.window;
        hidden.visible = false;   // 最初の絵を Present してから出す(app::run()。作った直後の白い画面を見せない)
        if( auto made = take( platform::window::create( hidden ), window ); !made )
        {
            return made;
        }
        if( desc.gamepad.enabled )
        {
            if( auto pads = platform::gamepad_service::create( desc.gamepad ) )
            {
                gamepads = std::move( pads ).value();
                gamepads->set_wake_window( window.get() );   // 押したら眠っているフレームのループを起こす
            }
            else
            {
                log_warning( "ゲームパッドを使えません: {}", pads.error().message );
            }
        }
        return take( device->create_swap_chain( { .window = window->native_handle(),
                                                  .width = window->width(),
                                                  .height = window->height(),
                                                  .vsync = desc.vsync,
                                                  .debug_name = desc.window.title } ),
                     swap_chain );
    }

    void runtime::parts::register_components()
    {
        scene::register_components( components );
        components.types().asset_loader<render::gpu_mesh>( [ this ]( const guid& id ) { return meshes->load( id ); } );
        components.types().asset_loader<render::gpu_material>( [ this ]( const guid& id ) { return materials->load( id ); } );
        components.types().asset_loader<scene::scene_document>( [ this ]( const guid& id ) { return prefabs->load( id ); } );
    }

    result<void> runtime::parts::create_modules( runtime& rt, const runtime_desc& desc )
    {
        for( const module_type* type : desc.modules )
        {
            NE_ASSERT( type && type->create );
            if( std::ranges::any_of( modules, [ & ]( const auto& added ) { return added.first == type; } ) )
            {
                continue;   // 同じモジュールは 1 つだけ
            }
            auto made = type->create( rt );
            if( !made )
            {
                return make_error( std::format( "モジュール {} を作れません: {}", type->name, made.error().message ) );
            }
            modules.emplace_back( type, std::move( made ).value() );
        }
        return {};
    }

    result<void> runtime::parts::create_rendering( const runtime_desc& desc )
    {
        textures.emplace( *device, *assets, *jobs );
        meshes.emplace( *device, *assets, *jobs );
        materials.emplace( *assets, *jobs, *textures );
        prefabs.emplace( *assets, *jobs );
        gpu_scene.emplace( *device, [ this ]( const guid& id ) { return materials->load( id ); } );   // メッシュの既定のマテリアル
        if( auto made = take( render::indirect_renderer::create( *device, shader_directory ), indirect ); !made )
        {
            return made;
        }
        if( desc.features )   // 使う機能だけを登録する(登録しない機能のコードは実行ファイルに入らない)
        {
            desc.features( features );
        }
        auto pipeline_desc = render::render_pipeline_desc::parse( desc.pipeline );
        if( !pipeline_desc )
        {
            return make_error( std::format( "レンダーパイプラインの定義: {}", pipeline_desc.error().message ) );
        }
        if( auto made = take( render::render_pipeline::create( pipeline_desc.value(), features, make_feature_context() ), pipeline ); !made )
        {
            return made;
        }
        renderer.emplace( *device );
        for( std::size_t i = 0; i < desc.view_pipelines.size(); ++i )
        {
            auto view_desc = render::render_pipeline_desc::parse( desc.view_pipelines[ i ] );
            if( !view_desc )
            {
                return make_error( std::format( "ビュー {} のレンダーパイプラインの定義: {}", i, view_desc.error().message ) );
            }
            view_slot slot;
            if( auto made = take( render::render_pipeline::create( view_desc.value(), features, make_feature_context() ), slot.pipeline ); !made )
            {
                return made;
            }
            slot.renderer = std::make_unique<render::renderer>( *device );
            views.push_back( std::move( slot ) );
        }
        return {};
    }

    job::scheduler& runtime::jobs() noexcept { return *m_parts->jobs; }
    rhi::device& runtime::device() noexcept { return *m_parts->device; }
    platform::window& runtime::window() noexcept { return *m_parts->window; }
    sub_windows& runtime::windows() noexcept { return m_parts->windows; }
    gpu_work& runtime::gpu_work() noexcept { return m_parts->work; }
    rhi::swap_chain& runtime::swap_chain() noexcept { return *m_parts->swap_chain; }
    const asset::asset_database& runtime::assets() const noexcept { return *m_parts->assets; }
    render::texture_assets& runtime::textures() noexcept { return *m_parts->textures; }
    render::mesh_assets& runtime::meshes() noexcept { return *m_parts->meshes; }
    render::material_assets& runtime::materials() noexcept { return *m_parts->materials; }
    render::gpu_scene& runtime::gpu_scene() noexcept { return *m_parts->gpu_scene; }
    render::indirect_renderer& runtime::indirect() noexcept { return *m_parts->indirect; }
    render::render_pipeline& runtime::pipeline() noexcept { return *m_parts->pipeline; }
    render::renderer& runtime::renderer() noexcept { return *m_parts->renderer; }
    u32 runtime::view_pipeline_count() const noexcept { return static_cast<u32>( m_parts->views.size() ); }
    render::render_pipeline& runtime::view_pipeline( u32 index ) noexcept { return *m_parts->views[ index ].pipeline; }
    render::renderer& runtime::view_renderer( u32 index ) noexcept { return *m_parts->views[ index ].renderer; }
    const render::feature_registry& runtime::features() const noexcept { return m_parts->features; }

    result<void> runtime::rebuild_pipeline( u32 index, std::string_view text )
    {
        parts& p = *m_parts;
        if( index != swap_chain_pipeline && index >= p.views.size() )
        {
            return make_error( std::format( "パイプライン {} はありません", index ) );
        }
        auto desc = render::render_pipeline_desc::parse( text );
        if( !desc )
        {
            return make_error( std::format( "レンダーパイプラインの定義: {}", desc.error().message ) );
        }
        auto made = render::render_pipeline::create( desc.value(), p.features, p.make_feature_context() );
        if( !made )
        {
            return made.error();
        }
        p.device->wait_idle();   // 前のパイプラインの機能のリソースを GPU が使い終えてから捨てる
        if( index == swap_chain_pipeline )
        {
            p.pipeline = std::move( made.value() );
            p.renderer->reset_history();
        }
        else
        {
            p.views[ index ].pipeline = std::move( made.value() );
            p.views[ index ].renderer->reset_history();
        }
        return {};
    }
    scene::scene& runtime::scene() noexcept { return *m_parts->scene; }
    scene::simulation& runtime::simulation() noexcept { return *m_parts->simulation; }
    const frame_pacing& runtime::pacing() const noexcept { return m_parts->pacing; }
    const gpu_timing& runtime::measurement() const noexcept { return m_parts->measurement; }
    scene::frame_schedule& runtime::schedule() noexcept { return m_parts->schedule; }
    scene::component_registry& runtime::components() noexcept { return m_parts->components; }
    scene::debug_draw& runtime::debug_draw() noexcept { return m_parts->debug; }
    scene::scene_assets& runtime::prefabs() noexcept { return *m_parts->prefabs; }
    const std::filesystem::path& runtime::shader_directory() const noexcept { return m_parts->shader_directory; }
    audio::audio_device* runtime::audio_output() const noexcept { return m_parts->audio_output; }

    runtime_module* runtime::find_module( const module_type& type ) noexcept
    {
        for( const auto& [ added_type, added ] : m_parts->modules )
        {
            if( added_type == &type )
            {
                return added.get();
            }
        }
        return nullptr;
    }

    void runtime::clear_scene()
    {
        m_parts->scene->registry().clear();
        for( auto& [ type, entry ] : m_parts->modules )
        {
            entry->clear_scene();
        }
    }

    void runtime::for_each_module( function_ref<void( runtime_module& )> fn )
    {
        for( const auto& added : m_parts->modules )
        {
            fn( *added.second );
        }
    }

    result<const asset::asset_entry*> runtime::find_asset( std::string_view source ) const
    {
        if( const asset::asset_entry* entry = m_parts->assets->find_by_source( source ) )
        {
            return entry;
        }
        return make_error( std::format( "アセットが見つかりません: {}", source ) );
    }

    asset_reloader* runtime::reloader() const noexcept { return m_parts->reloader; }

    platform::gamepad_service* runtime::gamepads() noexcept { return m_parts->gamepads.get(); }

    void runtime::set_reloader( asset_reloader* next ) noexcept { m_parts->reloader = next; }
    asset::asset_database& runtime::editable_assets() noexcept { return *m_parts->assets; }
}
