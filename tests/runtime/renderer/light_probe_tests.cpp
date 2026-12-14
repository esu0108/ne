// ライトプローブ: キューブの面とオクタヘドラルの決まり、見え方と再配置、自動の間隔とボリュームの形、静的な物のマーカー、影のマップの射影、
// .nprobes / .nbrick の読み書きと粗い代わり

#include "light_probe_support.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>

#include <cmath>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;
using namespace ne::render::light_probe_test;

TEST_CASE( "ライトプローブ: キューブの 6 面は右手系で、オクタヘドラルの変換は戻り、縁の折り返しは隣のテクセルになる" )
{
    for( u32 face = 0; face < 6; ++face )
    {
        const glm::vec3 forward = shader::light_probe_face_forward( face );
        const glm::vec3 up = shader::light_probe_face_up( face );
        CHECK( glm::dot( forward, up ) == 0.0f );
        CHECK( glm::length( glm::cross( forward, up ) ) == doctest::Approx( 1.0f ) );
        // ne.light_probes の面の射影(90 度、lookAt)で、前 + 0.5 × 右 + 0.25 × 上 は NDC の ( 0.5, 0.25 )
        const glm::mat4 view_projection =
            math::perspective_reversed_z( glm::half_pi<float>(), 1.0f, shader::light_probe_capture_near ) * glm::lookAt( glm::vec3( 0.0f ), forward, up );
        const glm::vec4 clip = view_projection * glm::vec4( forward + 0.5f * glm::cross( forward, up ) + 0.25f * up, 1.0f );
        CHECK( clip.x / clip.w == doctest::Approx( 0.5f ) );
        CHECK( clip.y / clip.w == doctest::Approx( 0.25f ) );
    }

    // 向き → オクタヘドラル → 向き
    for( const glm::vec3 d : { glm::vec3( 0.3f, 0.5f, 0.8f ), glm::vec3( -0.2f, 0.9f, -0.4f ), glm::vec3( 0.0f, 0.0f, -1.0f ), glm::vec3( -1.0f, -1.0f, -1.0f ) } )
    {
        const glm::vec3 n = glm::normalize( d );
        const glm::vec2 p = shader::oct_encode( n );
        CHECK( std::abs( p.x ) <= 1.0f );
        CHECK( std::abs( p.y ) <= 1.0f );
        CHECK( glm::dot( shader::oct_decode( p ), n ) == doctest::Approx( 1.0f ) );
    }

    // 縁の外のテクセルを折り返した先は、外のテクセルの(マップを延ばした)向きに近い
    constexpr int size = shader::light_probe_distance_size;
    for( int i = 0; i < size; ++i )
    {
        for( const glm::ivec2 outside : { glm::ivec2( -1, i ), glm::ivec2( size, i ), glm::ivec2( i, -1 ), glm::ivec2( i, size ) } )
        {
            const glm::uvec2 folded = shader::light_probe_fold_texel( outside.x, outside.y, size );
            const glm::vec2 p = ( glm::vec2( outside ) + 0.5f ) / static_cast<float>( size ) * 2.0f - 1.0f;   // [-1, 1] の外
            // オクタヘドラルの外は、縁で折り返した点と同じ向き
            const glm::vec2 mirrored( std::abs( p.x ) > 1.0f ? glm::sign( p.x ) * ( 2.0f - std::abs( p.x ) ) : -p.x,
                                      std::abs( p.y ) > 1.0f ? glm::sign( p.y ) * ( 2.0f - std::abs( p.y ) ) : -p.y );
            const glm::vec3 expected = shader::oct_decode( glm::clamp( mirrored, -1.0f, 1.0f ) );
            CHECK( glm::dot( shader::light_probe_texel_direction( folded.x, folded.y, size ), expected ) > 0.98f );
        }
    }
}

