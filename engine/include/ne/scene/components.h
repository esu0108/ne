#pragma once

// シーンの標準コンポーネント。POD に近い形にし、処理は system 側に置く。

#include "ne/asset/asset.h"
#include "ne/scene/ddgi_mode.h"
#include "ne/scene/particle_types.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace ne::render
{
    struct gpu_mesh;
    struct gpu_material;
    struct gpu_environment;
    struct ddgi_data;
    struct irradiance_volume_data;
    struct gpu_lightmap;
    struct gpu_texture;
}

namespace ne::scene
{
    // エンティティの名前(シーンのファイルと、値を見るツールに出す。エンジンは名前で探さない)
    struct entity_name
    {
        std::string value;
    };

    // 位置・回転・スケール。親から見たトランスフォーム(親が無ければワールド空間。親子は ne/scene/hierarchy.h)。
    // 書き換えるときは registry.patch<transform>() か replace() を使う(差分更新の検出に必要)。
    struct transform
    {
        glm::vec3 position = glm::vec3( 0.0f );
        glm::quat rotation = glm::quat( 1.0f, 0.0f, 0.0f, 0.0f );
        glm::vec3 scale = glm::vec3( 1.0f );

        glm::mat4 matrix() const;

        friend bool operator==( const transform&, const transform& ) = default;
    };

    // a から b へ alpha(0〜1)だけ進めた transform(位置とスケールは線形、回転は球面線形補間。回転は近い向きを通る)。
    // 固定タイムステップの前後2つの状態から、描く状態を作るのに使う(scene::simulation)
    transform interpolate( const transform& a, const transform& b, float alpha );

    // メッシュを描画する。materials はメッシュのマテリアルのスロットごとのマテリアル(.nmat。render::material_assets。
    // スロットの順 = gpu_mesh::material_slots)。空のフィールド・足りない分はメッシュの既定のマテリアル(モデルのメタファイルの
    // material.<スロット>。gpu_mesh::default_materials)、それも無い・読めなかったものはエンジンの既定のマテリアル。
    // メッシュとマテリアルへの強参照を持つ。どれかが読み込み中なら描かれない
    struct mesh_renderer
    {
        asset::asset<render::gpu_mesh> mesh;
        std::vector<asset::asset<render::gpu_material>> materials;
        bool cast_shadows = true;     // 影を落とす(シャドウマップに描く)
        bool static_object = false;   // 動かないもの(建物・地形など。GBuffer のフラグとライトマップに使う)
        bool ground = false;          // 地面として扱うもの(道・土台など。地形に重ねて描くグリッドと範囲の強調を、この上にも描く。terrain::terrain_overlay)
        float lightmap_scale = 1.0f;  // ライトマップのテクセル密度に掛ける(0 ならライトマップを使わない)。static_object でライトマップの UV のあるメッシュだけ
    };

    // ブレンドシェイプの重み(メッシュのターゲットの順。名前からの番号は render::gpu_mesh::find_morph_target())。
    // 値の無いターゲットと範囲の外のターゲットは、メッシュの既定の重み(このコンポーネントが無ければ既定の形)。
    // anim::animation_world がクリップの重みを書く(書いた後に上書きしてよい)。描画へは anim::extract_deformations() が毎フレーム送る
    struct morph_weights
    {
        std::vector<std::optional<float>> weights;

        void set( std::size_t target, float amount )
        {
            if( weights.size() <= target )
            {
                weights.resize( target + 1 );
            }
            weights[ target ] = amount;
        }

        // 既定の重みに戻す
        void reset( std::size_t target ) noexcept
        {
            if( target < weights.size() )
            {
                weights[ target ].reset();
            }
        }

        std::optional<float> weight( std::size_t target ) const noexcept { return target < weights.size() ? weights[ target ] : std::nullopt; }
    };

    // 平行光源(太陽)。向きは world_transform の前(-Z)。描画が使うのは最初の1つ(app::lighting_from())
    struct directional_light
    {
        glm::vec3 color = glm::vec3( 1.0f );   // 光の色(線形 RGB)
        float illuminance = 8.0f;              // 照度(color に掛ける。lux)
    };

    // 点光源。位置は world_transform。減衰は逆二乗に窓を掛け、range で 0 になる
    struct point_light
    {
        glm::vec3 color = glm::vec3( 1.0f );   // 光の色(線形 RGB)
        float intensity = 10.0f;               // 光度(color に掛ける。距離 d での照度 = intensity / d²)
        float range = 10.0f;                   // 光の届く距離(メートル。ここで光が 0 になる)
        bool cast_shadows = false;             // 影を落とす(ne.local_shadows。描く光の数には上限がある)
    };

