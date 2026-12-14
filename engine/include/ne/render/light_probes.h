#pragma once

// ライトプローブ(ディフューズの間接光。DDGI)。ボリューム(scene::light_probe_volume)の中に等間隔に並べたプローブが、照度 ÷ π と
// 周りの面までの距離をオクタヘドラルの小さなマップで持つ(並びは ne/interop/light_probes.h)。ne.lighting がピクセルごとに
// 近くの 8 個を、三線形 × 面の裏を下げる重み × 距離のマップによる見え方(チェビシェフ)で混ぜる(壁の向こうの光が漏れない。
// ボリュームの外と端は環境光へなめらかに戻す)。
//
// - 間隔は自動: GPU のバッファ(max_probes)を最大まで使う間隔を、すべてのボリュームから 1 つ決める(light_probe_spacing()。
//   ボリュームごとに、カメラの周り stream_distance の中に入りうるブリックの数で数える。min_spacing より細かくはしない)。
//   ボリュームを足す・動かす・大きさを変えると間隔が変わり、すべてをベイクし直す。
// - プローブは 4³ のブリックに分け、カメラから stream_distance までのブリックだけを GPU に置く(近い順。バッファの
//   スロットに入らない遠いものは置かない。離れたら stream_distance × unload_ratio で外す)。ファイルのブリック
//   (.nbrick)は置くときに読み込み、読み終わったら数フレームに分けて送る。読み込んでいないブリックは、インデックスの粗い代わり
//   (ブリックの平均の照度)を使い、読み込んだら fade_time かけてプローブに移る。
//   外したブリックはスロットに値を残して待機させ(空きが無くなったら古い順に取り上げる)、戻ってきたら送り直さずに使う。
//   ファイルと値が違うブリックは外したときに読み戻して CPU に残し(cache_bytes まで)、また置くときの初めの値にする
//   (値の優先順: 待機のスロット → CPU → ファイル → ベイク)。読み戻した値から粗い代わりも作り直す。
// - 初めの値はインデックス(.nprobes。light_probe_data)のボリュームと形が同じならファイルの値、違えば(まだベイクしていない)GPU でベイクする
//   (bounces 回。2 回目からは前の結果で照らす)。
// - 静的な物の変化は gpu_scene::changes() のエンティティだけを調べ(マーカーはエンティティごとに覚える)、変化の近くのブリックだけを
//   比べ直す(静的な物はワールドの格子で引ける。変化 1 回の費用は周りのブリックの数ほど)。自動で見分けられない変化は
//   light_probe_invalidations(アプリは frame_packet::parameters に入れる)で範囲を知らせる。
// - 実行中に描き直すのは、静的な物(instance_flag_static)が足された・消された・動いたとき(その物の近く
//   (influence_distance)のプローブ)と、太陽・環境光が変わったとき(置いているブリックすべて。bounces 回)。1 フレームに
//   max_updates 個ずつ、カメラに近いブリックから。環境マップの読み込み中はベイクしない(読み終わってから比べる)。
// - ボリュームの mode が dynamic なら、光が変わってもベイクし直さず、光が変わっている間とその後しばらく(前の値の残りが 5% を下回るまで)、
//   ベイクの終わったプローブを近い順に撮り直して前の値と混ぜる(1 − hysteresis だけ新しい値。ベイクの残りがあればそれが先)。
//   静的な物の変化はどちらも近くをベイクし直す(置き換え)。
//   静的な物は境界球(1 mm 単位)と中身のハッシュ(配置・回転・メッシュ・マテリアル・テクスチャ・影を落とすか)で見分ける。
//   ファイルにはベイクしたときの静的な物を書いておき、「ファイルにあり、今は無い物」は、シーンの静的な物がそろうまでは
//   消えたことにしない(シーンの読み込み中に描き直さない)。そろった後は消えた(動いた・変わった元)として近くをベイクし直す。
// - ベイク(ne.light_probes): プローブの周りの全方向の静的な物を見て(自己発光 + 太陽 × 影 + ディフューズ × 今のプローブ/環境光)、
//   照度と距離のマップにする。何も見えない向きは環境マップ(無ければ半球の環境光)。見方は 2 つ(light_probe_bake_settings):
//   レイ(DXR 1.1。scene_tlas_complete があるとき。太陽の影は影のレイ)と、ラスター(キューブの 6 面に描く。太陽の影は
//   ベイク専用の影のマップ。置いているブリックを shadow_margin 広げて囲む正射影に、静的な物だけを描き、太陽の向き・静的な物・
//   範囲が変わったときだけ描き直す)。どちらもメインのカメラによらない。
//   初めのベイクと静的な物が変わったときは、先に relocation_passes 回、プローブを壁や床の外・表面から離れた所へ動かす
//   (再配置。ずれはセルの短い辺の 0.45 倍まで)。それでも裏面が多く見えるプローブは「中にある」として使わない。
// - ボリュームの大きさは各軸 0.01 以上の絶対値にそろえる。配置の行列が壊れている(行列式がほぼ 0・有限でない)ボリュームは使わない。
// - ピクセルからボリュームを探すのはワールドの格子(各軸 32 セルまで。セルに 4 つのボリュームまで)で 1 回。ボリュームは max_light_probe_volumes 個まで。
//
// 使い方: シーンに scene::light_probe_volume を置き、パイプラインの after_opaque に ne.light_probes を
// ne.lighting より前に置く(太陽の影は自分で持つので、ne.directional_shadows の後でなくてよい)。
// ベイクの結果は view.parameters の light_probe_readback で読み戻せる(数フレーム後の view_outputs の light_probe_snapshots。
// ne_editor の editor::save_light_probes() で .nprobes に書く。置いていないブリックは前のファイルの値を残す)。
// どのブリックをどこに置き、どのプローブをいつベイクするかは ne/render/light_probe_planner.h(ne.light_probes が使う)。

