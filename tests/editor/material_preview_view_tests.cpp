// マテリアルのタブの確認の球(engine/src/editor/material_preview_view.h)

#include "editor/editor_pipeline.h"
#include "editor/material_preview_view.h"
#include "editor/view_target_pool.h"
#include "ne/app/input_focus.h"
#include "ne/asset/material_file.h"
#include "ne/job/job.h"
#include "support/fake_rhi.h"
#include "support/gpu_assets_fixture.h"
#include "support/offscreen_frames.h"
#include "support/test_assets.h"
#include "support/wait.h"

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <optional>
#include <span>
#include <thread>

using namespace ne;

namespace
{
    struct preview_fixture : test::gpu_assets_fixture
    {
        preview_fixture()
        {
            folder.add_texture( texture_id );
            folder.add_broken( broken_id, "texture" );
            load();
            targets = std::make_unique<editor::view_target_pool>( *device, "preview" );
            view = std::make_unique<editor::material_preview_view>( *targets, *textures );
        }
        ~preview_fixture() override
        {
            view.reset();
            targets.reset();
        }

        // 1 フレーム: 足したビュー(無ければ無し)
        std::optional<app::offscreen_view> submit( glm::uvec2 size = glm::uvec2( 200, 150 ) ) { return submit( *view, size ); }
        std::optional<app::offscreen_view> submit( editor::material_preview_view& target_view, glm::uvec2 size = glm::uvec2( 200, 150 ) )
        {
            const std::vector<app::offscreen_view> views = frames.next( [ & ]( app::frame_context& context ) {
                targets->update( context );
                target_view.submit( context, size );
            } );
            if( views.empty() )
            {
                return std::nullopt;
            }
            REQUIRE( views.size() == 1 );
            return views[ 0 ];
        }

        void finish_loading()
        {
            test::pump_until( [ this ] { return !view->parameters().textures.empty(); }, [ this ] {
                textures->update();
                std::this_thread::yield();
            } );
            textures->update();   // 失敗するものも終わらせる
        }

        const guid texture_id{ 4, 10 };
        const guid broken_id{ 4, 11 };
        std::unique_ptr<editor::view_target_pool> targets;
        std::unique_ptr<editor::material_preview_view> view;
        test::offscreen_frames frames;
    };

    asset::material_format::material with_textures( const guid& base_color, const guid& normal )
    {
        asset::material_format::material m = asset::default_material();
        m.base_color_texture = base_color;
        m.normal_texture = normal;
        return m;
    }
}

TEST_CASE_FIXTURE( preview_fixture, "material_preview_view: 値のテクスチャを頼み、読めたものから使う(読み込み中・失敗は無し)" )
{
    view->set_material( with_textures( texture_id, broken_id ) );
    render::material_preview loading = view->parameters();
    CHECK( loading.material.base_color_texture == shader::invalid_index );
    CHECK( loading.material.normal_texture == shader::invalid_index );

    finish_loading();
    const render::material_preview loaded = view->parameters();
    REQUIRE( loaded.textures.size() == 1 );
    CHECK( loaded.material.base_color_texture == loaded.textures[ 0 ].get()->bindless );
    CHECK( loaded.material.normal_texture == shader::invalid_index );   // 読めない

    view->set_material( asset::default_material() );   // 使わなくなったテクスチャは手放す
    CHECK( view->parameters().textures.empty() );
}

TEST_CASE_FIXTURE( preview_fixture, "material_preview_view: 描くのは見た目が変わったときだけ。隠れていれば描く先を捨てる" )
{
    auto first = submit();
    REQUIRE( first );
    CHECK( first->changed );
    CHECK( first->pipeline == editor::view_pipelines::material_preview );
    CHECK( first->parameters.find<render::material_preview>() != nullptr );
    CHECK( view->has_image() );
    CHECK_FALSE( submit()->changed );

    view->set_material( asset::default_material() );   // 同じ値
    CHECK_FALSE( submit()->changed );
    asset::material_format::material rough = asset::default_material();
    rough.roughness = 0.9f;
    view->set_material( rough );
    CHECK( submit()->changed );
    CHECK_FALSE( submit()->changed );

    view->orbit( glm::vec2( 30.0f, 0.0f ) );
    CHECK( submit()->changed );
    view->zoom( 1.0f );
    CHECK( submit()->changed );
    CHECK( submit( glm::uvec2( 300, 150 ) )->changed );   // 大きさ

    CHECK_FALSE( submit( glm::uvec2( 300, 150 ) )->changed );
    CHECK_FALSE( submit( glm::uvec2( 0 ) ) );   // 隠れている
    CHECK_FALSE( view->has_image() );
    CHECK( submit( glm::uvec2( 300, 150 ) )->changed );   // 同じ大きさで出ても、描く先を作り直したので描き直す

    // テクスチャが読めたら描き直す
    view->set_material( with_textures( texture_id, {} ) );
    CHECK( submit()->changed );
    CHECK_FALSE( submit()->changed );
    finish_loading();
    CHECK( submit()->changed );
}