    // スポットライト。位置と向き(-Z)は world_transform。角度は半角(ラジアン)。inner_angle から outer_angle で 0 へ落ちる
    struct spot_light
    {
        glm::vec3 color = glm::vec3( 1.0f );
        float intensity = 10.0f;
        float range = 10.0f;
        float inner_angle = 0.35f;   // 内側の角(半角、ラジアン。約 20 度。ここまでは光が弱まらない)
        float outer_angle = 0.5f;    // 外側の角(半角、ラジアン。約 29 度。ここで光が 0 になる)
        bool cast_shadows = false;
    };

    // 一定の環境光(上と下から。描画が使うのは最初の1つ)。environment_light があればそちらを使う
    struct ambient_light
    {
        glm::vec3 sky = glm::vec3( 0.30f, 0.34f, 0.40f );      // 上(空)からの環境光の放射輝度(線形 RGB)
        glm::vec3 ground = glm::vec3( 0.10f, 0.09f, 0.08f );   // 下(地面)からの環境光の放射輝度(線形 RGB)
    };

    // 環境マップによる環境光(IBL)と背景(描画が使うのは最初の1つ。読み込み中は ambient_light)。
    // 環境は render::environment_assets::load() で取得する(.nibl。ne/render/environment.h)。
    // 向きはエンティティの transform によらず rotation だけ(シーンのどこに置いてもよい)。
    // 背景には別の環境を使える(background。空なら environment を背景にも描く)
    struct environment_light
    {
        asset::asset<render::gpu_environment> environment;
        float intensity = 1.0f;   // ディフューズ・スペキュラに掛ける(background が空なら背景にも)
        float rotation = 0.0f;    // Y 軸の周りに回す角度(ラジアン。上から見て反時計回り)
        asset::asset<render::gpu_environment> background;   // 背景(何も描かれていない所)に描く環境。空なら environment
        float background_intensity = 1.0f;
        float background_rotation = 0.0f;
    };

    // 環境マップを撮る所(位置は transform)。エディタの「ライティング → 環境マップを作る」が、ここから 6 面をシーンのパネルの
    // パイプラインで描き(ポストプロセスの手前の HDR)、.hdr にして environment に入れる(file が空ならシーンの隣の
    // <シーン>_<エンティティの名前>.hdr に決める)
    // (同じエンティティに environment_light があれば、その environment にも)。render/environment_capture.h
    struct environment_capture
    {
        u32 face_size = 256;       // 面の一辺(16〜2048。パノラマは 4 倍 × 2 倍)
        float near_plane = 0.1f;   // 撮るときの近い面までの距離(メートル)
        std::string file;          // 撮ったファイル(元のアセットのフォルダからの相対)。初めて撮るときに決め、次からはここへ書き直す
        asset::asset<render::gpu_environment> environment;   // 撮って作った環境(environment_light にも入れる)
    };

    // ライトマップ(静的な物の間接光。シーンに 1 つ。描画が使うのは最初の 1 つ)。ベイクの設定と結果を持つ。
    // 静的な物(mesh_renderer::static_object で、メッシュにライトマップの UV があるもの)に、アトラスの領域を
    // texels_per_meter から決めて割り当てる(ne/render/lightmap_atlas.h)。割り当ては各エンティティの lightmap_instance、
    // ベイクした結果は data(.nlmap。render::lightmap_assets で取得する)
    struct lightmaps
    {
        float texels_per_meter = 10.0f;
        u32 page_resolution = 1024;   // ページ(テクスチャ)の 1 辺(page_size は EnTT の名前と重なるので使わない)
        asset::asset<render::gpu_lightmap> data;
        bool enabled = true;
    };

    // ライトマップの割り当て(ベイクが書く)。メッシュのライトマップの UV → ページの UV は uv * scale_offset.xy + scale_offset.zw
    struct lightmap_instance
    {
        u32 page = 0;
        glm::vec4 scale_offset = glm::vec4( 1.0f, 1.0f, 0.0f, 0.0f );
    };

    // DDGI のボリューム(ディフューズの間接光。ne/render/ddgi.h)。ボリュームはエンティティのローカルの [-size/2, size/2]。
    // プローブの間隔は自動(GPU のバッファを最大まで使うように、すべてのボリュームから 1 つ決める)。描画が使うのは max_ddgi_volumes 個まで。
    // probes はインデックス(.nddgi。render::ddgi_assets で取得する)。空か、ボリュームの配置・大きさ・数がファイルと違えば
    // 実行中に GPU でベイクする(ne.ddgi)。その後は静的な物が足された・消された・動いたときだけ近くを描き直す。
    // 広いボリュームはカメラの近くのブリック(4³ のプローブ)だけを読み込んで使う。mode は ne/scene/ddgi_mode.h
    struct ddgi_volume
    {
        glm::vec3 size = glm::vec3( 8.0f, 4.0f, 8.0f );
        ddgi_mode mode = ddgi_mode::baked;
        asset::asset<render::ddgi_data> probes;
        bool enabled = true;
    };

