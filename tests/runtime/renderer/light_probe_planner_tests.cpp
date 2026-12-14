// render::light_probe_planner: 初めの値、静的な物の変化と知らされた範囲、ストリーミング、光の変化(baked / dynamic)、送ること、索引のバッファ

#include "light_probe_support.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>

#include <cmath>

using namespace ne;
using namespace ne::render;
using namespace ne::render::testing;
using namespace ne::render::light_probe_test;

TEST_CASE( "ライトプローブ: 初めの値が無ければ全部を max_updates 個ずつベイクし、bounces 回で終わる。索引にボリュームとスロットを書く" )
{
    light_probe_planner planner;
    const std::vector<light_probe_volume> volumes = { box( 7 ) };
    planner.plan( volumes, at( {}, false ), small_settings );
    REQUIRE( planner.records().size() == 1 );
    CHECK( planner.records()[ 0 ].counts == box_counts );
    CHECK( planner.records()[ 0 ].spacing == 1.0f );
    REQUIRE( planner.uploads().size() == 1 );   // まだ値が無いマーク(状態 0)
    CHECK( planner.uploads()[ 0 ].first_probe == 0 );
    CHECK( planner.uploads()[ 0 ].bytes.size() == lpf::brick_bytes );
    CHECK( state_of( planner.uploads()[ 0 ].bytes, 0 ) == 0.0f );
    REQUIRE( planner.updates().size() == 4 );
    CHECK( planner.updates()[ 0 ].relocate );   // 先に動かす
    CHECK( planner.updates()[ 0 ].max_offset == doctest::Approx( 0.45f ) );   // セルの短い辺 1 × 0.45
    CHECK( planner.updates()[ 0 ].min_front == doctest::Approx( 0.3f ) );
    CHECK( planner.updates()[ 0 ].max_distance == doctest::Approx( std::sqrt( 3.0f ) * 1.5f ) );
    CHECK( planner.statistics().pending == box_probes );   // まだ 3 回ずつ残る
    CHECK( planner.statistics().bricks == 1 );
    CHECK( planner.statistics().probes == box_probes );
    CHECK_FALSE( planner.complete( 7 ) );

    // 索引: ボリューム 1 つ、スロット 4 つ、ブリック 0 はスロット 0
    REQUIRE( planner.index_rewrite() );
    const shader::light_probe_header header = index_header( planner );
    CHECK( header.volume_count == 1 );
    CHECK( header.slot_count == 4 );
    CHECK( index_volume( planner, 0 ).counts == box_counts );
    CHECK( table_of( planner, 0, 0 ) == 0u );
    CHECK( slot_of( planner, 0 ).volume == 0u );
    CHECK( slot_of( planner, 1 ).volume == shader::light_probe_empty_slot );
    // 格子: ボリュームを囲み、どのセルにもボリューム 0
    CHECK( glm::all( glm::greaterThan( header.grid_counts, glm::uvec3( 0u ) ) ) );
    CHECK( ( read_index<u32>( planner, header.grid_offset ) & 0xFFu ) == 0u );

    u32 total = static_cast<u32>( planner.updates().size() );
    u32 relocated = 4;
    int frames = 1;
    while( !planner.complete( 7 ) && frames < 100 )
    {
        planner.plan( volumes, at( {}, false ), small_settings );
        CHECK( planner.uploads().empty() );
        CHECK_FALSE( planner.index_rewrite() );
        total += static_cast<u32>( planner.updates().size() );
        for( const light_probe_update& u : planner.updates() )
        {
            relocated += u.relocate ? 1u : 0u;
        }
        ++frames;
    }
    CHECK( frames == 16 );                        // 16 個 ÷ 4 ×(動かす 2 回 + 1 回目 + 2 回目)
    CHECK( total == box_probes * 4 );
    CHECK( relocated == box_probes * 2 );
    planner.plan( volumes, at( {}, false ), small_settings );
    CHECK( planner.updates().empty() );    // 終わったら何もしない
    CHECK( planner.index_writes().empty() );   // フェードも終わっている
    CHECK( planner.complete( 7 ) );
    CHECK( slot_of( planner, 0 ).fade == 1.0f );
    // ボリュームの外のプローブ(ブリックの使わない所)はベイクしない
    const std::vector<light_probe_resident_brick> resident = planner.resident( 7 );
    REQUIRE( resident.size() == 1 );
    CHECK( resident[ 0 ].complete );
}

