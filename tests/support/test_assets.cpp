#include "support/test_assets.h"

#include "ne/asset/brdf_lut_format.h"
#include "ne/asset/chunk_file.h"
#include "ne/asset/environment_format.h"
#include "ne/asset/lightmap_file.h"
#include "ne/asset/mesh_format.h"
#include "ne/asset/skeleton_file.h"
#include "ne/asset/sound_format.h"
#include "ne/asset/texture_format.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <format>
#include <fstream>
#include <string>

namespace ne::test
{
    namespace
    {
        namespace mf = asset::mesh_format;
        namespace tf = asset::texture_format;

        constexpr std::size_t align_up( std::size_t value, std::size_t alignment ) noexcept
        {
            return ( value + alignment - 1 ) / alignment * alignment;
        }

        // 構造体を詰めて書いていくバイト列
        class byte_writer
        {
        public:
            template <class T>
            void put( const T& value )
            {
                put_bytes( &value, sizeof( T ) );
            }
            void put_bytes( const void* data, std::size_t size )
            {
                const auto* bytes = static_cast<const std::byte*>( data );
                m_data.insert( m_data.end(), bytes, bytes + size );
            }
            void align( std::size_t alignment ) { m_data.resize( align_up( m_data.size(), alignment ) ); }
            std::vector<std::byte> take() { return std::move( m_data ); }

        private:
            std::vector<std::byte> m_data;
        };

        mf::bounds unit_bounds()
        {
            mf::bounds b = {};
            b.radius = 1.0f;
            for( int i = 0; i < 3; ++i )
            {
                b.aabb_min[ i ] = -1.0f;
                b.aabb_max[ i ] = 1.0f;
            }
            return b;
        }
    }

    // =========================================================================

    namespace
    {
        struct skin_data
        {
            mf::skin_info info;
            std::vector<mf::skin_vertex> vertices;
            std::vector<mf::joint_bounds> bounds;
        };

        struct morph_data
        {
            std::vector<mf::morph_target> targets;
            std::vector<char> names;
            std::vector<u32> ranges;
            std::vector<mf::morph_delta> deltas;
        };

        struct lightmap_data
        {
            mf::lightmap_info info;
            std::vector<float> uvs;
        };

        // write_mesh_file() の省略できる中身
        struct mesh_extras
        {
            const skin_data* skin = nullptr;
            u32 lod_count = 1;                             // 2 以上なら、LOD ごとに元のインデックスをコピーする(誤差は 0.1 × LOD の番号)
            const morph_data* morph = nullptr;
            std::span<const std::string_view> slots;        // マテリアルのスロットの名前(空なら名前の無いスロット 1 つ)
            std::span<const guid> slot_materials;           // スロットの既定のマテリアル(足りない分は無し)
            const lightmap_data* lightmap = nullptr;
        };

