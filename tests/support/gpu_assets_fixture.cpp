#include "support/gpu_assets_fixture.h"

#include "support/fake_rhi.h"

#include <thread>

namespace ne::test
{
    gpu_assets_fixture::gpu_assets_fixture( u32 worker_threads )
        : jobs( job::scheduler::create( { .worker_threads = worker_threads } ).value() ), device( create_fake_device() )
    {
    }

    gpu_assets_fixture::~gpu_assets_fixture()
    {
        materials.reset();
        meshes.reset();
        textures.reset();
    }

    void gpu_assets_fixture::load()
    {
        folder.finish();
        database = asset::asset_database::load( folder.path() ).value();
        textures = std::make_unique<render::texture_assets>( *device, database, *jobs );
        meshes = std::make_unique<render::mesh_assets>( *device, database, *jobs );
        materials = std::make_unique<render::material_assets>( database, *jobs, *textures );
    }

    void gpu_assets_fixture::update_until_loaded()
    {
        do
        {
            meshes->update();
            materials->update();
            textures->update();
            materials->sync_textures();
            std::this_thread::yield();
        } while( meshes->loading_count() > 0 || materials->loading_count() > 0 || textures->loading_count() > 0 );
        meshes->update();
        materials->update();
        textures->update();
        materials->sync_textures();
    }
}