TEST_CASE( "ライトプローブ: ボリュームが同じファイルのブリックはそのまま使い、静的な物が足された・消された・動いた所だけベイクし直す" )
{
    const lpf::static_signature wall = static_signature_of( glm::vec3( -2.5f, 0.0f, 0.0f ), 0.3f );    // x = -1.5 の 4 個に届く(距離 1.22)
    const lpf::static_signature floor = static_signature_of( glm::vec3( 0.0f, -30.0f, 0.0f ), 0.1f );   // どのプローブにも届かない(ボリュームの近くでもない)
    probe_files files;
    box_file file{ .volume = guid{ 9, 1 }, .brick = guid{ 9, 101 }, .statics = { wall } };
    file.add_to( files );
    files.finish();
    const light_probe_asset probes = files.load( guid{ 9, 1 } );
    REQUIRE( probes.ready() );

    light_probe_planner planner;
    const std::vector<light_probe_volume> volumes = { box( 3, probes ) };
    // ブリックを読み込んでいる間は置かない
    planner.plan( volumes, at( {}, true, noon, &*files.bricks ), small_settings );
    CHECK( planner.uploads().empty() );
    CHECK( planner.statistics().loading == 1 );
    CHECK( table_of( planner, 0, 0 ) == shader::light_probe_no_slot );
    files.finish_loads();
    // シーンの読み込み中: ファイルの壁はまだ無い(消えたことにしない)
    planner.plan( volumes, at( {}, true, noon, &*files.bricks ), small_settings );
    CHECK( planner.updates().empty() );
    CHECK( planner.complete( 3 ) );
    REQUIRE( planner.uploads().size() == 1 );
    CHECK( planner.uploads()[ 0 ].bytes == file.probes );   // ファイルの値をそのまま
    REQUIRE( planner.resident( 3 ).size() == 1 );
    CHECK( planner.resident( 3 )[ 0 ].accepted.size() == 1 );
    CHECK( table_of( planner, 0, 0 ) == 0u );   // 送り終えたので使い始める
    REQUIRE( planner.index_writes().size() >= 1 );

    // 壁が現れた: ファイルと同じなので描き直さない
    std::vector<lpf::static_signature> signatures = { wall, floor };
    planner.plan( volumes, at( signatures, true, noon, &*files.bricks ), small_settings );
    CHECK( planner.updates().empty() );

    SUBCASE( "足した物の近くだけ" )
    {
        signatures.push_back( static_signature_of( glm::vec3( 2.5f, 0.0f, 0.0f ), 0.3f ) );   // x = 1.5 の 4 個
        // 形が変わったので、動かす 2 回 + 最後の 1 回
        for( int pass = 0; pass < 3; ++pass )
        {
            planner.plan( volumes, at( signatures, pass == 0, noon, &*files.bricks ), small_settings );
            CHECK( updated( planner ) == std::vector<u32>{ local( 3, 0, 0 ), local( 3, 1, 0 ), local( 3, 0, 1 ), local( 3, 1, 1 ) } );
            CHECK( planner.updates()[ 0 ].relocate == ( pass < 2 ) );
        }
        planner.plan( volumes, at( signatures, false, noon, &*files.bricks ), small_settings );
        CHECK( planner.updates().empty() );
        CHECK( planner.complete( 3 ) );
        CHECK( planner.resident( 3 )[ 0 ].accepted.size() == 2 );   // 足した物もプローブに写った
    }
    SUBCASE( "見えていた壁が消えた" )
    {
        signatures = { floor };
        planner.plan( volumes, at( signatures, true, noon, &*files.bricks ), small_settings );
        CHECK( updated( planner ) == std::vector<u32>{ local( 0, 0, 0 ), local( 0, 1, 0 ), local( 0, 0, 1 ), local( 0, 1, 1 ) } );
        CHECK( planner.resident( 3 )[ 0 ].accepted.empty() );
    }
    SUBCASE( "壁を動かした: 前と後の両方の近く" )
    {
        signatures = { static_signature_of( glm::vec3( 2.5f, 0.0f, 0.0f ), 0.3f ), floor };
        planner.plan( volumes, at( signatures, true, noon, &*files.bricks ), small_settings );
        CHECK( planner.updates().size() == 4 );   // max_updates
        CHECK( planner.statistics().pending == 8 );   // 前と後の 4 個ずつ(まだ回数が残る)
    }
    SUBCASE( "変わったかもしれないと言われなければ見ない" )
    {
        signatures = { floor };
        planner.plan( volumes, at( signatures, false, noon, &*files.bricks ), small_settings );
        CHECK( planner.updates().empty() );
    }
    SUBCASE( "その場で回した・中身が変わった: 境界球は同じでもハッシュが違えば、その近くをベイクし直す" )
    {
        signatures = { static_signature_of( glm::vec3( -2.5f, 0.0f, 0.0f ), 0.3f, 12345 ), floor };
        planner.plan( volumes, at( signatures, true, noon, &*files.bricks ), small_settings );
        CHECK( updated( planner ) == std::vector<u32>{ local( 0, 0, 0 ), local( 0, 1, 0 ), local( 0, 0, 1 ), local( 0, 1, 1 ) } );
        REQUIRE( planner.resident( 3 )[ 0 ].accepted.size() == 1 );
        CHECK( planner.resident( 3 )[ 0 ].accepted[ 0 ].hash == 12345 );
    }
}

