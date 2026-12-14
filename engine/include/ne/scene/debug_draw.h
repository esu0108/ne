#pragma once

// デバッグ描画: 線で形を描く(当たり判定、光の範囲、ボーン、カメラの視錐台など)。ゲームスレッドで、フレームごとに足す。
//
//   scene::debug_draw& debug = rt.debug_draw();
//   debug.line( a, b, { .color = scene::debug_color::red } );
//   debug.sphere( center, 0.5f, { .duration = 2.0f } );                 // 2 秒残す
//   debug.box( pose, half_extents, { .depth_test = false } );            // 物の陰でも見える
//
// 描くのは描画機能 ne.debug_draw(トーンマッピングの後の scene_color に重ねる。色は表示の線形の値で、露出は掛からない)。
// app::run() がフレームの終わりに take() で取り出し、view.parameters の scene::debug_lines で描画スレッドへ渡す。
// 形の線を出す関数: scene::draw_lights() / draw_cameras()(このヘッダー)、physics::draw_colliders()、nav の draw_nav_*()(ne/nav/debug_draw.h)。
//
// scene に置くのは、anim・physics など描画を知らないモジュールからも描けるようにするため(線を集めるだけで GPU を使わない)。

#include "ne/core/types.h"
#include "ne/scene/components.h"

#include <entt/entity/entity.hpp>
#include <entt/entity/fwd.hpp>
#include <glm/glm.hpp>

#include <vector>

namespace ne::scene
{
    namespace debug_color
    {
        inline constexpr glm::vec4 white = { 1.0f, 1.0f, 1.0f, 1.0f };
        inline constexpr glm::vec4 red = { 1.0f, 0.2f, 0.2f, 1.0f };
        inline constexpr glm::vec4 green = { 0.3f, 1.0f, 0.3f, 1.0f };
        inline constexpr glm::vec4 blue = { 0.3f, 0.5f, 1.0f, 1.0f };
        inline constexpr glm::vec4 yellow = { 1.0f, 0.9f, 0.2f, 1.0f };
        inline constexpr glm::vec4 cyan = { 0.2f, 0.9f, 1.0f, 1.0f };
        inline constexpr glm::vec4 magenta = { 1.0f, 0.3f, 1.0f, 1.0f };
        inline constexpr glm::vec4 gray = { 0.5f, 0.5f, 0.5f, 1.0f };
    }

    struct debug_style
    {
        glm::vec4 color = debug_color::white;   // 線の色(線形の RGBA。a は不透明度)
        float duration = 0.0f;                  // 線を残す秒数(0 ならこのフレームだけ)
        bool depth_test = true;                 // 物の陰では隠す(false なら物の陰でも見える)
        float width = 2.0f;                     // 線の太さ(物理ピクセル。端はアンチエイリアスで滑らかにする)
    };

    // 線の頂点(GPU の並び。2 つで1本。太さは1本目の頂点のもの)
    struct debug_vertex
    {
        glm::vec3 position;
        u32 color;     // 線の色(RGBA8。R が下位のバイト)
        float width;   // 線の太さ(物理ピクセル)
    };
    static_assert( sizeof( debug_vertex ) == 20 );

    // 1 フレームに描く線(view.parameters に入れる型)
    struct debug_lines
    {
        std::vector<debug_vertex> depth_tested;   // 物の陰で隠れる線
        std::vector<debug_vertex> overlay;        // 物の陰でも隠れない線
        bool empty() const noexcept { return depth_tested.empty() && overlay.empty(); }
    };

    class debug_draw
    {
    public:
        void line( const glm::vec3& a, const glm::vec3& b, const debug_style& style = {} );
        void arrow( const glm::vec3& from, const glm::vec3& to, const debug_style& style = {} );   // 矢印を足す(to の側に小さな矢じり)
        void axes( const glm::mat4& world, float length = 1.0f, const debug_style& style = {} );   // world の 3 つの軸を足す(X 赤、Y 緑、Z 青。style の色は使わない)
        void box( const glm::mat4& world, const glm::vec3& half_extents, const debug_style& style = {} );   // ボックスを足す(中心が world の原点。half_extents は半分の大きさ)
        void sphere( const glm::vec3& center, float radius, const debug_style& style = {} );                // 球を足す(3 つの軸の周りの円で描く)
        void circle( const glm::vec3& center, const glm::vec3& normal, float radius, const debug_style& style = {} );
        // center + cos t × axis_x + sin t × axis_y の楕円(行列で変換した円: 軸は半径の向きと長さ)
        void ellipse( const glm::vec3& center, const glm::vec3& axis_x, const glm::vec3& axis_y, const debug_style& style = {} );
        // ローカルの Y 軸に沿うカプセル(中心が world の原点。half_height は円柱の部分の高さの半分)
        void capsule( const glm::mat4& world, float half_height, float radius, const debug_style& style = {} );
        // 頂点が world の原点で -Z へ開く円錐(スポットライト)。angle は半角
        void cone( const glm::mat4& world, float length, float angle, const debug_style& style = {} );
        // カメラの視錐台(world はカメラのトランスフォーム。-Z を向く)
        void frustum( const glm::mat4& world, float vertical_fov, float aspect, float near_plane, float far_plane, const debug_style& style = {} );
        // XZ 平面の格子(center を中心に、1辺 cells × spacing)
        void grid( const glm::vec3& center, u32 cells, float spacing, const debug_style& style = {} );

        // 描く線を取り出す。このフレームだけのものは消え、時間の付いたものは delta_time だけ減らして残す(app::run() が呼ぶ)
        debug_lines take( float delta_time );

        void clear();   // すべての線を消す(時間の付いたものも)
        bool enabled() const noexcept { return m_enabled; }
        void set_enabled( bool on ) noexcept { m_enabled = on; }   // 描くかを切り替える(false の間は足しても捨てる)

    private:
        struct timed_batch
        {
            std::vector<debug_vertex> vertices;
            float remaining = 0.0f;
            bool depth_test = true;
        };

        // 線の色(RGBA8)と太さ
        struct ink
        {
            u32 color;
            float width;
        };
        static ink ink_of( const debug_style& style ) noexcept;

        // style に合わせて書く先(このフレームの並びか、時間の付いた並び)
        std::vector<debug_vertex>& target( const debug_style& style );
        void segment( std::vector<debug_vertex>& out, const glm::vec3& a, const glm::vec3& b, ink color );
        struct arc_shape;   // 円弧の形(debug_draw.cpp)
        void arc( std::vector<debug_vertex>& out, const arc_shape& shape, ink color );

        debug_lines m_frame;
        std::vector<timed_batch> m_timed;
        bool m_enabled = true;
    };

    // 点光源の範囲(球)とスポットライトの円錐を描く
    void draw_lights( const entt::registry& registry, debug_draw& debug, const debug_style& style = { .color = debug_color::yellow } );
    // camera を持つエンティティの視錐台(near から far まで。縦横比は aspect)。skip は描かないカメラ(今見ているものなど)
    void draw_cameras( const entt::registry& registry, debug_draw& debug, float aspect, float far_plane = 10.0f, entt::entity skip = entt::null,
                       const debug_style& style = { .color = debug_color::cyan } );
}