        // 頂点の位置とインデックス、サブメッシュから .nmesh を作る(法線は +Z)
        std::vector<std::byte> write_mesh_file( const guid& id, const std::vector<float>& positions, const std::vector<u32>& indices,
                                                const std::vector<mf::submesh>& submeshes, const mesh_extras& extras = {} )
        {
            const u32 vertex_count = static_cast<u32>( positions.size() / 3 );
            // LOD ごとに元のインデックスをコピーして続きに置く
            std::vector<u32> all_indices = indices;
            std::vector<mf::lod> lods;
            std::vector<mf::lod_range> ranges;
            if( extras.lod_count > 1 )
            {
                lods.push_back( { 0.0f, static_cast<u32>( indices.size() ), {} } );
                for( u32 l = 1; l < extras.lod_count; ++l )
                {
                    for( const mf::submesh& s : submeshes )
                    {
                        ranges.push_back( { static_cast<u32>( all_indices.size() ), s.index_count } );
                        all_indices.insert( all_indices.end(), indices.begin() + s.index_offset, indices.begin() + s.index_offset + s.index_count );
                    }
                    lods.push_back( { 0.1f * static_cast<float>( l ), static_cast<u32>( indices.size() ), {} } );
                }
            }
            const std::string_view unnamed[] = { std::string_view{} };
            const std::span<const std::string_view> slot_names = extras.slots.empty() ? std::span<const std::string_view>( unnamed ) : extras.slots;
            std::vector<mf::material_slot> material_slots;
            std::vector<char> names;
            for( const std::string_view name : slot_names )
            {
                const guid material = material_slots.size() < extras.slot_materials.size() ? extras.slot_materials[ material_slots.size() ] : guid{};
                material_slots.push_back( { .material = material, .name_offset = static_cast<u32>( names.size() ), .name_length = static_cast<u32>( name.size() ) } );
                names.insert( names.end(), name.begin(), name.end() );
            }
            const mf::mesh_info info = { vertex_count, static_cast<u32>( all_indices.size() ), static_cast<u32>( submeshes.size() ),
                                         static_cast<u32>( material_slots.size() ), unit_bounds() };

            std::vector<mf::vertex_attributes> attributes;
            for( u32 v = 0; v < vertex_count; ++v )
            {
                attributes.push_back( { { 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { positions[ 3 * v ], positions[ 3 * v + 1 ] } } );
            }

            asset::chunk_file::writer writer;
            writer.add_value( mf::chunk_info, info );
            writer.add( mf::chunk_positions, positions );
            writer.add( mf::chunk_attributes, attributes );
            writer.add( mf::chunk_indices, all_indices );
            writer.add( mf::chunk_submeshes, submeshes );
            writer.add( mf::chunk_material_slots, material_slots );
            writer.add( mf::chunk_material_names, names );
            if( !lods.empty() )
            {
                writer.add( mf::chunk_lods, lods );
                writer.add( mf::chunk_lod_ranges, ranges );
            }
            if( const skin_data* skin = extras.skin )
            {
                writer.add_value( mf::chunk_skin_info, skin->info );
                writer.add( mf::chunk_skin, skin->vertices );
                writer.add( mf::chunk_joint_bounds, skin->bounds );
            }
            mf::morph_info morph_info = {};
            if( const morph_data* morph = extras.morph )
            {
                morph_info = { static_cast<u32>( morph->targets.size() ), static_cast<u32>( morph->deltas.size() ), {} };
                writer.add_value( mf::chunk_morph_info, morph_info );
                writer.add( mf::chunk_morph_targets, morph->targets );
                writer.add( mf::chunk_morph_names, morph->names );
                writer.add( mf::chunk_morph_ranges, morph->ranges );
                writer.add( mf::chunk_morph_deltas, morph->deltas );
            }
            if( const lightmap_data* lightmap = extras.lightmap )
            {
                writer.add_value( mf::chunk_lightmap_info, lightmap->info );
                writer.add( mf::chunk_lightmap_uvs, lightmap->uvs );
            }
            return writer.finish( mf::magic, mf::version, id );
        }
    }

    std::vector<std::byte> make_material_mesh_file( const guid& id, std::span<const guid> defaults )
    {
        // 三角形 3 つ: スロット opaque(0)、masked(1)、double_sided(2)
        std::vector<float> positions;
        std::vector<u32> indices;
        std::vector<mf::submesh> submeshes;
        for( u32 s = 0; s < 3; ++s )
        {
            const float z = static_cast<float>( s ) * 0.1f;
            for( const auto& p : { std::array{ 0.0f, 0.0f, z }, std::array{ 1.0f, 0.0f, z }, std::array{ 0.0f, 1.0f, z } } )
            {
                positions.insert( positions.end(), p.begin(), p.end() );
                indices.push_back( static_cast<u32>( indices.size() ) );
            }
            submeshes.push_back( { 3 * s, 3, s, 0, unit_bounds() } );
        }
        const std::string_view slot_names[] = { "opaque", "masked", "double_sided" };
        return write_mesh_file( id, positions, indices, submeshes, { .slots = slot_names, .slot_materials = defaults } );
    }

    std::vector<std::byte> make_mesh_file( const guid& id, u32 submesh_count, u32 lod_count )
    {
        // 三角形を submesh_count 個(頂点 3 × submesh_count)
        std::vector<float> positions;
        std::vector<u32> indices;
        std::vector<mf::submesh> submeshes;
        for( u32 s = 0; s < submesh_count; ++s )
        {
            const float z = static_cast<float>( s ) * 0.1f;
            for( const auto& p : { std::array{ 0.0f, 0.0f, z }, std::array{ 1.0f, 0.0f, z }, std::array{ 0.0f, 1.0f, z } } )
            {
                positions.insert( positions.end(), p.begin(), p.end() );
                indices.push_back( static_cast<u32>( indices.size() ) );
            }
            submeshes.push_back( { 3 * s, 3, 0, 0, unit_bounds() } );
        }
        return write_mesh_file( id, positions, indices, submeshes, { .lod_count = lod_count } );
    }