TEST_CASE( "ライトプローブ: 静的な物の変化は差分で受け取り、近くのブリックだけを比べ直す。範囲を知らせればベイクし直す" )
{
    const lpf::static_signature wall = static_signature_of( glm::vec3( -2.5f, 0.0f, 0.0f ), 0.3f, 1 );    // x = -1.5 の 4 個に届く
    const lpf::static_signature floor = static_signature_of( glm::vec3( 0.0f, -30.0f, 0.0f ), 0.1f, 2 );
    probe_files files;
    box_file{ .volume = guid{ 9, 10 }, .brick = guid{ 9, 110 }, .statics = { wall } }.add_to( files );
    files.finish();
    const light_probe_asset probes = files.load( guid{ 9, 10 } );
    light_probe_planner planner;
    std::vector<light_probe_volume> volumes = { box( 3, probes ) };
    const std::array signatures = { wall, floor };
    const auto plan = [ & ]( std::span<const lpf::static_signature> removed, std::span<const lpf::static_signature> added ) {
        light_probe_planner::scene_state state = at( {}, false, noon, &*files.bricks );
        state.statics_removed = removed;
        state.statics_added = added;
        planner.plan( volumes, state, small_settings );
    };
    planner.plan( volumes, at( signatures, true, noon, &*files.bricks ), small_settings );
    files.finish_loads();
    plan( {}, {} );
    CHECK( planner.updates().empty() );

    // 遠くに足した: 比べ直しても近くには無い
    const std::array far = { static_signature_of( glm::vec3( 100.0f, 0.0f, 0.0f ), 1.0f, 3 ) };
    plan( {}, far );
    CHECK( planner.updates().empty() );
    // 近くに足した: その近くだけ
    const std::array added = { static_signature_of( glm::vec3( 2.5f, 0.0f, 0.0f ), 0.3f, 4 ) };
    plan( {}, added );
    CHECK( updated( planner ) == std::vector<u32>{ local( 3, 0, 0 ), local( 3, 1, 0 ), local( 3, 0, 1 ), local( 3, 1, 1 ) } );
    for( int i = 0; i < 2; ++i )
    {
        plan( {}, {} );
    }
    plan( {}, {} );
    CHECK( planner.updates().empty() );
    // 壁を消した(差分の removed)
    const std::array removed = { wall };
    plan( removed, {} );
    CHECK( updated( planner ) == std::vector<u32>{ local( 0, 0, 0 ), local( 0, 1, 0 ), local( 0, 0, 1 ), local( 0, 1, 1 ) } );
    REQUIRE( planner.resident( 3 ).size() == 1 );
    CHECK( planner.resident( 3 )[ 0 ].accepted.size() == 1 );   // 足した物だけ
    // 大きな物(格子に入れない)も近くなら比べる
    for( int i = 0; i < 3; ++i )
    {
        plan( {}, {} );
    }
    const std::array large = { static_signature_of( glm::vec3( 0.0f, 60.0f, 0.0f ), 59.0f, 5 ) };
    plan( {}, large );
    CHECK( planner.updates().size() == 4 );   // ボリュームの全体に届く(max_updates)
    for( int i = 0; i < 20 && !planner.updates().empty(); ++i )
    {
        plan( {}, {} );
    }
    plan( large, {} );   // 大きな物を外す
    for( int i = 0; i < 20 && !planner.updates().empty(); ++i )
    {
        plan( {}, {} );
    }

    // 範囲を知らせる: 置いているブリックは次の plan() で
    planner.invalidate_region( glm::vec3( 2.5f, 0.0f, 0.0f ), 0.3f );
    plan( {}, {} );
    CHECK( updated( planner ) == std::vector<u32>{ local( 3, 0, 0 ), local( 3, 1, 0 ), local( 3, 0, 1 ), local( 3, 1, 1 ) } );
    // 後でファイルから読み直すブリックにも効く(ボリュームを外して戻す): ファイルの値が古いので、ブリックごとベイクし直す
    volumes.clear();
    plan( {}, {} );
    volumes = { box( 3, probes ) };
    plan( {}, {} );
    files.finish_loads();
    plan( {}, {} );
    CHECK( planner.updates().size() == 4 );          // max_updates
    CHECK( planner.statistics().pending == box_probes );   // ボリュームの中の 16 個すべて(動かすところから)
}