TEST_CASE_FIXTURE( preview_fixture, "material_preview_view: 変わらないフレームは同じ入力をコピーせずに渡し、値・カメラ・読めたテクスチャが変われば新しい値" )
{
    view->set_material( with_textures( texture_id, {} ) );
    const auto first = submit();
    REQUIRE( first );
    const render::material_preview* loading = first->parameters.find<render::material_preview>();
    REQUIRE( loading != nullptr );
    CHECK( loading->textures.empty() );
    CHECK( submit()->parameters.find<render::material_preview>() == loading );   // コピーしていない

    finish_loading();   // 読めた
    const render::material_preview* loaded = submit()->parameters.find<render::material_preview>();
    REQUIRE( loaded != nullptr );
    REQUIRE( loaded->textures.size() == 1 );
    CHECK( loaded->material.base_color_texture == loaded->textures[ 0 ].get()->bindless );

    asset::material_format::material rough = with_textures( texture_id, {} );
    rough.roughness = 0.25f;
    view->set_material( rough );
    const render::material_preview* changed = submit()->parameters.find<render::material_preview>();
    REQUIRE( changed != nullptr );
    CHECK( changed->material.roughness == doctest::Approx( 0.25f ) );

    const glm::vec3 before = changed->light_direction;
    view->orbit( glm::vec2( 200.0f, 0.0f ) );
    CHECK( glm::length( submit()->parameters.find<render::material_preview>()->light_direction - before ) > 0.1f );

    view->set_material( asset::default_material() );   // テクスチャを使わなくなった
    CHECK( submit()->parameters.find<render::material_preview>()->textures.empty() );
}

TEST_CASE_FIXTURE( preview_fixture, "material_preview_view: 回すと光も付いてくる。上下と距離は止まり、球はフィールドから切れない" )
{
    const glm::vec3 before = view->parameters().light_direction;
    view->orbit( glm::vec2( 200.0f, 0.0f ) );
    const glm::vec3 after = view->parameters().light_direction;
    CHECK( glm::length( after - before ) > 0.1f );
    CHECK( glm::length( after ) == doctest::Approx( 1.0f ) );

    view->orbit( glm::vec2( 0.0f, 100000.0f ) );
    const glm::vec3 eye = glm::vec3( glm::inverse( view->view_matrix() )[ 3 ] );
    CHECK( eye.y < view->distance() );   // 真上の手前で止まる
    CHECK( std::isfinite( eye.x ) );
    // 一番近づいても、半径 1 の球(見かけの半角 asin( 1 / d ))は縦の画角(35 度)に収まる
    const float half_fov = glm::radians( 35.0f ) * 0.5f;
    view->zoom( 1000.0f );
    CHECK( std::asin( 1.0f / view->distance() ) <= half_fov + 1e-4f );
    CHECK( view->distance() == doctest::Approx( 1.0f / std::sin( half_fov ) ) );
    view->zoom( -1000.0f );
    CHECK( view->distance() == doctest::Approx( view->fit_distance() * 2.5f ) );
}

TEST_CASE_FIXTURE( preview_fixture, "material_preview_view: 縦長のフィールドでは横の画角に収まる距離から始める(大きさが変わると描き直す)" )
{
    REQUIRE( submit( glm::uvec2( 400, 200 ) ) );
    const float wide = view->distance();
    CHECK( wide == doctest::Approx( view->fit_distance() ) );
    CHECK( std::asin( 1.0f / wide ) < glm::radians( 35.0f ) * 0.5f );   // 縦に収まる
    CHECK( submit( glm::uvec2( 200, 400 ) )->changed );
    const float tall = view->distance();
    CHECK( tall > wide * 1.5f );   // 横が狭いので離れる
    const float half_horizontal = std::atan( std::tan( glm::radians( 35.0f ) * 0.5f ) * 0.5f );
    CHECK( std::asin( 1.0f / tall ) < half_horizontal );   // 横にも収まる
}

TEST_CASE_FIXTURE( preview_fixture, "view_target_pool: 閉じたタブの描く先は置き場が持ち、描き終えてからテクスチャを捨てる。次のタブが使い回して描き直す" )
{
    REQUIRE( submit()->changed );
    CHECK_FALSE( submit()->changed );
    view.reset();   // タブを閉じた(描く先はまだ壊さない)
    CHECK( targets->created() == 1 );

    view = std::make_unique<editor::material_preview_view>( *targets, *textures );   // 使い回す
    CHECK( targets->created() == 1 );
    const auto reused = submit();
    REQUIRE( reused );
    CHECK( reused->changed );   // 前のタブの絵が残っていても、自分では描いていないので描く

    auto second = std::make_unique<editor::material_preview_view>( *targets, *textures );   // 2 つ目は新しく作る
    CHECK( targets->created() == 2 );
    REQUIRE( submit( *second ) );
    second.reset();
    // 返したものは、描き終えたフレームの後でテクスチャを捨てる(使い回すときは作り直す)
    for( int i = 0; i < 3; ++i )
    {
        (void)submit();
    }
    auto third = std::make_unique<editor::material_preview_view>( *targets, *textures );
    CHECK( targets->created() == 2 );
    CHECK_FALSE( third->has_image() );   // 前のテクスチャは捨てた
    CHECK( submit( *third )->changed );
    third.reset();
}
