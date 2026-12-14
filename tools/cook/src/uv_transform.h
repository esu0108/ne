#pragma once

// テクスチャの UV の変換(glTF の KHR_texture_transform)。取り込むときに頂点の UV へ焼き込む(gltf_importer・gltf_mesh_reader)。
//
//   uv' = 平行移動(offset) × 回転(rotation) × 拡大(scale) × uv   (KHR_texture_transform の定義)
//
// - rotation は UV を反時計回りに回すラジアン(画像は時計回りに回って見える)
// - 回転か、負の拡大があると UV の向きが変わる: ファイルの接線は使えないので、焼き込んだ UV から求め直す(changes_tangents())

#include <glm/glm.hpp>

#include <cmath>

namespace ne::cook
{
    struct uv_transform
    {
        glm::vec2 offset = glm::vec2( 0.0f );
        glm::vec2 scale = glm::vec2( 1.0f );
        float rotation = 0.0f;

        friend bool operator==( const uv_transform&, const uv_transform& ) = default;

        bool identity() const noexcept { return *this == uv_transform{}; }
        bool changes_tangents() const noexcept { return rotation != 0.0f || scale.x < 0.0f || scale.y < 0.0f; }

        glm::vec2 apply( glm::vec2 uv ) const noexcept
        {
            const glm::vec2 scaled = uv * scale;
            const float c = std::cos( rotation );
            const float s = std::sin( rotation );
            return glm::vec2( c * scaled.x + s * scaled.y, -s * scaled.x + c * scaled.y ) + offset;
        }
    };
}