TEST_CASE( "ライトプローブ: シーンの静的な物がそろった後は、ファイルにあって今は無い物を消えたとみなす" )
{
    const lpf::static_signature wall = static_signature_of( glm::vec3( -2.5f, 0.0f, 0.0f ), 0.3f, 1 );
    probe_files files;
    box_file{ .volume = guid{ 9, 8 }, .brick = guid{ 9, 108 }, .statics = { wall } }.add_to( files );
    files.finish();
    const light_probe_asset probes = files.load( guid{ 9, 8 } );
    light_probe_planner planner;
    const std::vector<light_probe_volume> volumes = { box( 3, probes ) };
    const auto plan = [ & ]( bool changed, bool settled ) {
        light_probe_planner::scene_state state = at( {}, changed, noon, &*files.bricks );
        state.statics_settled = settled;
        planner.plan( volumes, state, small_settings );
    };
    plan( true, false );
    files.finish_loads();
    // 読み込み中(そろっていない): 壁はまだ現れていないだけ
    plan( true, false );
    CHECK( planner.updates().empty() );
    plan( false, false );
    CHECK( planner.updates().empty() );
    // そろった: 壁は消えた(動かした元)ので、近くをベイクし直す。一度だけ
    plan( false, true );
    CHECK( updated( planner ) == std::vector<u32>{ local( 0, 0, 0 ), local( 0, 1, 0 ), local( 0, 0, 1 ), local( 0, 1, 1 ) } );
    CHECK( planner.resident( 3 )[ 0 ].accepted.empty() );
    for( int i = 0; i < 2; ++i )
    {
        plan( false, true );
        CHECK( planner.updates().size() == 4 );   // 動かす 2 回 + 1 回の残り
    }
    plan( false, true );
    CHECK( planner.updates().empty() );
    CHECK( planner.complete( 3 ) );
}

