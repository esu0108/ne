#pragma once

// 環境マップの撮影のツール(シーンのワークスペース。editor_app.cpp が持つ)。メニューの「ライティング → 環境マップを作る」から:
//
// - start(): シーンの scene::environment_capture を持つエンティティを全部、順に撮る(プレイしていない間)
// - update(): 毎フレーム。撮る所ごとに、6 面のビュー(render::cube_face_view()、縦の画角 90°)をシーンのパネルのパイプラインで
//   テクスチャに描かせ(frame_packet::offscreen_views。parameters に render::environment_capture_request と render::still_view)、
//   ne.environment_capture が読み戻した面(render_result::frame_outputs の render::environment_capture_results)を集める。
//   6 面そろえば、パノラマ(面の一辺の 4 倍 × 2 倍)の .hdr の中身をジョブで作り(無ければその場で)、environment_capture::file に
//   書いて(空ならシーンの隣の <シーン>_<エンティティの名前>.hdr に決めて file に入れる。write_baked_source()。書き直すなら前の GUID の
//   まま)変換を頼む
// - assets_cooked(): 変換し終えたら、そのエンティティの environment_capture::environment(と environment_light::environment)に入れる
//   (file と同じくシーンの変化なので、元に戻すの記録に乗る)。Windows のエディタは asset_cooker が GPU でベイクする。ベイクできない
//   ビルド(asset_cooker が断る)では待たずに今入れる(次のビルドで変換されると読める)
// - 結果が届かないときは、しばらくして諦める。使えるのは、ゲームが app::environment_module を使うとき(コンポーネントが登録されている)だけ

#include "ne/app/application.h"
#include "ne/app/view_target.h"
#include "ne/asset/asset_database.h"
#include "ne/core/result.h"
#include "ne/job/job.h"
#include "ne/render/environment_capture.h"
#include "ne/scene/component_registry.h"

#include <entt/entity/registry.hpp>

#include <array>
#include <deque>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ne::editor
{
    struct environment_capture_tool_desc
    {
        entt::registry& registry;
        const scene::component_registry& components;
        rhi::device& device;
        std::filesystem::path source_root;               // 元のアセットのフォルダ(.hdr をこの中に書く)
        std::function<bool( std::string_view )> cook;    // 元ファイル(source_root からの相対)の変換を頼む(頼めなければ false: 次のビルドで変換)
        job::scheduler* jobs = nullptr;                  // .hdr の中身を作る(無ければその場で)
        u32 max_silent_frames = 300;                     // 結果が届かないフレームがこれを超えたら諦める
    };

    class environment_capture_tool final : non_copyable
    {
    public:
        explicit environment_capture_tool( environment_capture_tool_desc desc );
        ~environment_capture_tool();   // 作っている途中なら待つ

        bool available() const;
        bool capturing() const noexcept { return !m_shots.empty(); }

        // 撮る所の数を返す
        result<u32> start( const std::filesystem::path& scene_file );
        void cancel();

        // 毎フレーム(ゲームスレッド。描き終えた結果を受け取り、撮るビューを packet に足す)
        void update( app::frame_context& frame );
        void assets_cooked( std::span<const asset::asset_entry> cooked );

        // 撮影のビューの番号(面ごとに 1 つ。still_view なので前の撮影の履歴は使わない。ほかのビューの番号と重ならない上の桁)
        static constexpr u64 view_key( u32 face ) noexcept { return ( u64{ 1 } << 62 ) | face; }

    private:
        struct shot
        {
            entt::entity entity = entt::null;
            glm::vec3 position = glm::vec3( 0.0f );
            u32 face_size = 0;
            float near_plane = 0.1f;
            std::string source;   // 書くファイル(source_root からの相対)
            u64 request = 0;
            bool submitted = false;
            std::array<render::environment_capture_face, render::cube_face_count> faces;   // 届いた面(width が 0 ならまだ)
            u32 received = 0;
        };

        // .hdr の中身を作る(ジョブ。submit の前に faces を入れ、done() の後に bytes を読む)
        class encode_task final : public job::task
        {
        public:
            std::array<render::environment_capture_face, render::cube_face_count> faces;
            u32 width = 0;
            u32 height = 0;
            std::vector<std::byte> bytes;

        protected:
            void execute( job::range, u32 ) override;
        };

        struct pending
        {
            guid id;
            entt::entity entity = entt::null;
        };

        // 6 面 → パノラマの .hdr の中身
        static std::vector<std::byte> encode( std::span<const render::environment_capture_face, render::cube_face_count> faces, u32 width,
                                              u32 height );

        void receive( std::span<const app::render_result> rendered );
        void submit( app::frame_packet& packet, const shot& s ) const;
        void start_encoding( shot& s );
        void finish( std::span<const std::byte> bytes );   // m_shots.front() を書いて次へ
        result<void> save( const shot& s, std::span<const std::byte> bytes );
        void fail( std::string_view message );

        environment_capture_tool_desc m_desc;
        app::view_target m_target;
        std::deque<shot> m_shots;   // 前から順に撮る
        u64 m_next = 1;
        u32 m_silent = 0;
        encode_task m_task;
        bool m_encoding = false;           // m_shots.front() の中身をジョブで作っている
        std::vector<pending> m_pending;    // 変換を待っている .hdr
    };
}
