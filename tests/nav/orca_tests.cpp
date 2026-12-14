#include "nav/orca.h"   // engine/src(ne::nav の実装)

#include <doctest/doctest.h>

#include <glm/glm.hpp>

#include <array>

using namespace ne;
using namespace ne::nav;

TEST_CASE( "orca: 相手がいなければ進みたい速度(長さは max_speed まで)" )
{
    orca::workspace work;
    const orca::agent self{ .preferred = { 1.0f, 0.0f }, .radius = 0.5f, .max_speed = 2.0f };
    CHECK( orca::solve( self, std::span( &self, 1 ), {}, 1.5f, 1.0f / 30.0f, work ) == glm::vec2( 1.0f, 0.0f ) );
    const orca::agent fast{ .preferred = { 3.0f, 4.0f }, .radius = 0.5f, .max_speed = 1.0f };
    const glm::vec2 v = orca::solve( fast, std::span( &fast, 1 ), {}, 1.5f, 1.0f / 30.0f, work );
    CHECK( glm::length( v ) == doctest::Approx( 1.0f ) );
    CHECK( v.x == doctest::Approx( 0.6f ) );
}

TEST_CASE( "orca: 正面から来る相手とはぶつからない速度にし、同じ優先度なら半分ずつ譲る" )
{
    orca::workspace work;
    const std::array<orca::agent, 2> agents{ orca::agent{ .position = { -2.0f, 0.0f },
                                                          .velocity = { 1.0f, 0.0f },
                                                          .preferred = { 1.0f, 0.0f },
                                                          .radius = 0.5f,
                                                          .max_speed = 1.0f },
                                             orca::agent{ .position = { 2.0f, 0.01f },
                                                          .velocity = { -1.0f, 0.0f },
                                                          .preferred = { -1.0f, 0.0f },
                                                          .radius = 0.5f,
                                                          .max_speed = 1.0f } };
    const std::array<u32, 1> other_of_first{ 1 };
    const std::array<u32, 1> other_of_second{ 0 };
    const glm::vec2 a = orca::solve( agents[ 0 ], agents, other_of_first, 4.0f, 1.0f / 30.0f, work );
    const glm::vec2 b = orca::solve( agents[ 1 ], agents, other_of_second, 4.0f, 1.0f / 30.0f, work );
    CHECK( std::abs( a.y ) > 0.05f );   // 横へよける
    CHECK( a.y * b.y < 0.0f );          // 互いに逆へ
    CHECK( std::abs( a.y ) == doctest::Approx( std::abs( b.y ) ).epsilon( 0.05 ) );

    // 4 秒動かしても半径の和より近づかない
    glm::vec2 pa = agents[ 0 ].position, pb = agents[ 1 ].position;
    for( int i = 0; i < 4 * 30; ++i )
    {
        std::array<orca::agent, 2> now = agents;
        now[ 0 ].position = pa;
        now[ 1 ].position = pb;
        const glm::vec2 va = orca::solve( now[ 0 ], now, other_of_first, 4.0f, 1.0f / 30.0f, work );
        const glm::vec2 vb = orca::solve( now[ 1 ], now, other_of_second, 4.0f, 1.0f / 30.0f, work );
        pa += va / 30.0f;
        pb += vb / 30.0f;
        CHECK( glm::distance( pa, pb ) > 0.98f );
    }
}

TEST_CASE( "orca: 優先度の高い相手(障害物)は譲らず、低いほうがよける" )
{
    orca::workspace work;
    const std::array<orca::agent, 2> agents{ orca::agent{ .position = { -2.0f, 0.0f },
                                                          .velocity = { 1.0f, 0.0f },
                                                          .preferred = { 1.0f, 0.0f },
                                                          .radius = 0.5f,
                                                          .max_speed = 1.0f },
                                             orca::agent{ .position = { 2.0f, 0.0f },
                                                          .velocity = { -1.0f, 0.0f },
                                                          .preferred = { -1.0f, 0.0f },
                                                          .radius = 0.5f,
                                                          .max_speed = 1.0f,
                                                          .priority = 1e6f } };
    const std::array<u32, 1> other_of_first{ 1 };
    const std::array<u32, 1> other_of_second{ 0 };
    const glm::vec2 low = orca::solve( agents[ 0 ], agents, other_of_first, 4.0f, 1.0f / 30.0f, work );
    const glm::vec2 high = orca::solve( agents[ 1 ], agents, other_of_second, 4.0f, 1.0f / 30.0f, work );
    CHECK( glm::distance( high, agents[ 1 ].preferred ) < 1e-3f );
    CHECK( glm::distance( low, agents[ 0 ].preferred ) > 0.1f );
}