    std::vector<std::byte> make_skinned_mesh_file( const guid& id, const guid& skeleton, u32 joint_count )
    {
        // 三角形 1 つ。頂点 v はジョイント v % joint_count に重み 1 で付く
        const std::vector<float> positions = { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
        skin_data skin;
        skin.info = { skeleton, joint_count, {} };
        for( u32 v = 0; v < 3; ++v )
        {
            mf::skin_vertex sv = {};
            sv.joints[ 0 ] = static_cast<u16>( v % joint_count );
            sv.weights[ 0 ] = 65535;
            skin.vertices.push_back( sv );
        }
        for( u32 j = 0; j < joint_count; ++j )
        {
            skin.bounds.push_back( j < 3 ? mf::joint_bounds{ { positions[ j * 3 ], positions[ j * 3 + 1 ], positions[ j * 3 + 2 ] }, 0.1f }
                                         : mf::joint_bounds{ { 0.0f, 0.0f, 0.0f }, -1.0f } );
        }
        return write_mesh_file( id, positions, { 0, 1, 2 }, { { 0, 3, 0, 0, unit_bounds() } }, { .skin = &skin } );
    }

    std::vector<std::byte> make_morph_mesh_file( const guid& id, const guid& skeleton, u32 joint_count )
    {
        // 三角形 1 つとブレンドシェイプ 2 つ: open(頂点 2 を +Y へ 2、既定 0)、wide(頂点 1 を +X へ 1、既定 0.5)
        const std::vector<float> positions = { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
        morph_data morph;
        const std::string names = "openwide";
        morph.names.assign( names.begin(), names.end() );
        morph.targets = { { 0, 4, 0.0f, 2.0f }, { 4, 4, 0.5f, 1.0f } };
        morph.ranges = { 0, 0, 1, 2 };
        morph.deltas = { { 1, { 1.0f, 0.0f, 0.0f }, {}, {} }, { 0, { 0.0f, 2.0f, 0.0f }, {}, {} } };
        skin_data skin;
        if( skeleton.valid() )
        {
            skin.info = { skeleton, joint_count, {} };
            for( u32 v = 0; v < 3; ++v )
            {
                mf::skin_vertex sv = {};
                sv.weights[ 0 ] = 65535;
                skin.vertices.push_back( sv );
            }
            skin.bounds.assign( joint_count, mf::joint_bounds{ { 0.0f, 0.0f, 0.0f }, 2.0f } );
        }
        return write_mesh_file( id, positions, { 0, 1, 2 }, { { 0, 3, 0, 0, unit_bounds() } },
                                { .skin = skeleton.valid() ? &skin : nullptr, .morph = &morph } );
    }

    std::vector<std::byte> make_floor_mesh_file( const guid& id, float half_size, float height, bool lightmap_uvs )
    {
        // y = height の水平な正方形(上から見て反時計回り = 表が +Y)
        const float h = half_size;
        const std::vector<float> positions = { -h, height, -h, -h, height, h, h, height, h, h, height, -h };
        const std::vector<u32> indices = { 0, 1, 2, 0, 2, 3 };
        // ライトマップの UV: 正方形をそのまま [0, 1] に
        const lightmap_data lightmap{ .info = { 64, 4.0f * h * h, {} }, .uvs = { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f } };
        return write_mesh_file( id, positions, indices, { { 0, 6, 0, 0, unit_bounds() } }, { .lightmap = lightmap_uvs ? &lightmap : nullptr } );
    }

    std::vector<std::byte> make_sound_file( const guid& id, u32 sample_rate, u32 channels, u64 frame_count, u64 loop_start, u64 loop_end )
    {
        namespace sf = asset::sound_format;
        std::vector<i16> samples( frame_count * channels );
        for( u64 i = 0; i < samples.size(); ++i )
        {
            samples[ i ] = static_cast<i16>( ( i * 97 ) % 20000 - 10000 );
        }
        const sf::sound_info info{ .format = sf::codec::pcm_s16,
                                   .sample_rate = sample_rate,
                                   .channels = channels,
                                   .reserved = 0,
                                   .frame_count = frame_count,
                                   .loop_start = loop_start,
                                   .loop_end = loop_end != 0 ? loop_end : frame_count };
        asset::chunk_file::writer writer;
        writer.add_value( sf::chunk_info, info );
        writer.add( sf::chunk_data, samples );
        return writer.finish( sf::magic, sf::version, id );
    }

    std::vector<std::byte> make_vorbis_sound_file( const guid& id, std::span<const std::byte> ogg, u32 sample_rate, u32 channels, u64 frame_count,
                                                   u64 loop_start, u64 loop_end )
    {
        namespace sf = asset::sound_format;
        const sf::sound_info info{ .format = sf::codec::vorbis,
                                   .sample_rate = sample_rate,
                                   .channels = channels,
                                   .reserved = 0,
                                   .frame_count = frame_count,
                                   .loop_start = loop_start,
                                   .loop_end = loop_end != 0 ? loop_end : frame_count };
        asset::chunk_file::writer writer;
        writer.add_value( sf::chunk_info, info );
        writer.add( sf::chunk_data, ogg );
        return writer.finish( sf::magic, sf::version, id );
    }

    std::vector<std::byte> make_texture_file( const guid& id, u32 size )
    {
        const u32 mip_count = static_cast<u32>( std::bit_width( size ) ) - 2;   // 4x4 まで
        byte_writer out;
        out.put( tf::file_header{ tf::magic, tf::version, id, tf::pixel_format::bc7_srgb, size, size, mip_count, tf::usage::base_color, {} } );
        u64 offset = sizeof( tf::file_header ) + sizeof( tf::mip_entry ) * mip_count;
        for( u32 i = 0; i < mip_count; ++i )
        {
            const u32 blocks = ( size >> i ) / 4;
            const u32 bytes = blocks * blocks * 16;
            out.put( tf::mip_entry{ offset, bytes, size >> i, size >> i, blocks * 16, blocks } );
            offset += bytes;
        }
        for( u64 i = sizeof( tf::file_header ) + sizeof( tf::mip_entry ) * mip_count; i < offset; ++i )
        {
            out.put( std::byte{ 0 } );
        }
        return out.take();
    }

    // =========================================================================

    void asset_folder::add( const guid& id, std::string_view type, std::string_view file_name, std::span<const std::byte> data )
    {
        m_folder.write( file_name, data );
        m_manifest += std::format( "{}\t{}\t{}\ttest/{}\n", id.to_string(), type, file_name, file_name );
    }

    void asset_folder::add_mesh( const guid& id, u32 submesh_count, u32 lod_count )
    {
        add( id, "mesh", id.to_string() + ".nmesh", make_mesh_file( id, submesh_count, lod_count ) );
    }

    void asset_folder::add_material( const guid& id, std::string_view text )
    {
        add( id, "material", id.to_string() + ".nmat", std::as_bytes( std::span( text ) ) );
    }

    void asset_folder::add_material_mesh( const guid& id, std::span<const guid> defaults )
    {
        add( id, "mesh", id.to_string() + ".nmesh", make_material_mesh_file( id, defaults ) );
    }

    void asset_folder::add_skinned_mesh( const guid& id, const guid& skeleton, u32 joint_count )
    {
        add( id, "mesh", id.to_string() + ".nmesh", make_skinned_mesh_file( id, skeleton, joint_count ) );
    }

    void asset_folder::add_morph_mesh( const guid& id, const guid& skeleton, u32 joint_count )
    {
        add( id, "mesh", id.to_string() + ".nmesh", make_morph_mesh_file( id, skeleton, joint_count ) );
    }

    void asset_folder::add_floor_mesh( const guid& id, float half_size, float height, bool lightmap_uvs )
    {
        add( id, "mesh", id.to_string() + ".nmesh", make_floor_mesh_file( id, half_size, height, lightmap_uvs ) );
    }

    void asset_folder::add_sound( const guid& id, u32 sample_rate, u32 channels, u64 frame_count )
    {
        add( id, "sound", id.to_string() + ".nsound", make_sound_file( id, sample_rate, channels, frame_count ) );
    }

    void asset_folder::add_texture( const guid& id, u32 size )
    {
        add( id, "texture", id.to_string() + ".ntex", make_texture_file( id, size ) );
    }

    std::vector<std::byte> make_lightmap_file( const guid& id, u32 page_count, u32 resolution, bool cooked )
    {
        namespace lmf = asset::lightmap_format;
        const lmf::lightmap_info info{ .page_count = page_count,
                                       .resolution = resolution,
                                       .direction = cooked ? lmf::direction_encoding::bc7 : lmf::direction_encoding::rgba8,
                                       .reserved = 0 };
        std::vector<std::byte> color;
        for( u32 page = 0; page < page_count; ++page )
        {
            color.insert( color.end(), lmf::color_page_bytes( resolution ), static_cast<std::byte>( page ) );
        }
        const std::vector<std::byte> direction( lmf::direction_page_bytes( resolution, info.direction ) * page_count, std::byte{ 0x80 } );
        return asset::write_lightmap_file( info, color, direction, id );
    }

    void asset_folder::add_lightmap( const guid& id, u32 page_count, u32 resolution )
    {
        add( id, "lightmaps", id.to_string() + ".nlmap", make_lightmap_file( id, page_count, resolution ) );
    }

    void asset_folder::add_environment( const guid& id )
    {
        namespace ef = asset::environment_format;
        const ef::environment_info info{ .format = ef::pixel_format::bc6h, .face_size = 8, .mip_count = 4 };
        std::array<ef::sh_coefficient, ef::sh_count> sh = {};
        for( u32 i = 0; i < ef::sh_count; ++i )
        {
            const float s = static_cast<float>( i + 1 ) / 10.0f;
            sh[ i ] = { s, s * 2.0f, s * 3.0f };
        }
        const std::vector<std::byte> cube( static_cast<std::size_t>( ef::cube_size( info.face_size, info.mip_count ) ) );
        asset::chunk_file::writer writer;
        writer.add_value( ef::chunk_info, info );
        writer.add( ef::chunk_sh, std::span<const ef::sh_coefficient>( sh ) );
        writer.add( ef::chunk_cube, cube );
        add( id, "environment", id.to_string() + ".nibl", writer.finish( ef::magic, ef::version, id ) );
    }

    void asset_folder::add_broken( const guid& id, std::string_view type )
    {
        const std::byte junk[] = { std::byte{ 'x' }, std::byte{ 'y' } };
        add( id, type, id.to_string() + ".broken", junk );
    }

    void asset_folder::finish() const
    {
        std::ofstream file( m_folder.path() / "asset_manifest.txt", std::ios::binary );
        file << m_manifest;
    }

    // =========================================================================

    shader_folder::shader_folder( std::initializer_list<std::string_view> names )
    {
        const std::byte dummy[ 16 ] = {};
        for( const std::string_view name : names )
        {
            m_folder.write( std::string( name ) + ".cso", dummy );
        }
        // エンジンの共通のデータ(engine/CMakeLists.txt の ne_data)
        const std::vector<std::byte> brdf_lut( static_cast<std::size_t>( asset::brdf_lut_format::file_size ) );
        m_folder.write( asset::brdf_lut_format::file_name, brdf_lut );
    }

    std::vector<std::byte> make_skeleton_file( const guid& id, std::span<const test_joint> joints )
    {
        namespace sf = asset::skeleton_format;
        asset::skeleton_file_contents c;
        c.id = id;
        std::vector<glm::vec3> model;
        for( u32 j = 0; j < joints.size(); ++j )
        {
            const test_joint& joint = joints[ j ];
            sf::joint out = {};
            out.parent = joint.parent;
            std::memcpy( out.translation, &joint.translation[ 0 ], sizeof( out.translation ) );
            out.rotation[ 3 ] = 1.0f;
            out.scale[ 0 ] = out.scale[ 1 ] = out.scale[ 2 ] = 1.0f;
            c.joints.push_back( out );

            sf::joint_name name = {};
            std::memcpy( name.text, joint.name.data(), std::min( joint.name.size(), sizeof( name.text ) - 1 ) );   // strncpy は MSVC で C4996
            c.names.push_back( name );

            model.push_back( joint.translation + ( joint.parent >= 0 ? model[ static_cast<std::size_t>( joint.parent ) ] : glm::vec3( 0.0f ) ) );
            c.skin_joints.push_back( j );
            sf::matrix inverse = {};   // 初期のトランスフォームのモデル空間の逆行列(移動だけ。列優先)
            inverse.m[ 0 ] = inverse.m[ 5 ] = inverse.m[ 10 ] = inverse.m[ 15 ] = 1.0f;
            inverse.m[ 12 ] = -model.back().x;
            inverse.m[ 13 ] = -model.back().y;
            inverse.m[ 14 ] = -model.back().z;
            c.inverse_bind.push_back( inverse );
        }
        return asset::build_skeleton_file( c );
    }
}
