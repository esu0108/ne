#pragma once

// タイルに分けた NavMesh(Detour の dtNavMesh を包む。Recast と Detour の型は外に出さない)。
//
//   nav::nav_mesh mesh = nav::build_nav_mesh( input, agent, settings ).value();   // 作る(nav_builder.h)
//   nav::nav_query query( mesh );                                                   // 問い合わせる(nav_query.h)
//   std::vector<std::byte> file = mesh.write();                                     // .nnav に書く
//
// - タイルは XZ の格子(1 辺 settings.cell_size × settings.tile_size メートル、原点 origin())。タイルを変えている間に、
//   同じ NavMesh で問い合わせてはいけない(同じスレッドで順に)
// - タイルの持ち方は作り方(settings().dynamic_obstacles)で決まり、どちらか一方だけを持つ:
//   - baked(): 焼いたタイル(Detour のデータ)をそのまま持つ。足す・外す・置き換える(作り直し・読み込み・捨てるの土台)
//   - obstacles(): タイルの中間データ(DetourTileCache の layer。1 タイルに高さの違うレイヤーが幾つか)を持ち、タイルはそこから作る。
//     動く障害物(ボックス・円柱)の中を通れなくし、触れたタイルを作り直す
// - 多角形の番号は 32 bit(タイルの bit + 多角形の bit = 22)。1 タイルの多角形の上限は 2^(22 − タイルの bit)
// - .nnav: エージェント・作り方・原点・タイルの上限、off-mesh link、タイル(Detour のデータ)か中間データ(形式は ne/nav/nav_format.h)。
//   asset::file_assets<nav_mesh> で読める(asset_type "navmesh")
// - clone(): 同じタイル・中間データ・link を持つコピー(穴を開ける前の、焼いたままの形)

