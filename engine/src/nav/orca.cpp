#include "orca.h"

#include <algorithm>
#include <cmath>

namespace ne::nav::orca
{
    namespace
    {
        constexpr float epsilon = 1e-5f;

        float det( const glm::vec2& a, const glm::vec2& b ) noexcept { return a.x * b.y - a.y * b.x; }

        // 線 index の上で、それより前の線と半径の円を満たす点を求める
        bool linear_program1( const std::vector<orca::line>& lines, std::size_t index, float radius, const glm::vec2& optimal, bool direction_optimal,
                              glm::vec2& out )
        {
            const orca::line& base = lines[ index ];
            const float dot_product = glm::dot( base.point, base.direction );
            const float discriminant = dot_product * dot_product + radius * radius - glm::dot( base.point, base.point );
            if( discriminant < 0.0f )
            {
                return false;   // 円が線に届かない
            }
            const float root = std::sqrt( discriminant );
            float t_left = -dot_product - root;
            float t_right = -dot_product + root;
            for( std::size_t i = 0; i < index; ++i )
            {
                const float denominator = det( base.direction, lines[ i ].direction );
                const float numerator = det( lines[ i ].direction, base.point - lines[ i ].point );
                if( std::abs( denominator ) <= epsilon )
                {
                    if( numerator < 0.0f )
                    {
                        return false;   // 平行で、許される側に無い
                    }
                    continue;
                }
                const float t = numerator / denominator;
                if( denominator >= 0.0f )
                {
                    t_right = std::min( t_right, t );
                }
                else
                {
                    t_left = std::max( t_left, t );
                }
                if( t_left > t_right )
                {
                    return false;
                }
            }
            if( direction_optimal )
            {
                out = base.point + base.direction * ( glm::dot( optimal, base.direction ) > 0.0f ? t_right : t_left );
            }
            else
            {
                out = base.point + base.direction * std::clamp( glm::dot( base.direction, optimal - base.point ), t_left, t_right );
            }
            return true;
        }

        // すべての線と半径の円を満たし、optimal に一番近い点。満たせない最初の線の番号(満たせれば lines.size())
        std::size_t linear_program2( const std::vector<orca::line>& lines, float radius, const glm::vec2& optimal, bool direction_optimal, glm::vec2& out )
        {
            if( direction_optimal )
            {
                out = optimal * radius;
            }
            else if( glm::dot( optimal, optimal ) > radius * radius )
            {
                out = glm::normalize( optimal ) * radius;
            }
            else
            {
                out = optimal;
            }
            for( std::size_t i = 0; i < lines.size(); ++i )
            {
                if( det( lines[ i ].direction, lines[ i ].point - out ) > 0.0f )
                {
                    const glm::vec2 kept = out;
                    if( !linear_program1( lines, i, radius, optimal, direction_optimal, out ) )
                    {
                        out = kept;
                        return i;
                    }
                }
            }
            return lines.size();
        }

        // 満たせないとき: 破る量の最大が一番小さい速度
        void linear_program3( const std::vector<orca::line>& lines, std::size_t begin, float radius, glm::vec2& out, std::vector<orca::line>& projected )
        {
            float distance = 0.0f;
            for( std::size_t i = begin; i < lines.size(); ++i )
            {
                if( det( lines[ i ].direction, lines[ i ].point - out ) <= distance )
                {
                    continue;
                }
                projected.clear();
                for( std::size_t j = 0; j < i; ++j )
                {
                    orca::line l;
                    const float determinant = det( lines[ i ].direction, lines[ j ].direction );
                    if( std::abs( determinant ) <= epsilon )
                    {
                        if( glm::dot( lines[ i ].direction, lines[ j ].direction ) > 0.0f )
                        {
                            continue;   // 同じ向き
                        }
                        l.point = 0.5f * ( lines[ i ].point + lines[ j ].point );
                    }
                    else
                    {
                        l.point = lines[ i ].point + lines[ i ].direction * ( det( lines[ j ].direction, lines[ i ].point - lines[ j ].point ) / determinant );
                    }
                    const glm::vec2 d = lines[ j ].direction - lines[ i ].direction;
                    if( glm::dot( d, d ) <= epsilon * epsilon )
                    {
                        continue;
                    }
                    l.direction = glm::normalize( d );
                    projected.push_back( l );
                }
                const glm::vec2 kept = out;
                if( linear_program2( projected, radius, glm::vec2( -lines[ i ].direction.y, lines[ i ].direction.x ), true, out ) < projected.size() )
                {
                    out = kept;   // 数値の誤差でだけ起きる。前の値のまま
                }
                distance = det( lines[ i ].direction, lines[ i ].point - out );
            }
        }
    }

    glm::vec2 solve( const agent& self, std::span<const agent> all, std::span<const u32> neighbors, float time_horizon, float delta_time,
                     workspace& work )
    {
        work.lines.clear();
        const float inv_horizon = 1.0f / time_horizon;
        for( const u32 n : neighbors )
        {
            const agent& other = all[ n ];
            const float combined = self.radius + other.radius;
            const glm::vec2 relative_position = other.position - self.position;
            const glm::vec2 relative_velocity = self.velocity - other.velocity;
            const float dist2 = glm::dot( relative_position, relative_position );
            orca::line l;
            glm::vec2 u( 0.0f );
            if( dist2 > combined * combined )
            {
                const glm::vec2 w = relative_velocity - inv_horizon * relative_position;   // 切り取った円錐の中心から
                const float w_length2 = glm::dot( w, w );
                const float dot1 = glm::dot( w, relative_position );
                if( dot1 < 0.0f && dot1 * dot1 > combined * combined * w_length2 )
                {
                    const float w_length = std::sqrt( w_length2 );   // 円の部分に出る
                    const glm::vec2 unit = w / w_length;
                    l.direction = glm::vec2( unit.y, -unit.x );
                    u = ( combined * inv_horizon - w_length ) * unit;
                }
                else
                {
                    const float leg = std::sqrt( dist2 - combined * combined );   // 脚に出る
                    if( det( relative_position, w ) > 0.0f )
                    {
                        l.direction = glm::vec2( relative_position.x * leg - relative_position.y * combined,
                                                    relative_position.x * combined + relative_position.y * leg ) /
                                         dist2;
                    }
                    else
                    {
                        l.direction = -glm::vec2( relative_position.x * leg + relative_position.y * combined,
                                                     -relative_position.x * combined + relative_position.y * leg ) /
                                         dist2;
                    }
                    u = glm::dot( relative_velocity, l.direction ) * l.direction - relative_velocity;
                }
            }
            else   // もう重なっている: このステップで離れる
            {
                const float inv_step = 1.0f / delta_time;
                const glm::vec2 w = relative_velocity - inv_step * relative_position;
                const float w_length = std::max( std::sqrt( glm::dot( w, w ) ), epsilon );
                const glm::vec2 unit = w / w_length;
                l.direction = glm::vec2( unit.y, -unit.x );
                u = ( combined * inv_step - w_length ) * unit;
            }
            const float share = other.priority / ( self.priority + other.priority );   // 優先度の低いほうが多く譲る
            l.point = self.velocity + share * u;
            work.lines.push_back( l );
        }
        glm::vec2 out( 0.0f );
        if( const std::size_t failed = linear_program2( work.lines, self.max_speed, self.preferred, false, out ); failed < work.lines.size() )
        {
            linear_program3( work.lines, failed, self.max_speed, out, work.projected );
        }
        return out;
    }
}
