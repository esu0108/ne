#pragma once

// ベジェ曲線の計算(CPU)。draw_list::add_bezier() / add_quadratic() が描くのと同じ曲線。
//
// - 点・向き・曲線を囲む四角・長さ、点から一番近い所(エディタで乗っている線を選ぶ)、折れ線にする。
// - to_quadratics(): 3次曲線を、誤差 tolerance 以下の2次曲線のつながりに分ける(draw_list が描くときに使う。
//   2次曲線までの距離はピクセルシェーダーで閉じた式で求められる)。

#include "ne/core/math.h"
#include "ne/core/types.h"
#include "ne/ui/draw_list.h"

#include <span>
#include <vector>

namespace ne::ui
{
    // 2次のベジェ曲線(p0 → p2。p1 は制御点)
    struct quadratic_bezier
    {
        glm::vec2 p0 = glm::vec2( 0.0f );
        glm::vec2 p1 = glm::vec2( 0.0f );
        glm::vec2 p2 = glm::vec2( 0.0f );

        glm::vec2 point( float t ) const noexcept;
        glm::vec2 derivative( float t ) const noexcept;
        float length() const noexcept;   // 長さ(ガウス・ルジャンドルの 5 点で求める)
    };

    // 3次のベジェ曲線(p0 → p3。p1・p2 は制御点)
    struct cubic_bezier
    {
        glm::vec2 p0 = glm::vec2( 0.0f );
        glm::vec2 p1 = glm::vec2( 0.0f );
        glm::vec2 p2 = glm::vec2( 0.0f );
        glm::vec2 p3 = glm::vec2( 0.0f );

        glm::vec2 point( float t ) const noexcept;
        glm::vec2 derivative( float t ) const noexcept;
        glm::vec2 tangent( float t ) const noexcept;   // t の点での長さ 1 の向き(制御点が重なっていても、次の点への向きを返す)
        rect bounds() const noexcept;                  // 曲線を囲む一番小さい四角(制御点ではなく、曲線そのものを囲む)
        float length() const noexcept;
        cubic_bezier part( float t0, float t1 ) const noexcept;   // [t0, t1] の部分の曲線
    };

    // 点から曲線までの一番近い所
    struct bezier_hit
    {
        float distance = 0.0f;
        float t = 0.0f;
        glm::vec2 point = glm::vec2( 0.0f );
    };

    // 点に一番近い所(曲線を 32 に分けて近い所を探し、ニュートン法で詰める)
    bezier_hit closest_point( const cubic_bezier& curve, glm::vec2 p ) noexcept;
    bezier_hit closest_point( const quadratic_bezier& curve, glm::vec2 p ) noexcept;

    // 誤差 tolerance 以下の2次曲線のつながり(t を等しく分ける。最大 max_count 本)。返すのは本数
    u32 quadratic_count( const cubic_bezier& curve, float tolerance, u32 max_count = 32 ) noexcept;
    void to_quadratics( const cubic_bezier& curve, u32 count, std::span<quadratic_bezier> out ) noexcept;

    // 誤差 tolerance 以下の折れ線(始点と終点を含む)を out の後ろに足す
    void flatten( const cubic_bezier& curve, float tolerance, std::vector<glm::vec2>& out );

    // ノードエディタの線: from(出力)から to(入力)へ、両端で横向きの接線(強さは横の距離の半分。近ければ min_reach)
    cubic_bezier horizontal_wire( glm::vec2 from, glm::vec2 to, float min_reach = 40.0f ) noexcept;
}