TEST_CASE( "ライトプローブ: ボリュームの配置がファイルと違えばベイクする。インデックスを読み込み中のボリュームは使わない" )
{
    probe_files files;
    box_file{ .volume = guid{ 9, 2 }, .brick = guid{ 9, 102 } }.add_to( files );
    box_file{ .volume = guid{ 9, 3 }, .brick = guid{ 9, 103 } }.add_to( files );
    files.finish();
    const light_probe_asset probes = files.load( guid{ 9, 2 } );

    light_probe_planner planner;
    std::vector<light_probe_volume> volumes = { box( 1, probes, glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, 1.0f, 0.0f ) ) ) };
    planner.plan( volumes, at( {}, false, noon, &*files.bricks ), small_settings );
    CHECK( planner.updates().size() == 4 );
    CHECK( files.bricks->loading_count() == 0 );   // 形が違うのでブリックは読まない
    CHECK( state_of( planner.uploads()[ 0 ].bytes, 0 ) == 0.0f );

    // ボリュームを動かすと初めからやり直す(同じスロットを使い直す)。今度はファイルと同じ
    volumes[ 0 ].world = glm::mat4( 1.0f );
    planner.plan( volumes, at( {}, false, noon, &*files.bricks ), small_settings );
    CHECK( planner.index_rewrite() );
    CHECK( planner.uploads().empty() );
    files.finish_loads();
    planner.plan( volumes, at( {}, false, noon, &*files.bricks ), small_settings );
    REQUIRE( planner.uploads().size() == 1 );
    CHECK( planner.uploads()[ 0 ].first_probe == 0 );
    CHECK( state_of( planner.uploads()[ 0 ].bytes, 0 ) == 1.0f );
    CHECK( planner.updates().empty() );

    // 読み込み中のインデックス(update() を呼んでいない)のボリュームは、読み終わるまで使わない
    const light_probe_asset loading = files.assets->load( guid{ 9, 3 } );
    REQUIRE( loading.state() == asset::asset_state::loading );
    volumes.push_back( box( 2, loading, glm::translate( glm::mat4( 1.0f ), glm::vec3( 0.0f, 0.0f, 3.0f ) ) ) );
    planner.plan( volumes, at( {}, false, noon, &*files.bricks ), small_settings );
    CHECK( planner.records().size() == 1 );
    CHECK( planner.statistics().loading == 1 );
    while( loading.state() == asset::asset_state::loading )
    {
        files.assets->update();
    }
    planner.plan( volumes, at( {}, false, noon, &*files.bricks ), small_settings );
    REQUIRE( planner.records().size() == 2 );
    CHECK( planner.records()[ 1 ].key == 2 );
    CHECK( index_header( planner ).volume_count == 2 );
    // ブリックは別のスロット
    const std::vector<light_probe_resident_brick> a = planner.resident( 1 );
    const std::vector<light_probe_resident_brick> b = planner.resident( 2 );
    REQUIRE( a.size() == 1 );
    REQUIRE( b.size() == 1 );
    CHECK( a[ 0 ].slot != b[ 0 ].slot );
}

