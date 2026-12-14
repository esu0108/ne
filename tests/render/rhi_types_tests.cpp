// rhi の「どれか1つ」を表す型(resource_ref、resource_barrier、unordered_access_view、color_attachment)。
// 作り方ごとに正しい種類になり、ほかの種類は空として読めること。

#include "support/fake_rhi.h"

#include "ne/rhi/command_context.h"
#include "ne/rhi/device.h"
#include "ne/rhi/swap_chain.h"

#include <doctest/doctest.h>

#include <memory>
#include <type_traits>

using namespace ne;
using namespace ne::rhi;

namespace
{
    // visit で種類の名前を返す
    const char* kind_of( const resource_ref& ref )
    {
        return ref.visit( []( const auto& v ) {
            using type = std::decay_t<decltype( v )>;
            if constexpr( std::is_same_v<type, buffer_handle> )
            {
                return "buffer";
            }
            else if constexpr( std::is_same_v<type, texture_handle> )
            {
                return "texture";
            }
            else if constexpr( std::is_same_v<type, swap_chain*> )
            {
                return "back_buffer";
            }
            else
            {
                return "empty";
            }
        } );
    }
}

TEST_CASE( "resource_ref: 作った種類だけが読め、ほかの種類は空。空と無効なハンドルは false" )
{
    std::unique_ptr<device> owner = test::create_fake_device();
    const buffer_handle buffer = owner->create_buffer( { .size = 256 } ).value();
    const texture_handle texture = owner->create_texture( { .width = 4, .height = 4, .texture_format = format::r8g8b8a8_unorm } ).value();
    std::unique_ptr<swap_chain> chain = owner->create_swap_chain( { .width = 8, .height = 8 } ).value();

    const resource_ref empty;
    CHECK( !empty );
    CHECK( kind_of( empty ) == std::string( "empty" ) );
    CHECK( !resource_ref( buffer_handle{} ) );   // 無効なハンドル

    const resource_ref b( buffer );
    CHECK( b );
    CHECK( kind_of( b ) == std::string( "buffer" ) );
    CHECK( b.buffer() == buffer );
    CHECK( !b.texture() );
    CHECK( b.back_buffer_of() == nullptr );

    const resource_ref t( texture );
    CHECK( kind_of( t ) == std::string( "texture" ) );
    CHECK( t.texture() == texture );
    CHECK( !t.buffer() );

    const resource_ref bb = resource_ref::back_buffer( *chain );
    CHECK( bb );
    CHECK( kind_of( bb ) == std::string( "back_buffer" ) );
    CHECK( bb.back_buffer_of() == chain.get() );
    CHECK( !bb.texture() );

    owner->destroy( buffer );
    owner->destroy( texture );
}

TEST_CASE( "resource_barrier / unordered_access_view: 名前の付いた作り方で種類が決まる" )
{
    const buffer_handle buffer{ 3, 1 };
    const resource_barrier transition = resource_barrier::transition( buffer, resource_state::common, resource_state::unordered_access );
    CHECK( transition.kind == resource_barrier::type::transition );
    CHECK( transition.resource.buffer() == buffer );
    CHECK( transition.before == resource_state::common );
    CHECK( transition.after == resource_state::unordered_access );
    CHECK( resource_barrier::uav( buffer ).kind == resource_barrier::type::uav );
    CHECK( resource_barrier::aliasing( texture_handle{ 5, 1 } ).kind == resource_barrier::type::aliasing );

    const unordered_access_view of_buffer = unordered_access_view::of( buffer );
    CHECK( of_buffer.resource.buffer() == buffer );
    const unordered_access_view of_mip = unordered_access_view::of( texture_handle{ 7, 1 }, 2 );
    CHECK( of_mip.resource.texture() == texture_handle{ 7, 1 } );
    CHECK( of_mip.mip == 2 );
    CHECK( !unordered_access_view{}.resource );   // 空(null ディスクリプタ)
}