#include "ne/asset/asset.h"
#include "ne/asset/file_assets.h"
#include "ne/asset/light_probe_format.h"
#include "ne/core/result.h"
#include "ne/core/types.h"
#include "ne/scene/light_probe_mode.h"

#include "ne/interop/light_probes.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ne::render
{
    inline constexpr u32 max_light_probe_volumes = shader::max_light_probe_volumes;
    inline constexpr u32 light_probe_brick_probes = shader::light_probe_brick_probes;

    // ボリュームのインデックス(.nprobes の変換後。asset::file_assets で読む。CPU だけ)
    struct light_probe_data
    {
        guid id;
        asset::light_probe_format::volume_info info = {};
        std::vector<asset::light_probe_format::brick_entry> bricks;   // 値のあるブリックの一覧(番号の小さい順)

        glm::uvec3 counts() const noexcept { return { info.counts[ 0 ], info.counts[ 1 ], info.counts[ 2 ] }; }
        glm::vec3 size() const noexcept { return { info.size[ 0 ], info.size[ 1 ], info.size[ 2 ] }; }
        glm::mat4 world() const noexcept;
        const asset::light_probe_format::brick_entry* find( u32 brick ) const noexcept;

        // 一覧(asset_manifest.txt)でのアセットの種類の名前(asset::file_assets が種類の確認に使う)
        static constexpr std::string_view asset_type = "light_probes";
        static constexpr std::string_view label = "ライトプローブ";
        static result<light_probe_data> load( std::vector<std::byte> file, const guid& asset_id );
    };

    using light_probe_asset = asset::asset<light_probe_data>;
    using light_probe_assets = asset::file_assets<light_probe_data>;

    // 1 つのブリック(.nbrick)
    struct light_probe_brick
    {
        guid id;
        u32 index = 0;
        std::vector<std::byte> probes;   // ブリックのプローブの値(brick_bytes バイト。GPU のバッファと同じ並び)
        std::vector<asset::light_probe_format::static_signature> statics;
        std::optional<asset::light_probe_format::lighting_info> lighting;

        static constexpr std::string_view asset_type = "light_probe_brick";
        static constexpr std::string_view label = "ライトプローブのブリック";
        static result<light_probe_brick> load( std::vector<std::byte> file, const guid& asset_id );
    };

    using light_probe_brick_asset = asset::asset<light_probe_brick>;
    using light_probe_brick_assets = asset::file_assets<light_probe_brick>;

    // ボリュームの更新のしかた(baked / dynamic。scene と同じ型)
    using light_probe_mode = scene::light_probe_mode;

    // 1 つのボリューム(app::light_probe_volumes_from() が scene::light_probe_volume から作る)
    struct light_probe_volume
    {
        u64 key = 0;                                 // ボリュームを見分ける値(エンティティ)。同じボリュームはフレームをまたいで同じ値
        glm::mat4 world = glm::mat4( 1.0f );         // ボリュームのローカル([-size/2, size/2])→ ワールド
        glm::vec3 size = glm::vec3( 1.0f );
        light_probe_mode mode = light_probe_mode::baked;   // ボリュームの更新のしかた(baked / dynamic。変えるとベイクを初めからやり直す)
        light_probe_asset probes;                    // インデックス(空・失敗ならベイクする。読み込み中はボリュームを使わない)
    };

    // view.parameters に入れる型
    struct light_probe_volumes
    {
        std::vector<light_probe_volume> volumes;     // ボリューム(先頭から max_light_probe_volumes 個まで使う)
        light_probe_brick_assets* bricks = nullptr;  // ブリックを読み込む(無ければファイルのブリックも GPU でベイクする)
    };

    // ベイクした値を読み戻す要求(view.parameters に入れる。request が 0 なら無し)
    struct light_probe_readback
    {
        u64 request = 0;
    };

    // 自動では見分けられない変化(実行中のマテリアルの値など)を知らせる: 範囲の近く(influence_distance)のプローブをベイクし直す
    // (view.parameters に入れる。置いているブリックは範囲の近くを、置いていないブリックは後でファイルから置くときにブリックごと)
    struct light_probe_region
    {
        glm::vec3 center = glm::vec3( 0.0f );
        float radius = 0.0f;
    };

    struct light_probe_invalidations
    {
        std::vector<light_probe_region> regions;
    };

    // ボリュームの全体をベイクして読み戻す要求(view.parameters に入れる。新しい request を入れたフレームに始める。0 なら無し)。
    // カメラによらずボリュームのすべてのブリックを置いてベイクし、終わったブリックから light_probe_bake_results で返す。
    // ボリュームがスロットの bake_slot_ratio(3/4)に入れば全部を同時に置き(今と同じ品質)、入らなければ組に分ける: 1 巡目は bounces の 1 回目までをベイクして
    // 読み戻し(粗い代わりを作り直す)、2 巡目にその値から残りの bounces をベイクする(置いていない隣のブリックは粗い代わりで照らす)
    struct light_probe_bake
    {
        u64 request = 0;
        u64 key = 0;   // ベイクするボリュームの識別子(light_probe_volume::key)
    };

    // 1 つのブリックの値(GPU と同じ並び)と、写っている静的な物、ベイクに使った光
    struct light_probe_brick_values
    {
        u32 index = 0;
        std::vector<std::byte> probes;   // ブリックのプローブの値(brick_bytes バイト)
        std::vector<asset::light_probe_format::static_signature> statics;
        std::optional<asset::light_probe_format::lighting_info> lighting;
    };

    // 1 つのボリュームの形とブリックの値(ne_editor の editor::save_light_probes() が .nprobes に書く)
    struct light_probe_volume_values
    {
        asset::light_probe_format::volume_info info = {};   // ボリュームの形(counts・size・world・spacing)
        std::vector<light_probe_brick_values> bricks;       // ブリックの値(番号の小さい順)
    };

    // light_probe_readback の結果: 1 つのボリュームの、GPU に置いていてベイクの終わったブリック
    struct light_probe_snapshot
    {
        u64 request = 0;
        u64 key = 0;
        std::optional<light_probe_volume_values> values;   // ボリュームの値(置いているブリックのベイクがまだ終わっていなければ無し)
    };

    // view_outputs に出る型(要求ごとに、使っていたボリュームの数だけ)
    struct light_probe_snapshots
    {
        std::vector<light_probe_snapshot> snapshots;
    };

    // 全体のベイク(light_probe_bake)の結果: このフレームに終わったブリックと、進み具合
    struct light_probe_bake_result
    {
        u64 request = 0;
        u64 key = 0;
        light_probe_volume_values values;   // ボリュームの値(bricks はこのフレームに終わったブリックだけ)
        u32 total = 0;            // ボリュームのブリックの数
        u32 done = 0;             // 終わったブリックの数(これまでの合計)
        bool finished = false;    // 最後の結果(すべてのブリックが終わった)
        bool failed = false;      // 失敗した(ボリュームが無くなった・形が変わった)
    };

    // view_outputs に出る型
    struct light_probe_bake_results
    {
        std::vector<light_probe_bake_result> results;
    };

    // ベイクに使う光(太陽と環境光)。変われば、置いているブリックをベイクし直す
    struct light_probe_lighting
    {
        glm::vec3 sun_direction = glm::vec3( 0.0f, -1.0f, 0.0f );   // 太陽の光が進む向き
        glm::vec3 sun_illuminance = glm::vec3( 0.0f );
        glm::vec3 sky_ambient = glm::vec3( 0.0f );
        glm::vec3 ground_ambient = glm::vec3( 0.0f );
        guid environment;                    // 環境マップの GUID(無ければ空)
        float environment_intensity = 1.0f;
        float environment_rotation = 0.0f;

        static constexpr float direction_cos = 0.99996f;   // 太陽の向きを同じとみなす cos の下限(約 0.5 度)
        static constexpr float relative_tolerance = 0.01f;  // 明るさ・色・強さを同じとみなす差(大きい方の値に対する割合。0.01 で 1%)
        static constexpr float rotation_tolerance = 0.01f;  // 環境マップの回転を同じとみなす差(ラジアン)

        // ベイクし直すほどの違いが無い
        bool matches( const light_probe_lighting& other ) const noexcept;
        asset::light_probe_format::lighting_info to_info() const noexcept;
        static light_probe_lighting from( const asset::light_probe_format::lighting_info& info ) noexcept;
    };

    // ベイクにレイトレーシング(DXR 1.1)を使うか
    enum class light_probe_ray_tracing : u8
    {
        automatic,   // スロット scene_tlas_complete(ne.scene_raytracing)があるフレームはレイ、無ければラスター(6 面を描く)
        off,         // いつもラスター(6 面に描く)でベイクする
    };

    // ラスターのベイク(キューブの 6 面に描く)
    struct light_probe_raster_settings
    {
        u32 max_updates = 8;              // 1 フレームにベイクするプローブの数
        u32 face_size = 32;               // キューブの 1 面の解像度(ピクセル。16 の倍数にそろえる)
        u32 shadow_resolution = 2048;     // ベイク専用の影のマップの一辺(テクセル)
        float shadow_margin = 16.0f;      // 影のマップがブリックの外を覆う広さ(メートル。プローブはボリュームの外の面も見る)
    };

    // レイのベイク(DXR 1.1)
    struct light_probe_ray_settings
    {
        light_probe_ray_tracing mode = light_probe_ray_tracing::automatic;
        u32 max_updates = 32;             // 1 フレームにベイクするプローブの数(レイは 6 面を描くより軽い)
        u32 rays_per_block = 1;           // 区画(キューブの 6 面 × 16²)ごとのレイの数(1 なら 1 プローブ 1536 本)
    };

    // ベイクのしかた(ne.light_probes が使う。planner は light_probe_settings だけを読む)
    struct light_probe_bake_settings
    {
        light_probe_raster_settings raster;
        light_probe_ray_settings ray;
    };

    struct light_probe_settings
    {
        u32 max_probes = 16384;           // GPU のバッファに置けるプローブの数(64 個のスロットにそろえる。1 つ 1088 バイト)
        float min_spacing = 0.5f;         // 自動の間隔の下限(メートル。細かすぎるとベイクに時間がかかる)
        float stream_distance = 48.0f;    // カメラからこの距離までのブリックを GPU に置く(メートル)
        float unload_ratio = 1.25f;       // 置いたブリックは stream_distance × これより遠くなったら外す
        float fade_time = 0.5f;           // 読み込んだブリックを粗い代わりからプローブへ移す時間(秒)
        u32 max_updates = 8;              // 1 フレームにベイクするプローブの数(dynamic の撮り直しも含む。ne.light_probes は、そのフレームの
                                          // ベイクのしかたの max_updates(light_probe_bake_settings)を入れる)
        float hysteresis = 0.85f;         // dynamic: 撮り直したときに前の値を残す割合(大きいほど遅れてなめらか)
        float bake_slot_ratio = 0.75f;    // 全体のベイクが使うスロットの割合(残りはカメラの近くの表示に使う)
        u32 settle_frames = 30;           // 静的な物が読み込み中でなく、この数のフレームのあいだ変わらなければ「そろった」
        u32 bounces = 2;                  // 初めからベイクするときの回数(2 回目からは前の回の結果で照らす)
        u32 relocation_passes = 2;        // 初めと静的な物が変わったときに、先にプローブを動かすベイクの回数
        u32 max_upload_bytes = 4u << 20;  // 1 フレームに GPU へ送るブリックの初めの値の量(バイト)
        u32 cache_bytes = 64u << 20;      // 外したブリックの値を CPU に残す上限(ファイルと値が違うものだけ。1 つ約 70 KB。0 なら残さない)
        float influence_distance = 4.0f;  // 静的な物が変わったとき、ベイクし直すプローブの距離(境界球の面から)
        float normal_bias = 0.1f;         // 読む位置を法線の向きにずらす距離(メートル。壁の裏の光が漏れないように)
        float view_bias = 0.2f;           // 読む位置をカメラの向きにずらす距離(メートル)

        u32 slot_count() const noexcept { return std::max( max_probes / light_probe_brick_probes, 1u ); }
    };

    // ボリュームの大きさ(各軸 0.01 以上の絶対値にそろえたもの)
    glm::vec3 light_probe_box_size( glm::vec3 size ) noexcept;
    // 配置に使える行列(有限で、つぶれていない)
    bool light_probe_usable_world( const glm::mat4& world ) noexcept;
    // すべてのボリューム(先頭の max_light_probe_volumes 個のうち使えるもの)に共通のプローブの間隔(メートル)。カメラの周りに
    // 置きうるブリックの数がスロットに収まる、min_spacing 以上で一番細かい間隔(ボリュームが無ければ min_spacing)
    float light_probe_spacing( std::span<const light_probe_volume> volumes, const light_probe_settings& settings ) noexcept;
    // 間隔から、ボリュームの各軸のプローブの数(ワールドの長さ ÷ 間隔を四捨五入。1 以上)
    glm::uvec3 light_probe_counts( const glm::mat4& world, glm::vec3 size, float spacing ) noexcept;
    // セル cell のワールドの位置
    glm::vec3 light_probe_position( const glm::mat4& world, glm::vec3 size, glm::uvec3 counts, glm::uvec3 cell ) noexcept;
    // 境界球を 1 mm 単位にする。hash は light_probe_static_hash()
    asset::light_probe_format::static_signature static_signature_of( glm::vec3 center, float radius, u64 hash = 0 ) noexcept;
    // 静的な物の中身のハッシュ: ワールド行列(移動は 1 mm、回転と拡大は 1e-4 に丸める)、メッシュの中身(gpu_mesh::content_hash。
    // 形・マテリアル・テクスチャ)、影を落とすか
    u64 light_probe_static_hash( const math::affine_rows& world, u64 mesh_hash, bool cast_shadows ) noexcept;
    // ブリックのプローブの値(brick_bytes)から、粗い代わり(6 軸の照度 ÷ π の平均。使えるプローブが無ければ nullopt)
    std::optional<std::array<glm::vec3, 6>> light_probe_ambient( std::span<const std::byte> probes ) noexcept;

}