    // 照度のボリューム(ディフューズの間接光。ne/render/irradiance_volume.h)。光が変わらない場面で、ライトマップと組んで
    // 動的な物とライトマップの無い物を照らす。ボリュームはエンティティのローカルの [-size/2, size/2]。プローブはレベル 0 を coarse_spacing、
    // 静的な物から surface_distance 以内を fine_spacing まで細かくする。data はベイクした値(.nirvol)
    struct irradiance_volume
    {
        glm::vec3 size = glm::vec3( 16.0f, 8.0f, 16.0f );
        float coarse_spacing = 8.0f;
        float fine_spacing = 1.0f;
        float surface_distance = 2.0f;
        asset::asset<render::irradiance_volume_data> data;
        bool enabled = true;
    };

    // パーティクルの設定の列挙型は ne/scene/particle_types.h
    // 寿命の割合 time(0〜1)での色(線形 RGBA)
    struct particle_color_key
    {
        float time = 0.0f;
        glm::vec4 color = glm::vec4( 1.0f );
    };

    // 寿命の割合 time(0〜1)での大きさ(板の一辺、m)
    struct particle_size_key
    {
        float time = 0.0f;
        float size = 0.1f;
    };


    // GPU パーティクルを出す(app::particle_module。ne/render/particles.h)。出す形の配置と向きは world_transform。
    // 出したパーティクルは simulation_space で動く(既定はワールド)。シーンの時計が進む間だけ出し、動かす(エディタで再生していない・一時停止中は止まる)。
    // burst は、時計が進み始めて初めて見たときに 1 回出す。色と大きさは寿命の中のキーの間を線形に補間する(範囲の外は端のキー)
    struct particle_emitter
    {
        u32 max_particles = 1000;   // 同時に生きていられるパーティクルの数の上限
        float rate = 50.0f;         // 1 秒に出す数
        u32 burst = 0;
        float lifetime_min = 1.0f;  // 寿命の最小(秒)
        float lifetime_max = 2.0f;
        particle_shape shape = particle_shape::cone;
        float radius = 0.1f;
        float angle = 0.44f;        // cone の形の半角(ラジアン。約 25 度)
        glm::vec3 box_size = glm::vec3( 1.0f );
        float speed_min = 1.0f;     // 初速の最小(m/s)
        float speed_max = 2.0f;
        glm::vec3 acceleration = glm::vec3( 0.0f, -0.981f, 0.0f );   // 加速度(ワールド、m/s²。初めの値は重力の 1/10)
        float drag = 0.0f;          // 空気の抵抗(1/s。大きいほど早く遅くなる)
        float noise_strength = 0.0f;   // カールノイズの加速度(m/s²。0 なら使わない)
        float noise_frequency = 0.5f;  // ノイズの細かさ(1/m)
        float noise_scroll = 0.3f;     // ノイズを時間で流す速さ
        particle_collision collision = particle_collision::none;   // 当たり方(なし・深度バッファの面に当たる・平面。深度は最初に描くビューのもの)
        float bounce = 0.3f;           // 跳ね返り(面の向きの速さに掛ける)
        float friction = 0.1f;         // 当たったときに面に沿う速さを減らす割合
        float collision_thickness = 0.5f;   // 面の奥のこの幅までを当たったとみなす(m)
        particle_space simulation_space = particle_space::world;
        std::vector<particle_color_key> color_over_life = { { 0.0f, glm::vec4( 1.0f ) }, { 1.0f, glm::vec4( 1.0f, 1.0f, 1.0f, 0.0f ) } };
        std::vector<particle_size_key> size_over_life = { { 0.0f, 0.2f }, { 1.0f, 0.05f } };
        float intensity = 1.0f;     // 色に掛ける明るさの倍率
        float rotation_min = 0.0f;  // 出すときの板の角度の最小(ラジアン)
        float rotation_max = 0.0f;
        float spin_min = 0.0f;      // 板の回る速さの最小(ラジアン/秒)
        float spin_max = 0.0f;
        asset::asset<render::gpu_texture> texture;   // 板に貼るテクスチャ(空なら丸い柔らかい点)
        u32 flipbook_columns = 1;   // テクスチャの横のコマの数(縦横とも 1 ならフリップブックなし)
        u32 flipbook_rows = 1;
        particle_flipbook_mode flipbook_mode = particle_flipbook_mode::over_life;
        float flipbook_fps = 10.0f;
        bool flipbook_random_start = false;   // fps のとき: 始めのコマをパーティクルごとにばらす
        particle_blend blend = particle_blend::additive;
        float soft_distance = 0.2f; // 後ろの面に近い所を薄くする幅(m。0 なら薄くしない)
        bool lit = false;           // 光を受ける(太陽・影・DDGI か環境光)。色は散らす割合になる
        float scattering = 0.0f;    // 光を受けるとき: 光の散らばり方の偏り(−0.9〜0.9。正なら逆光で明るい)
        float emission = 0.0f;      // 光を受けるとき: 光と関係なく出す明るさ(色に掛ける)
    };
}