TEST_CASE( "ライトプローブ: カメラの近くのブリックだけを置き、離れたら外す。読み込んでいないブリックはインデックスの粗い代わりを使う" )
{
    // 32 × 1 × 1(間隔 1)= ブリック 8 個。x = -16 から 4 m ずつ
    probe_files files;
    lpf::brick_entry far_entry = {};
    far_entry.index = 7;
    far_entry.flags = lpf::brick_ambient;
    far_entry.brick = guid{ 9, 107 };   // 読み込まない(遠い)
    const std::array<u16, 4> half{ glm::packHalf1x16( 0.25f ), glm::packHalf1x16( 0.5f ), glm::packHalf1x16( 1.0f ), 0 };
    for( auto& axis : far_entry.ambient )
    {
        std::copy( half.begin(), half.end(), axis );
    }
    const glm::vec3 size( 32.0f, 1.0f, 1.0f );
    files.add_volume( guid{ 9, 7 }, make_info( glm::uvec3( 32, 1, 1 ), size, glm::mat4( 1.0f ) ), std::span( &far_entry, 1 ) );
    files.finish();
    const light_probe_asset probes = files.load( guid{ 9, 7 } );

    light_probe_settings settings = small_settings;
    settings.max_probes = 3 * 64;
    settings.stream_distance = 2.0f;   // 1 つの軸に 2 ブリックまで置きうる
    const std::vector<light_probe_volume> volumes = { { .key = 5, .size = size, .probes = probes } };
    REQUIRE( light_probe_spacing( volumes, settings ) == 1.0f );
    light_probe_planner planner;
    const auto bricks_of = [ & ] {
        std::vector<u32> out;
        for( const light_probe_resident_brick& b : planner.resident( 5 ) )
        {
            out.push_back( b.index );
        }
        return out;
    };
    // 左の端: ブリック 0 だけ(1 は 4 m 先)
    planner.plan( volumes, at( {}, false, noon, &*files.bricks, glm::vec3( -16.0f, 0.0f, 0.0f ) ), settings );
    CHECK( bricks_of() == std::vector<u32>{ 0 } );
    CHECK( table_of( planner, 0, 7 ) == ( shader::light_probe_no_slot | shader::light_probe_ambient_bit ) );   // 遠い: 粗い代わり
    CHECK( table_of( planner, 0, 3 ) == shader::light_probe_no_slot );                                        // 値が無い
    const shader::light_probe_ambient ambient =
        read_index<shader::light_probe_ambient>( planner, index_volume( planner, 0 ).ambient_offset + 7 * sizeof( shader::light_probe_ambient ) );
    CHECK( glm::unpackHalf1x16( static_cast<u16>( ambient.axes[ 2 ].x >> 16 ) ) == 0.5f );   // +Y の g
    // 境目: ブリック 0 と 1
    planner.plan( volumes, at( {}, false, noon, &*files.bricks, glm::vec3( -12.0f, 0.0f, 0.0f ) ), settings );
    CHECK( bricks_of() == std::vector<u32>{ 0, 1 } );
    CHECK_FALSE( planner.index_rewrite() );
    CHECK_FALSE( planner.index_writes().empty() );
    // 少し離れても、外す距離(stream_distance × unload_ratio = 2.5 m)までは残す
    planner.plan( volumes, at( {}, false, noon, &*files.bricks, glm::vec3( -9.5f, 0.0f, 0.0f ) ), settings );
    CHECK( bricks_of() == std::vector<u32>{ 0, 1, 2 } );   // 0 は 2.5 m 先(stream_distance より遠い)が残る。2 は 1.5 m 先で足す
    // 真ん中: ブリック 3 と 4。0 〜 2 は外す(スロットは使い回す)
    planner.plan( volumes, at( {}, false, noon, &*files.bricks, glm::vec3( 0.0f ) ), settings );
    CHECK( bricks_of() == std::vector<u32>{ 3, 4 } );
    CHECK( table_of( planner, 0, 0 ) == shader::light_probe_no_slot );
    u32 used = 0;
    for( u32 slot = 0; slot < 3; ++slot )
    {
        used += slot_of( planner, slot ).volume == 0u ? 1u : 0u;
    }
    CHECK( used == 2 );
    // 右の端: インデックスにあるブリック 7 を読み込もうとする(ファイルが見つからないのでベイクする)
    planner.plan( volumes, at( {}, false, noon, &*files.bricks, glm::vec3( 16.0f, 0.0f, 0.0f ) ), settings );
    CHECK( bricks_of() == std::vector<u32>{ 7 } );
    CHECK( table_of( planner, 0, 7 ) != ( shader::light_probe_no_slot | shader::light_probe_ambient_bit ) );
    CHECK_FALSE( planner.updates().empty() );
}

