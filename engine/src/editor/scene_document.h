#pragma once

// エディタで編集しているシーンのファイル(scene_session が使う): 元のアセットのフォルダの .nscene を開き、保存し、
// 保存してから変わったかを見る。
//
// - open(): シーンのエンティティを消して(clear_scene。runtime::clear_scene() でモジュールのシーンの状態も消す)、ファイルから作る
// - save(): 一時ファイル(<名前>.saving)に書いてから置き換える(途中で落ちても前のファイルが残る)。フォルダが無ければ作る
// - modified(): 保存した(か、mark_saved() した)ときの文字と、今のシーンを書いた文字が違う。毎フレームは書かず、コンポーネントが
//   変わったら(scene::component_changes)、check_interval 秒ごとに書いて比べる(プレハブのパーツの作り直しや、同じ値に戻したもの
//   では変わったことにならない)。update() の watching が false の間(プレイしている間)は比べない
// - registry はこれより長く生きること

#include "ne/core/result.h"
#include "ne/scene/component_changes.h"
#include "ne/scene/component_registry.h"

#include <entt/entity/registry.hpp>

#include <filesystem>
#include <functional>
#include <utility>
#include <string>

namespace ne::editor
{
    class scene_document final : non_copyable
    {
    public:
        static constexpr float check_interval = 0.5f;   // 秒

        // file: 保存するファイル(空なら保存できない)。clear_scene: シーンを空にする(空なら registry.clear())
        scene_document( entt::registry& registry, const scene::component_registry& components, std::filesystem::path file_path,
                        std::function<void()> clear_scene = {} );

        const std::filesystem::path& file() const noexcept { return m_file; }
        void set_file( std::filesystem::path file_path ) noexcept { m_file = std::move( file_path ); }   // ファイルが動いた(中身は同じ)
        bool can_save() const noexcept { return !m_file.empty(); }
        bool exists() const;   // ファイルがある

        result<void> open();
        result<void> save();
        void mark_saved();   // 今のシーンを保存したものとする(コードで作った直後)

        // 毎フレーム(ゲームスレッド)。watching が false の間は比べない(プレイしている間)。true に戻ったら比べ直す
        void update( float delta_time, bool watching = true );
        bool modified() const noexcept { return m_modified; }
        void check_now();   // 待たずに比べる(閉じる前)

    private:
        void compare();

        entt::registry& m_registry;
        const scene::component_registry& m_components;
        std::filesystem::path m_file;
        std::function<void()> m_clear_scene;
        scene::component_changes m_changes;
        std::string m_saved;      // 保存した中身
        bool m_modified = false;
        bool m_pending = false;   // 変わったので、次の機会に比べる
        bool m_watching = true;
        float m_since_check = 0.0f;
    };
}
