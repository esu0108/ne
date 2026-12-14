// FBX の読み込み(ufbx): シーン → model_data(スケルトン → マテリアルのスロット → メッシュ → アニメーション)と、取り込みのマテリアルと画像(model_materials)

#include "fbx_importer.h"

#include "fbx_animation.h"
#include "fbx_mesh_reader.h"
#include "fbx_util.h"

#include "ne/core/utf8.h"

#include <algorithm>
#include <array>
#include <format>
#include <memory>
#include <optional>
#include <string>

namespace ne::cook
{
    namespace mf = asset::mesh_format;
    namespace matf = asset::material_format;
    using fbx::view;

    namespace
    {
        struct scene_deleter
        {
            void operator()( ufbx_scene* fbx_scene ) const noexcept { ufbx_free_scene( fbx_scene ); }
        };
        using scene_ptr = std::unique_ptr<ufbx_scene, scene_deleter>;

        // 読むもの(マテリアルと画像なら embedded、メッシュとアニメーションなら all)
        enum class scene_content
        {
            embedded,   // 埋め込みの画像の中身だけ
            all,        // 形とアニメーション(画像は読まない)
        };

        result<scene_ptr> load_scene( const std::filesystem::path& path, float scale, scene_content content )
        {
            ufbx_load_opts opts = {};
            opts.target_axes = ufbx_axes_right_handed_y_up;
            opts.target_unit_meters = 1.0 / static_cast<double>( scale > 0.0f ? scale : 1.0f );   // 出力の 1 が何メートルか
            opts.space_conversion = UFBX_SPACE_CONVERSION_MODIFY_GEOMETRY;   // ルートに変換を残さず、頂点と変換を直す
            opts.generate_missing_normals = true;
            opts.load_external_files = false;   // 画像は自分で探す
            opts.ignore_geometry = content != scene_content::all;
            opts.ignore_animation = content != scene_content::all;
            opts.ignore_embedded = content != scene_content::embedded;
            const std::string file = path_to_generic_utf8( path );
            ufbx_error error = {};
            ufbx_scene* fbx_scene = ufbx_load_file_len( file.data(), file.size(), &opts, &error );
            if( fbx_scene == nullptr )
            {
                std::array<char, 1024> text = {};
                ufbx_format_error( text.data(), text.size(), &error );
                return make_error( std::format( "FBX を読み込めません: {} ({})", file, std::string_view( text.data() ) ) );
            }
            return scene_ptr( fbx_scene );
        }

        // 外部の画像: FBX からの相対パス、FBX の隣(ファイル名だけ)、隣の Textures/(取り込んだモデル)、絶対パスの順に探す
        std::optional<std::filesystem::path> find_image( const ufbx_texture_file& file, const std::filesystem::path& directory )
        {
            std::filesystem::path candidates[ 4 ];
            std::size_t count = 0;
            if( file.relative_filename.length > 0 )
            {
                candidates[ count++ ] = directory / fbx::path_of( file.relative_filename );
            }
            if( file.filename.length > 0 )
            {
                candidates[ count++ ] = directory / fbx::path_of( file.filename ).filename();
                candidates[ count++ ] = directory / "Textures" / fbx::path_of( file.filename ).filename();
            }
            if( file.absolute_filename.length > 0 )
            {
                candidates[ count++ ] = fbx::path_of( file.absolute_filename );
            }
            for( std::size_t i = 0; i < count; ++i )
            {
                std::error_code ec;
                if( std::filesystem::is_regular_file( candidates[ i ], ec ) )
                {
                    return candidates[ i ];
                }
            }
            return std::nullopt;
        }

        // テクスチャ → 画像の番号(scene.texture_files の並び。無ければ -1)
        i32 image_of( const ufbx_texture* texture ) noexcept
        {
            if( texture == nullptr )
            {
                return -1;
            }
            if( !texture->has_file && texture->file_textures.count > 0 )
            {
                texture = texture->file_textures.data[ 0 ];   // 重ねたテクスチャ: 最初の画像
            }
            return texture->has_file ? static_cast<i32>( texture->file_index ) : -1;
        }

        float real_or( const ufbx_material_map& map, float fallback ) noexcept
        {
            return map.has_value ? static_cast<float>( map.value_real ) : fallback;
        }