TEST_CASE( "ライトプローブ: 見え方(チェビシェフ)と再配置の規則" )
{
    // 平均より近ければ見える。遠くて分散が小さければほとんど見えない
    CHECK( shader::light_probe_visibility( 1.0f, 2.0f, 4.0f ) == 1.0f );
    CHECK( shader::light_probe_visibility( 3.0f, 1.0f, 1.01f ) < 0.01f );
    CHECK( shader::light_probe_visibility( 1.1f, 1.0f, 1.5f ) > 0.5f );

    shader::light_probe_hits hits{ .closest_back_direction = glm::vec3( 0.0f, -1.0f, 0.0f ),
                                   .closest_back = 0.2f,
                                   .closest_front_direction = glm::vec3( 1.0f, 0.0f, 0.0f ),
                                   .closest_front = 2.0f,
                                   .farthest_front_direction = glm::vec3( 0.0f, 1.0f, 0.0f ),
                                   .farthest_front = 5.0f,
                                   .back_ratio = 0.5f };
    // 物の中: 一番近い裏面の向こうへ(裏面までの距離 + 最小の距離の半分)
    CHECK( glm::all( glm::epsilonEqual( shader::light_probe_relocate( glm::vec3( 0.0f ), hits, 0.3f, 1.0f ), glm::vec3( 0.0f, -0.35f, 0.0f ), 1e-5f ) ) );
    // 上限を超える動きはしない
    CHECK( shader::light_probe_relocate( glm::vec3( 0.0f ), hits, 0.3f, 0.3f ) == glm::vec3( 0.0f ) );
    // 表面に近すぎる: 開けた向き(一番遠い表面)へ
    hits.back_ratio = 0.0f;
    hits.closest_front = 0.1f;
    hits.closest_front_direction = glm::vec3( 0.0f, -1.0f, 0.0f );
    CHECK( glm::all( glm::epsilonEqual( shader::light_probe_relocate( glm::vec3( 0.0f ), hits, 0.3f, 1.0f ), glm::vec3( 0.0f, 0.3f, 0.0f ), 1e-5f ) ) );
    // 十分離れていれば元の位置へ戻す
    hits.closest_front = 2.0f;
    CHECK( shader::light_probe_relocate( glm::vec3( 0.2f, 0.0f, 0.0f ), hits, 0.3f, 1.0f ) == glm::vec3( 0.0f ) );
}

TEST_CASE( "ライトプローブ: ボリュームの数と位置、ブリックの番号、境界球の 1 mm 単位" )
{
    CHECK( light_probe_counts( glm::mat4( 1.0f ), glm::vec3( 14.0f, 4.0f, 6.0f ), 1.5f ) == glm::uvec3( 9, 3, 4 ) );
    CHECK( light_probe_counts( glm::mat4( 1.0f ), glm::vec3( 0.0f, 0.1f, 100.0f ), 2.0f ) == glm::uvec3( 1, 1, 50 ) );
    // 数はワールドの長さで決める(拡大した軸は多くなる)
    CHECK( light_probe_counts( glm::scale( glm::mat4( 1.0f ), glm::vec3( 2.0f, 1.0f, 1.0f ) ), glm::vec3( 14.0f, 4.0f, 6.0f ), 1.5f ) == glm::uvec3( 19, 3, 4 ) );
    const glm::mat4 world = glm::translate( glm::mat4( 1.0f ), glm::vec3( 10.0f, 0.0f, 0.0f ) );
    CHECK( glm::all( glm::epsilonEqual( light_probe_position( world, box_size, box_counts, glm::uvec3( 0 ) ), glm::vec3( 8.5f, -0.5f, -0.5f ), 1e-5f ) ) );
    CHECK( glm::all( glm::epsilonEqual( light_probe_position( world, box_size, box_counts, glm::uvec3( 3, 1, 1 ) ), glm::vec3( 11.5f, 0.5f, 0.5f ), 1e-5f ) ) );

    // ブリック: 9 × 3 × 4 は 3 × 1 × 1 のブリック
    const glm::uvec3 counts( 9, 3, 4 );
    CHECK( shader::light_probe_brick_counts( counts ) == glm::uvec3( 3, 1, 1 ) );
    CHECK( shader::light_probe_brick_of( glm::uvec3( 5, 1, 2 ), counts ) == 1u );
    CHECK( shader::light_probe_local_of( glm::uvec3( 5, 1, 2 ) ) == local( 1, 1, 2 ) );
    CHECK( shader::light_probe_cell_of( 1, local( 1, 1, 2 ), counts ) == glm::uvec3( 5, 1, 2 ) );
    CHECK( shader::light_probe_cell_of( 2, local( 3, 3, 3 ), counts ) == glm::uvec3( 11, 3, 3 ) );   // ボリュームの外(使わない所)

    const lpf::static_signature b = static_signature_of( glm::vec3( 1.2345f, -2.0f, 0.0004f ), 0.5f, 77 );
    CHECK( b.center[ 0 ] == 1235 );
    CHECK( b.center[ 1 ] == -2000 );
    CHECK( b.center[ 2 ] == 0 );
    CHECK( b.radius == 500 );
    CHECK( b.hash == 77 );
}