TEST_CASE( "ライトプローブ: 太陽・環境が変われば置いているブリックをベイクし直す。光が決まるまでは待ち、ファイルの光と違えばやり直す" )
{
    light_probe_lighting sunset = noon;
    sunset.sun_direction = glm::normalize( glm::vec3( 1.0f, -0.2f, 0.0f ) );
    probe_files files;
    box_file baked_at_noon{ .volume = guid{ 9, 4 }, .brick = guid{ 9, 104 }, .lighting = noon.to_info() };
    const float inside = -1.0f;
    std::memcpy( baked_at_noon.probes.data() + 12, &inside, 4 );   // プローブ 0 は物の中
    baked_at_noon.add_to( files );
    box_file{ .volume = guid{ 9, 5 }, .brick = guid{ 9, 105 }, .lighting = sunset.to_info() }.add_to( files );
    box_file{ .volume = guid{ 9, 6 }, .brick = guid{ 9, 106 } }.add_to( files );
    files.finish();
    const light_probe_asset noon_file = files.load( guid{ 9, 4 } );
    const light_probe_asset sunset_file = files.load( guid{ 9, 5 } );
    const light_probe_asset without_lighting = files.load( guid{ 9, 6 } );

    light_probe_planner planner;
    const auto plan = [ & ]( const std::vector<light_probe_volume>& volumes, std::optional<light_probe_lighting> lighting ) {
        planner.plan( volumes, at( {}, false, lighting, &*files.bricks ), small_settings );
        if( files.bricks->loading_count() > 0 )
        {
            files.finish_loads();
            planner.plan( volumes, at( {}, false, lighting, &*files.bricks ), small_settings );
        }
    };
    std::vector<light_probe_volume> volumes = { box( 1, noon_file ) };
    // 光が決まらない間(環境マップの読み込み中)は値を送るだけで、ベイクしない
    plan( volumes, std::nullopt );
    REQUIRE( planner.uploads().size() == 1 );
    CHECK( state_of( planner.uploads()[ 0 ].bytes, 0 ) == -1.0f );   // 物の中のマークはそのまま
    CHECK( state_of( planner.uploads()[ 0 ].bytes, 1 ) == 1.0f );
    CHECK( planner.updates().empty() );
    CHECK_FALSE( planner.resident( 1 )[ 0 ].lighting->matches( sunset ) );

    plan( volumes, noon );
    CHECK( planner.updates().empty() );   // ファイルと同じ光

    light_probe_lighting brighter = noon;
    brighter.sun_illuminance *= 1.005f;   // 0.5% は同じとみなす
    plan( volumes, brighter );
    CHECK( planner.updates().empty() );

    plan( volumes, sunset );
    CHECK( planner.updates().size() == 4 );
    CHECK_FALSE( planner.complete( 1 ) );
    u32 total = 4;
    for( int i = 0; i < 20 && !planner.complete( 1 ); ++i )
    {
        plan( volumes, sunset );
        total += static_cast<u32>( planner.updates().size() );
    }
    CHECK( total == box_probes * 2 );   // bounces 回(形は同じなので動かさない)
    CHECK( planner.resident( 1 )[ 0 ].lighting->matches( sunset ) );

    // ファイルの光が今と違う: 値は送るが、すべてベイクし直す
    volumes = { box( 2, sunset_file ) };
    plan( volumes, noon );
    CHECK( state_of( planner.uploads()[ 0 ].bytes, 0 ) == 1.0f );
    CHECK( planner.updates().size() == 4 );
    CHECK_FALSE( planner.updates()[ 0 ].relocate );

    // 光の無いファイルは、今の光でベイクしたとみなす
    volumes = { box( 3, without_lighting ) };
    plan( volumes, noon );
    CHECK( planner.updates().empty() );
    CHECK( planner.resident( 3 )[ 0 ].lighting->matches( noon ) );
}

