// ne.irradiance_volume: 読み終わったボリュームを GPU に置いてスロット irradiance_volumes に書き、ne.lighting がそれを読む。
// ボリュームが無い・読み終わっていなければ書かない。GPU のリソースは値(serial)ごとに作り、読み直した値は作り直す

#include "renderer_fixture.h"

#include "ne/asset/memory_assets.h"

#include "interop/lighting.h"

#include <algorithm>
#include <cstring>
#include <set>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;

namespace
{
    constexpr std::string_view volume_pipeline = R"(
prepare      scene_upload ne.scene_upload
opaque       opaque       ne.gbuffer
after_opaque volume       ne.irradiance_volume
lighting     lighting     ne.lighting
output       output       ne.output
)";

    // ne.lighting のフレームの定数の irradiance_volumes(無ければ invalid_index)
    u32 lighting_volumes( const test::fake_device& fake_rhi )
    {
        const auto found = fake_rhi.last_constant_buffers.find( "ne.lighting.cs" );
        REQUIRE( found != fake_rhi.last_constant_buffers.end() );
        REQUIRE( found->second.size() >= sizeof( shader::lighting_frame ) );
        shader::lighting_frame frame;
        std::memcpy( &frame, found->second.data(), sizeof( frame ) );
        return frame.irradiance_volumes;
    }

    // 読み直しのように、同じスロット(同じアドレス・同じ GUID)の値を入れ替えられるストレージ
    class reloadable_volumes final : public asset::asset_storage<irradiance_volume_data>
    {
    public:
        ~reloadable_volumes() { collect( [ this ]( u32 index ) { reset_value( index ); } ); }

        irradiance_volume_asset add( irradiance_volume_data loaded )
        {
            const u32 index = allocate_slot( guid{ 1, 2 } );
            irradiance_volume_asset reference = make_reference( index );
            set_value( index, std::move( loaded ) );
            return reference;
        }

        void reload( const irradiance_volume_asset& volume, irradiance_volume_data loaded ) { set_value( volume.index(), std::move( loaded ) ); }
    };

    irradiance_volume_data small_volume()
    {
        irradiance_volume_data data;
        data.layout = place_irradiance_volume( { .size = glm::vec3( 8.0f ), .coarse_spacing = 2.0f, .fine_spacing = 2.0f }, {} );
        data.probes.assign( data.layout.bricks.size() * asset::irradiance_volume_format::brick_probe_count, asset::irradiance_volume_format::probe{} );
        return data;
    }

    // 今あるアトラスの 1 枚目のテクスチャの番号
    std::set<u32> atlases( const test::fake_device& fake_rhi )
    {
        std::set<u32> found;
        for( const auto& [ texture, record ] : fake_rhi.textures )
        {
            if( record.name == "ne.irradiance_volume.atlas0" )
            {
                found.insert( texture );
            }
        }
        return found;
    }
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.irradiance_volume: 読み終わったボリュームだけをスロットに書き、ne.lighting が読む" )
{
    const auto p = create_pipeline( volume_pipeline );
    render( *p );
    CHECK( lighting_volumes( fake ) == shader::invalid_index );   // ボリュームが無い

    asset::memory_assets<irradiance_volume_data> store;
    irradiance_volume_data data;
    data.layout = place_irradiance_volume( { .size = glm::vec3( 8.0f ), .coarse_spacing = 2.0f, .fine_spacing = 2.0f }, {} );
    data.probes.assign( data.layout.bricks.size() * asset::irradiance_volume_format::brick_probe_count, asset::irradiance_volume_format::probe{} );
    irradiance = irradiance_volumes{ .volumes = { store.add( std::move( data ) ) } };
    render( *p );
    CHECK( lighting_volumes( fake ) != shader::invalid_index );

    irradiance = irradiance_volumes{ .volumes = { irradiance_volume_asset{} } };   // 値が無い
    render( *p );
    CHECK( lighting_volumes( fake ) == shader::invalid_index );
}

TEST_CASE_FIXTURE( renderer_fixture, "ne.irradiance_volume: 同じ値は GPU に 1 回だけ置き、同じ GUID・同じアドレスに読み直した値は置き直す" )
{
    const auto p = create_pipeline( volume_pipeline );
    reloadable_volumes store;
    const irradiance_volume_asset volume = store.add( small_volume() );
    irradiance = irradiance_volumes{ .volumes = { volume } };
    render( *p );
    const std::set<u32> first = atlases( fake );
    render( *p );
    CHECK( first.size() == 1 );
    CHECK( atlases( fake ) == first );   // 作り直さない

    const irradiance_volume_data* before = volume.get();
    store.reload( volume, small_volume() );
    REQUIRE( volume.get() == before );   // 同じアドレス
    render( *p );
    const std::set<u32> second = atlases( fake );
    CHECK( std::ranges::any_of( second, [ & ]( u32 texture ) { return !first.contains( texture ); } ) );   // 新しく作った
    CHECK( lighting_volumes( fake ) != shader::invalid_index );
    irradiance.reset();   // store より先に放す
}