TEST_CASE( "ライトプローブ: 静的な物のハッシュは、回転・拡大・移動・メッシュの中身・影を落とすかで変わり、丸めより小さな差では変わらない" )
{
    const glm::mat4 world = glm::translate( glm::mat4( 1.0f ), glm::vec3( 1.0f, 2.0f, 3.0f ) );
    const u64 base = light_probe_static_hash( math::to_affine_rows( world ), 100, true );
    CHECK( light_probe_static_hash( math::to_affine_rows( world ), 100, true ) == base );
    CHECK( light_probe_static_hash( math::to_affine_rows( glm::translate( world, glm::vec3( 1e-5f, 0.0f, 0.0f ) ) ), 100, true ) == base );   // 0.01 mm
    CHECK( light_probe_static_hash( math::to_affine_rows( glm::rotate( world, glm::radians( 90.0f ), glm::vec3( 0, 1, 0 ) ) ), 100, true ) != base );
    CHECK( light_probe_static_hash( math::to_affine_rows( glm::scale( world, glm::vec3( 1.01f ) ) ), 100, true ) != base );
    CHECK( light_probe_static_hash( math::to_affine_rows( glm::translate( world, glm::vec3( 0.01f, 0.0f, 0.0f ) ) ), 100, true ) != base );
    CHECK( light_probe_static_hash( math::to_affine_rows( world ), 101, true ) != base );
    CHECK( light_probe_static_hash( math::to_affine_rows( world ), 100, false ) != base );
}

TEST_CASE( "ライトプローブ: 間隔は自動で、置きうるブリックがスロットに収まる一番細かい間隔(下限 min_spacing)" )
{
    const std::vector<light_probe_volume> one = { { .key = 1, .size = glm::vec3( 14.0f, 4.0f, 6.0f ) } };
    light_probe_settings settings{ .max_probes = 42 * 64, .min_spacing = 0.5f, .stream_distance = 1000.0f };
    // 0.5 m なら 28 × 8 × 12 = ブリック 7 × 2 × 3 = 42 個で、ちょうど収まる
    CHECK( light_probe_spacing( one, settings ) == 0.5f );
    CHECK( light_probe_spacing( {}, settings ) == 0.5f );
    // スロットが 1 つ少なければ少し広げる(収まる一番細かい間隔)
    settings.max_probes = 41 * 64;
    const float wider = light_probe_spacing( one, settings );
    CHECK( wider > 0.5f );
    CHECK( wider < 0.6f );
    const glm::uvec3 c = light_probe_counts( glm::mat4( 1.0f ), one[ 0 ].size, wider );
    CHECK( u64{ lpf::bricks_along( c.x ) } * lpf::bricks_along( c.y ) * lpf::bricks_along( c.z ) <= 41u );
    // ボリュームが 2 つならスロットを分け合う(広くなる)
    std::vector<light_probe_volume> two = one;
    two.push_back( { .key = 2, .world = glm::translate( glm::mat4( 1.0f ), glm::vec3( 50.0f, 0.0f, 0.0f ) ), .size = glm::vec3( 14.0f, 4.0f, 6.0f ) } );
    CHECK( light_probe_spacing( two, settings ) > wider );
    // 壊れた行列のボリュームは数えない
    two[ 1 ].world = glm::scale( glm::mat4( 1.0f ), glm::vec3( 0.0f ) );
    CHECK( light_probe_spacing( two, settings ) == wider );

    // 広いボリュームは、カメラの周り(stream_distance)に入りうるブリックの数で決める(ボリュームの大きさによらない)
    settings = { .max_probes = 16384, .min_spacing = 0.5f, .stream_distance = 48.0f };
    const std::vector<light_probe_volume> wide = { { .key = 1, .size = glm::vec3( 4000.0f, 40.0f, 4000.0f ) } };
    std::vector<light_probe_volume> wider_world = wide;
    wider_world[ 0 ].size = glm::vec3( 8000.0f, 40.0f, 8000.0f );
    const float spacing = light_probe_spacing( wide, settings );
    CHECK( spacing > 0.5f );
    CHECK( spacing < 10.0f );
    CHECK( light_probe_spacing( wider_world, settings ) == doctest::Approx( spacing ).epsilon( 0.1 ) );   // 端数の丸めの分だけ違う
    // ブリックの数の上限(1 つのボリュームに max_bricks)を超える細かさにはしない
    const glm::uvec3 huge = light_probe_counts( glm::mat4( 1.0f ), wider_world[ 0 ].size, light_probe_spacing( wider_world, settings ) );
    CHECK( u64{ lpf::bricks_along( huge.x ) } * lpf::bricks_along( huge.y ) * lpf::bricks_along( huge.z ) <= lpf::max_bricks );
}