TEST_CASE( "ライトプローブ: dynamic のボリュームは、光が変わってもベイクし直さず、撮り直して前の値と混ぜ続け、残りが 5% を下回ったら止める" )
{
    light_probe_lighting sunset = noon;
    sunset.sun_direction = glm::normalize( glm::vec3( 1.0f, -0.2f, 0.0f ) );
    probe_files files;
    box_file{ .volume = guid{ 9, 9 }, .brick = guid{ 9, 109 }, .lighting = noon.to_info() }.add_to( files );
    files.finish();
    const light_probe_asset probes = files.load( guid{ 9, 9 } );
    light_probe_planner planner;
    std::vector<light_probe_volume> volumes = { box( 3, probes ) };
    volumes[ 0 ].mode = light_probe_mode::dynamic;
    const auto plan = [ & ]( const light_probe_lighting& lighting, std::span<const lpf::static_signature> statics = {}, bool changed = false ) {
        planner.plan( volumes, at( statics, changed, lighting, &*files.bricks ), small_settings );
    };
    plan( noon );
    files.finish_loads();
    plan( noon );
    CHECK( planner.updates().empty() );   // ファイルと同じ光
    CHECK( planner.complete( 3 ) );

    // 光が変わった: 置き換えず、混ぜる撮り直し(動かさない)
    plan( sunset );
    REQUIRE( planner.updates().size() == 4 );
    for( const light_probe_update& u : planner.updates() )
    {
        CHECK_FALSE( u.relocate );
        CHECK( u.blend == doctest::Approx( 0.15f ) );
    }
    CHECK( planner.statistics().refreshing == 1 );
    CHECK( planner.complete( 3 ) );   // ベイクの残りは無い(撮り直しは数えない)
    u32 total = 4;
    int frames = 1;
    while( !planner.updates().empty() && frames < 200 )
    {
        plan( sunset );
        total += static_cast<u32>( planner.updates().size() );
        ++frames;
    }
    // 0.85^19 < 0.05: 19 巡 × 16 個
    CHECK( total == 19 * box_probes );
    plan( sunset );
    CHECK( planner.updates().empty() );   // 光が止まれば止まる

    // 静的な物が変わった所は、dynamic でも置き換えるベイク(動かすところから)
    const std::array wall = { static_signature_of( glm::vec3( 2.5f, 0.0f, 0.0f ), 0.3f, 1 ) };
    plan( sunset, wall, true );
    REQUIRE_FALSE( planner.updates().empty() );
    CHECK( planner.updates()[ 0 ].relocate );
    CHECK( planner.updates()[ 0 ].blend == 1.0f );

    // mode を変えると初めからやり直す
    volumes[ 0 ].mode = light_probe_mode::baked;
    plan( sunset );
    CHECK( planner.index_rewrite() );
}

TEST_CASE( "ライトプローブ: ブリックの初めの値は数フレームに分けて送り、送り終えるまで使わない" )
{
    light_probe_planner planner;
    light_probe_settings settings = small_settings;
    settings.max_upload_bytes = 20 * lpf::probe_bytes;
    const std::vector<light_probe_volume> volumes = { box( 1 ) };
    for( u32 first = 0; first < 60; first += 20 )
    {
        planner.plan( volumes, at( {}, false ), settings );
        REQUIRE( planner.uploads().size() == 1 );
        CHECK( planner.uploads()[ 0 ].first_probe == first );
        CHECK( planner.uploads()[ 0 ].bytes.size() == 20 * lpf::probe_bytes );
        CHECK( planner.updates().empty() );
        CHECK( planner.statistics().loading == 1 );
        CHECK( table_of( planner, 0, 0 ) == shader::light_probe_no_slot );
    }
    planner.plan( volumes, at( {}, false ), settings );
    REQUIRE( planner.uploads().size() == 1 );
    CHECK( planner.uploads()[ 0 ].first_probe == 60 );
    CHECK( planner.uploads()[ 0 ].bytes.size() == 4 * lpf::probe_bytes );
    CHECK( planner.updates().size() == 4 );
    CHECK( table_of( planner, 0, 0 ) == 0u );
}