        // ufbx が PBR の値にそろえたもの(Phong などの古いマテリアルも)から作る
        matf::material convert_material( const ufbx_material& source )
        {
            const ufbx_material_pbr_maps& pbr = source.pbr;
            matf::material m = default_material();
            const float base_factor = real_or( pbr.base_factor, 1.0f );
            if( pbr.base_color.has_value )
            {
                for( int i = 0; i < 3; ++i )
                {
                    m.base_color[ i ] = static_cast<float>( pbr.base_color.value_vec4.v[ i ] ) * base_factor;
                }
                if( pbr.base_color.value_components >= 4 )
                {
                    m.base_color[ 3 ] = static_cast<float>( pbr.base_color.value_vec4.w );
                }
            }
            m.base_color[ 3 ] *= std::clamp( real_or( pbr.opacity, 1.0f ), 0.0f, 1.0f );
            m.metallic = std::clamp( real_or( pbr.metalness, 0.0f ), 0.0f, 1.0f );
            m.roughness = std::clamp( real_or( pbr.roughness, 0.5f ), 0.0f, 1.0f );
            if( pbr.emission_color.has_value )
            {
                const float factor = real_or( pbr.emission_factor, 1.0f );
                for( int i = 0; i < 3; ++i )
                {
                    m.emissive[ i ] = static_cast<float>( pbr.emission_color.value_vec3.v[ i ] ) * factor;
                }
            }
            if( m.base_color[ 3 ] < 0.999f || pbr.opacity.texture != nullptr )
            {
                m.alpha = matf::alpha_mode::blend;
            }
            m.flags = source.features.double_sided.enabled ? matf::material_flag_double_sided : 0u;
            return m;
        }

        // マテリアルのスロット(cook と取り込みの両方): scene.materials ごとに 1 つと、その名前。値とテクスチャは読まない(取り込みだけ: read_material())
        void add_material_slots( const ufbx_scene& fbx_scene, fbx::mesh_reader& reader, std::vector<std::string>& names )
        {
            reader.material_remap.resize( fbx_scene.materials.count );
            for( std::size_t i = 0; i < fbx_scene.materials.count; ++i )
            {
                const ufbx_material& material = *fbx_scene.materials.data[ i ];
                reader.material_remap[ material.typed_id ] = static_cast<u32>( reader.mesh.material_count() );
                reader.mesh.material_sources.push_back( static_cast<i32>( i ) );   // scene.materials の並び(model_materials と同じ)
                names.emplace_back( view( material.name ) );
            }
        }

        // マテリアルの値とテクスチャ(取り込みだけ)。テクスチャの参照は textures に足す。
        // ORM の G・B は粗さと金属度を 1 枚に入れた画像だけ使える(別々の画像・片方だけなら使わない)
        model_materials::material read_material( const ufbx_material& material, std::vector<model_materials::texture_ref>& textures )
        {
            using usage = asset::texture_format::usage;
            const ufbx_material_pbr_maps& pbr = material.pbr;
            model_materials::material out{ .name = std::string( view( material.name ) ), .values = convert_material( material ) };
            model_materials::material_textures& refs = out.textures;
            refs.base_color = texture_for( textures, usage::base_color, image_of( pbr.base_color.texture ) );
            refs.normal = texture_for( textures, usage::normal, image_of( pbr.normal_map.texture ) );
            refs.emissive = texture_for( textures, usage::emissive, image_of( pbr.emission_color.texture ) );
            const i32 roughness = image_of( pbr.roughness.texture );
            const i32 metalness = image_of( pbr.metalness.texture );
            if( roughness != metalness )
            {
                out.warnings.emplace_back( "粗さと金属度が別々の画像(または片方だけ)です(粗さと金属度のテクスチャは使いません)" );
            }
            refs.orm = texture_for( textures, usage::orm, roughness == metalness ? roughness : -1, image_of( pbr.ambient_occlusion.texture ) );
            return out;
        }