TEST_CASE( "ライトプローブ: 大きさ 0 の軸はそろえ、壊れた行列のボリュームは使わない" )
{
    const glm::vec3 fixed = light_probe_box_size( glm::vec3( 0.0f, -2.0f, std::nanf( "" ) ) );
    CHECK( fixed == glm::vec3( 0.01f, 2.0f, 0.01f ) );

    light_probe_planner planner;
    std::vector<light_probe_volume> volumes = { box( 1 ) };
    volumes[ 0 ].size = glm::vec3( 4.0f, 0.0f, 2.0f );
    planner.plan( volumes, at( {}, false ), small_settings );
    REQUIRE( planner.records().size() == 1 );
    const light_probe_record& r = planner.records()[ 0 ];
    CHECK( r.size.y == 0.01f );
    CHECK( r.counts == glm::uvec3( 4, 1, 2 ) );

    volumes[ 0 ].world = glm::scale( glm::mat4( 1.0f ), glm::vec3( 1.0f, 0.0f, 1.0f ) );   // つぶれた行列
    planner.plan( volumes, at( {}, false ), small_settings );
    CHECK( planner.records().empty() );
    CHECK( planner.statistics().dropped == 1 );
    CHECK( index_header( planner ).volume_count == 0 );
}

TEST_CASE( "ライトプローブ: ベイク専用の影のマップは、置いているブリックを margin 広げて囲み、光源の側が深度 1 になる" )
{
    const light_probe_bounds bounds{ glm::vec3( -6.0f, -1.0f, -1.0f ), glm::vec3( 6.0f, 4.0f, 1.0f ) };
    const glm::vec3 sun = glm::normalize( glm::vec3( 0.3f, -1.0f, 0.2f ) );
    const light_probe_shadow_view shadow = light_probe_shadow_projection( bounds, sun, 2.0f, 1024 );
    const auto clip_of = [ & ]( glm::vec3 p ) { return glm::vec3( shadow.view_projection * glm::vec4( p, 1.0f ) ); };
    // 角は margin の内側に入る
    for( u32 i = 0; i < 8; ++i )
    {
        const glm::vec3 corner( ( i & 1u ) ? bounds.max.x : bounds.min.x, ( i & 2u ) ? bounds.max.y : bounds.min.y, ( i & 4u ) ? bounds.max.z : bounds.min.z );
        const glm::vec3 c = clip_of( corner );
        CHECK( std::abs( c.x ) < 1.0f );
        CHECK( std::abs( c.y ) < 1.0f );
        CHECK( c.z > 0.0f );
        CHECK( c.z < 1.0f );
    }
    // 光源に近い方が深度が大きい(reversed-Z)
    const glm::vec3 center( 0.0f, 1.5f, 0.0f );
    CHECK( clip_of( center - sun ).z > clip_of( center + sun ).z );
    // テクセルは正方形で、範囲 ÷ 解像度
    const float width = 2.0f / glm::length( glm::vec3( shadow.view_projection[ 0 ][ 0 ], shadow.view_projection[ 1 ][ 0 ], shadow.view_projection[ 2 ][ 0 ] ) );
    CHECK( shadow.texel_size == doctest::Approx( width / 1024.0f ) );
    // 真上・真下の太陽でも壊れない
    const light_probe_shadow_view noon_shadow = light_probe_shadow_projection( bounds, glm::vec3( 0.0f, -1.0f, 0.0f ), 2.0f, 1024 );
    CHECK( glm::all( glm::lessThan( glm::abs( glm::vec3( noon_shadow.view_projection * glm::vec4( 5.0f, 3.0f, 0.0f, 1.0f ) ) ), glm::vec3( 1.0f ) ) ) );

    // planner は置いているブリックを囲む
    light_probe_planner planner;
    CHECK_FALSE( planner.resident_bounds() );
    const std::vector<light_probe_volume> volumes = { box( 1, {}, glm::translate( glm::mat4( 1.0f ), glm::vec3( 10.0f, 0.0f, 0.0f ) ) ) };
    planner.plan( volumes, at( {}, false, noon, nullptr, glm::vec3( 10.0f, 0.0f, 0.0f ) ), small_settings );
    const std::optional<light_probe_bounds> resident = planner.resident_bounds();
    REQUIRE( resident );
    CHECK( glm::all( glm::epsilonEqual( resident->min, glm::vec3( 8.0f, -1.0f, -1.0f ), 1e-4f ) ) );
    CHECK( glm::all( glm::epsilonEqual( resident->max, glm::vec3( 12.0f, 1.0f, 1.0f ), 1e-4f ) ) );
}