#include "ne/asset/file_assets.h"
#include "ne/core/guid.h"
#include "ne/core/result.h"
#include "ne/nav/nav_format.h"
#include "ne/nav/nav_types.h"

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace ne::nav
{
    struct nav_mesh_desc
    {
        agent_type agent;
        build_settings settings;
        glm::vec3 origin = glm::vec3( 0.0f );   // タイル (0, 0) の XZ の角(Y は使わない)
        u32 max_tiles = 256;                    // タイルの数の上限(2 の累乗に切り上げる。最大 2^14)
    };

    // 動く障害物の NavMesh のタイルの中間データ 1 レイヤー(nav_builder が作る)
    struct tile_layer
    {
        tile_coord at;
        u32 layer = 0;   // タイルの中のレイヤー(0 から)
        std::span<const u8> data;
    };

    class baked_tiles;
    class obstacle_tiles;
    struct nnav_tile_writer;   // engine/src/nav/nnav_tiles.h
    struct nnav_tile_reader;

    class nav_mesh final
    {
    public:
        static constexpr std::string_view asset_type = "navmesh";
        static constexpr std::string_view label = "NavMesh";

        static result<nav_mesh> create( const nav_mesh_desc& desc );
        // 中間データから作る(desc.settings.dynamic_obstacles であること)。links はタイルを作るときに足す
        static result<nav_mesh> from_layers( const nav_mesh_desc& desc, std::span<const tile_layer> layers, std::span<const off_mesh_link> link_list );
        static result<nav_mesh> read( std::span<const std::byte> file );
        static result<nav_mesh> load( std::vector<std::byte> file, const guid& asset_id );   // 変換済みのファイルを読む(asset::file_assets が使う)
        std::vector<std::byte> write() const;

        nav_mesh( nav_mesh&& ) noexcept;
        nav_mesh& operator=( nav_mesh&& ) noexcept;
        ~nav_mesh();

        result<nav_mesh> clone() const;   // 同じタイル・中間データ・リンクを持つ複製を作る(メモリが足りなければ失敗)

        // タイルの持ち方(どちらか一方だけが nullptr でない)
        baked_tiles* baked() noexcept;
        const baked_tiles* baked() const noexcept;
        obstacle_tiles* obstacles() noexcept;
        const obstacle_tiles* obstacles() const noexcept;

        bool has_tile( tile_coord at ) const;
        std::vector<tile_coord> tiles() const;   // あるタイルの位置を並べて返す
        u32 polygon_count() const;

        // off-mesh link(焼いたときのもの)。焼いたタイルはタイルのデータにも入っている。中間データから作るタイルは、作るときに
        // これを足す(obstacle_tiles::build() より前に)
        void set_links( std::span<const off_mesh_link> all );
        std::span<const off_mesh_link> links() const noexcept;

        tile_coord tile_of( const glm::vec3& position ) const noexcept;
        float tile_width() const noexcept;   // タイルの一辺(メートル)
        const agent_type& agent() const noexcept;
        const build_settings& settings() const noexcept;
        glm::vec3 origin() const noexcept;
        const guid& id() const noexcept;   // アセットの GUID(アセットとして読んだときだけ)

        // 光線が最初に当たる NavMesh の上の点(クリックで行き先を決める・エディタのツール)。タイルのボックスで絞り、多角形を順に調べる
        std::optional<glm::vec3> intersect( const glm::vec3& origin_point, const glm::vec3& direction, float max_distance = 1000.0f ) const;

        // 多角形の輪郭(デバッグ描画・テスト)。points は多角形の頂点(凸、ワールド)
        void for_each_polygon( const std::function<void( std::span<const glm::vec3> points, area_id area )>& visit ) const;

        struct impl;   // 中身は engine/src/nav だけが知る(nav_query が Detour の NavMesh を使う)
        impl& internals() noexcept { return *m_impl; }
        const impl& internals() const noexcept { return *m_impl; }

    private:
        explicit nav_mesh( std::unique_ptr<impl> m );
        std::unique_ptr<impl> m_impl;
    };

    using nav_mesh_assets = asset::file_assets<nav_mesh>;

    // 焼いたタイル(Detour のデータ。nav_builder の build_tile() が作る)
    class baked_tiles final
    {
    public:
        result<void> add( tile_coord at, std::span<const u8> data );   // タイルを置く(同じ所は置き換える。データが空なら remove() と同じ)
        void remove( tile_coord at );

    private:
        friend class nav_mesh;   // 作る・ファイルに読み書きする・コピーする
        explicit baked_tiles( nav_mesh::impl& mesh ) : m_mesh( &mesh ) {}
        bool has( tile_coord at ) const;
        std::vector<tile_coord> coords() const;
        void write( nnav_tile_writer& w ) const;
        result<void> read( const nnav_tile_reader& r );
        result<void> copy_from( const baked_tiles& other );

        nav_mesh::impl* m_mesh;
        std::map<tile_coord, std::vector<u8>> m_sources;   // 足したときのまま(Detour は足したデータにリンクを書き込むので、.nnav にはこちらを書く)
    };

    // 穴を開ける障害物の形(ワールド)。エージェントの半径の分だけ広げて穴を開ける
    struct box_obstacle
    {
        glm::vec3 center = glm::vec3( 0.0f );
        glm::vec3 half_extents = glm::vec3( 0.5f );
        float yaw = 0.0f;   // Y 軸の回りの回転(ラジアン)
    };
    struct cylinder_obstacle
    {
        glm::vec3 bottom = glm::vec3( 0.0f );   // 円柱の底の中心(m)
        float radius = 0.5f;
        float height = 2.0f;
    };
    using obstacle_shape = std::variant<box_obstacle, cylinder_obstacle>;
    using obstacle_id = u32;   // 障害物の番号(0 は無し)

    // 中間データから作るタイルと、動く障害物
    class obstacle_tiles final
    {
    public:
        ~obstacle_tiles();
        obstacle_tiles( const obstacle_tiles& ) = delete;
        obstacle_tiles& operator=( const obstacle_tiles& ) = delete;

        result<obstacle_id> add( const obstacle_shape& shape );   // 上限(settings().max_obstacles)を超えればエラー
        void remove( obstacle_id id );
        // 障害物の変化をタイルに反映する(1 回に max_tiles 枚まで作り直す)。すべて反映したら true にし、作り直したタイルを changed に足す
        bool update( u32 max_tiles, std::vector<tile_coord>* changed = nullptr );

        struct parts;   // DetourTileCache(engine/src/nav/tile_cache.h)

    private:
        friend class nav_mesh;   // 作る・ファイルに読み書きする・コピーする
        obstacle_tiles( nav_mesh::impl& mesh, std::unique_ptr<parts> p );
        result<void> add_layer( tile_coord at, u32 layer, std::span<const u8> data );
        result<void> build();   // 足した中間データからすべてのタイルを作る(link は先に set_links())
        void set_links( std::span<const off_mesh_link> all );
        bool has( tile_coord at ) const;
        std::vector<tile_coord> coords() const;
        void write( nnav_tile_writer& w ) const;
        result<void> read( const nnav_tile_reader& r );   // 中間データを足してタイルを作る
        result<void> copy_from( const obstacle_tiles& other );

        nav_mesh::impl* m_mesh;
        std::unique_ptr<parts> m_parts;
    };
}