        // スキンのあるファイルは、スキンのあるメッシュだけ(メッシュの空間のまま)。無ければ全部(ワールドに焼き込む)。
        // 読み飛ばしたメッシュの数を返す
        u32 import_meshes( const ufbx_scene& fbx_scene, fbx::mesh_reader& reader )
        {
            u32 skipped = 0;
            for( std::size_t n = 0; n < fbx_scene.nodes.count; ++n )
            {
                const ufbx_node& node = *fbx_scene.nodes.data[ n ];
                if( node.mesh == nullptr )
                {
                    continue;
                }
                const ufbx_mesh& mesh = *node.mesh;
                if( reader.palette == nullptr )
                {
                    reader.add_mesh( node, mesh, mesh_placement{ .world = fbx::to_glm( node.geometry_to_world ) }, nullptr );
                }
                else if( mesh.skin_deformers.count > 0 )
                {
                    reader.extra_skins += static_cast<u32>( mesh.skin_deformers.count - 1 );
                    reader.add_mesh( node, mesh, mesh_placement{ .world = glm::mat4( 1.0f ) }, mesh.skin_deformers.data[ 0 ] );
                }
                else
                {
                    ++skipped;
                }
            }
            return skipped;
        }

        // 読み飛ばしたものと、直したものを知らせる(マテリアルは知らせない: 取り込みが知らせる)
        void report_skipped( const std::filesystem::path& path, const fbx::mesh_reader& reader, u32 skipped_meshes, u32 skipped_animations, u32 lights )
        {
            warn_skipped( path, skipped_animations, "スケルトンのジョイントの移動・回転・拡大と、ブレンドシェイプの重み以外のアニメーション(ノードの動きなど)",
                          "(ノードのポーズはメッシュに焼き込みます)" );
            warn_skipped( path, lights, "光", "(モデルは 1 つのメッシュです。光はシーンに置いてください)" );
            warn_skipped( path, reader.extra_skins, "メッシュの 2 つ目からのスキン", "(最初の 1 つだけを使います)" );
            warn_skipped( path, skipped_meshes, "スキンのあるファイルの、スキンの無いメッシュ" );
            warn_found( path, reader.unweighted_vertices, "スキンの重みの無い頂点", "(最初のジョイントに付けます)" );
            warn_skipped( path, reader.invalid_joints, "範囲外のジョイントを指すスキンの重み" );
            warn_skipped( path, reader.skipped_faces, "点と線の面" );
        }
    }

    result<model_data> import_fbx( const std::filesystem::path& path, const model_import_options& options )
    {
        auto loaded = load_scene( path, options.scale, scene_content::all );
        if( !loaded )
        {
            return loaded.error();
        }
        const ufbx_scene& fbx_scene = *loaded.value();

        model_data model;
        fbx::mesh_reader reader( model.mesh );
        std::vector<i32> node_to_joint;
        fbx::skin_palette palette;
        if( fbx::has_skin( fbx_scene ) )
        {
            model.skeleton = fbx::import_skeleton( fbx_scene, node_to_joint, palette );
            reader.skin_joint_count = static_cast<u32>( model.skeleton->skin_joints.size() );
            model.mesh.skin_info = mf::skin_info{ {}, reader.skin_joint_count, {} };
            reader.palette = &palette;
        }
        add_material_slots( fbx_scene, reader, model.material_names );
        const u32 skipped_meshes = import_meshes( fbx_scene, reader );
        model.animations = fbx::import_animations( fbx_scene, model.skeleton ? &*model.skeleton : nullptr, node_to_joint, reader.morph_channels,
                                                   std::max( options.animation_rate, 1.0f ) );
        report_skipped( path, reader, skipped_meshes, fbx::skipped_node_animations( fbx_scene, node_to_joint ), static_cast<u32>( fbx_scene.lights.count ) );
        return model;
    }

    result<model_materials> read_fbx_materials( const std::filesystem::path& path )
    {
        auto loaded = load_scene( path, 1.0f, scene_content::embedded );
        if( !loaded )
        {
            return loaded.error();
        }
        const ufbx_scene& fbx_scene = *loaded.value();
        model_materials out;
        for( std::size_t i = 0; i < fbx_scene.materials.count; ++i )
        {
            out.materials.push_back( read_material( *fbx_scene.materials.data[ i ], out.textures ) );
        }
        for( std::size_t i = 0; i < fbx_scene.texture_files.count; ++i )
        {
            const ufbx_texture_file& file = fbx_scene.texture_files.data[ i ];
            model_materials::image& entry = out.images.emplace_back();
            entry.name = path_to_utf8( fbx::path_of( file.filename ).stem() );
            if( file.content.size > 0 )
            {
                const auto* data = static_cast<const std::byte*>( file.content.data );
                entry.bytes.assign( data, data + file.content.size );
            }
            else
            {
                entry.file = find_image( file, path.parent_path() );
            }
        }
        return out;
    }
}