TEST_CASE( "ライトプローブ: 変換後のインデックスとブリックを読む。元ファイル(ブリックの中身を持つ)はインデックスとして読めない" )
{
    const lpf::volume_info info = make_info( glm::uvec3( 8, 1, 1 ), glm::vec3( 8.0f, 1.0f, 1.0f ), glm::mat4( 1.0f ) );
    const std::vector<std::byte> probes = filled_probes( lpf::brick_probes );
    const std::vector<lpf::static_signature> statics = { static_signature_of( glm::vec3( 1.0f ), 0.5f ) };
    lpf::brick_entry source_entry = {};
    source_entry.index = 1;
    const asset::light_probe_brick_contents contents{ .index = 1, .probes = probes, .statics = statics, .lighting = noon.to_info() };
    const std::vector<std::byte> first = asset::write_light_probe_file(
        { .info = info, .bricks = std::span( &source_entry, 1 ), .contents = std::span( &contents, 1 ), .inline_bricks = true }, guid{} );
    const auto view = asset::light_probe_file_view::open( first );
    REQUIRE( view );

    // 元ファイルはインデックスとして読めない(変換が要る)。変換後のインデックスとブリックは読める
    const guid id{ 5, 6 };
    CHECK_FALSE( light_probe_data::load( first, id ) );
    lpf::brick_entry entry = view->bricks()[ 0 ];
    entry.brick = guid{ 5, 7 };
    auto data = light_probe_data::load( asset::write_light_probe_file( { .info = info, .bricks = std::span( &entry, 1 ) }, id ), id );
    REQUIRE( data );
    CHECK( data->counts() == glm::uvec3( 8, 1, 1 ) );
    REQUIRE( data->find( 1 ) != nullptr );
    CHECK( data->find( 1 )->brick == guid{ 5, 7 } );
    CHECK( data->find( 0 ) == nullptr );
    CHECK_FALSE( light_probe_data::load( asset::write_light_probe_file( { .info = info, .bricks = std::span( &entry, 1 ) }, id ), guid{ 5, 8 } ) );
    auto brick = light_probe_brick::load( asset::write_light_probe_brick( asset::brick_contents_of( asset::light_probe_file_view::open( first ).value(), 0 ), guid{ 5, 7 } ),
                                          guid{ 5, 7 } );
    REQUIRE( brick );
    CHECK( brick->index == 1 );
    CHECK( brick->probes.size() == lpf::brick_bytes );
    CHECK( brick->statics.size() == 1 );
    REQUIRE( brick->lighting );
    CHECK( light_probe_lighting::from( *brick->lighting ).matches( noon ) );
}

TEST_CASE( "ライトプローブ: 粗い代わりは、使えるプローブの 6 軸の照度の平均" )
{
    std::vector<std::byte> probes( lpf::brick_bytes );
    // プローブ 0 は全部 ( 1, 2, 3 )、プローブ 1 は全部 ( 3, 2, 1 )、プローブ 2 は物の中(使わない)
    const auto fill = [ & ]( u32 probe, float state, glm::vec3 color ) {
        std::byte* p = probes.data() + probe * lpf::probe_bytes;
        std::memcpy( p + 12, &state, 4 );
        const std::array<u16, 4> h{ glm::packHalf1x16( color.r ), glm::packHalf1x16( color.g ), glm::packHalf1x16( color.b ), 0 };
        for( u32 t = 0; t < shader::light_probe_irradiance_size * shader::light_probe_irradiance_size; ++t )
        {
            std::memcpy( p + shader::light_probe_irradiance_offset + t * 8, h.data(), 8 );
        }
    };
    CHECK_FALSE( light_probe_ambient( probes ) );
    fill( 0, 1.0f, glm::vec3( 1.0f, 2.0f, 3.0f ) );
    fill( 1, 1.0f, glm::vec3( 3.0f, 2.0f, 1.0f ) );
    fill( 2, -1.0f, glm::vec3( 100.0f ) );
    const auto ambient = light_probe_ambient( probes );
    REQUIRE( ambient );
    for( const glm::vec3& axis : *ambient )
    {
        CHECK( glm::all( glm::epsilonEqual( axis, glm::vec3( 2.0f ), 1e-3f ) ) );
    }
}
