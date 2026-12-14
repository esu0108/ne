#include "gltf_importer.h"

#include "gltf_animation.h"
#include "gltf_mesh_reader.h"
#include "model_import_util.h"

#include "ne/asset/material_file.h"
#include "ne/core/file.h"
#include "ne/core/utf8.h"

#include <glm/glm.hpp>

#include <fastgltf/core.hpp>
#include <fastgltf/glm_element_traits.hpp>
#include <fastgltf/tools.hpp>
#include <fastgltf/types.hpp>

#include <simdjson.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <span>
#include <variant>

namespace ne::cook
{
    namespace mf = asset::material_format;

    namespace
    {
        constexpr fastgltf::Extensions supported_extensions = fastgltf::Extensions::KHR_mesh_quantization |
                                                              fastgltf::Extensions::KHR_texture_transform |
                                                              fastgltf::Extensions::KHR_materials_emissive_strength |
                                                              fastgltf::Extensions::KHR_materials_unlit | fastgltf::Extensions::KHR_materials_sheen |
                                                              fastgltf::Extensions::KHR_materials_clearcoat |
                                                              fastgltf::Extensions::KHR_lights_punctual;   // 光は読まない(必須にするファイルを開けるように)

        // メッシュの extras の targetNames(ブレンドシェイプの名前。glTF の慣例で、仕様には無い)を集める
        void read_extras( simdjson::dom::object* extras, std::size_t index, fastgltf::Category category, void* user ) noexcept
        {
            if( extras == nullptr || category != fastgltf::Category::Meshes )
            {
                return;
            }
            simdjson::dom::array names;
            if( ( *extras )[ "targetNames" ].get_array().get( names ) != simdjson::SUCCESS )
            {
                return;
            }
            auto& all = *static_cast<std::vector<std::vector<std::string>>*>( user );
            if( all.size() <= index )
            {
                all.resize( index + 1 );
            }
            for( const simdjson::dom::element name : names )
            {
                std::string_view text;
                all[ index ].emplace_back( name.get_string().get( text ) == simdjson::SUCCESS ? text : std::string_view() );
            }
        }

        std::string error_text( fastgltf::Error error )
        {
            return std::string( fastgltf::getErrorMessage( error ) );
        }

        // ファイルが必須にしている拡張のうち、対応していないもの(「、」でつなぐ。読めなければ空)
        std::string unsupported_required_extensions( const std::filesystem::path& path )
        {
            const std::string bytes = read_text_file( path ).value_or( std::string() );
            std::string_view json = bytes;
            if( json.size() >= 20 && json.starts_with( "glTF" ) )   // .glb: 12 バイトの見出しの後の最初のチャンクが JSON
            {
                u32 length = 0;
                std::memcpy( &length, bytes.data() + 12, sizeof( length ) );
                json = json.substr( 20, length );
            }
            simdjson::dom::parser parser;
            simdjson::dom::element root;
            simdjson::dom::array required;
            if( parser.parse( simdjson::padded_string( json ) ).get( root ) != simdjson::SUCCESS ||
                root[ "extensionsRequired" ].get_array().get( required ) != simdjson::SUCCESS )
            {
                return {};
            }
            const auto supported = fastgltf::stringifyExtensionBits( supported_extensions );
            std::string names;
            for( const simdjson::dom::element name : required )
            {
                std::string_view text;
                if( name.get_string().get( text ) == simdjson::SUCCESS && std::ranges::find( supported, text ) == supported.end() )
                {
                    names += names.empty() ? "" : "、";
                    names += text;
                }
            }
            return names;
        }

        glm::mat4 to_glm( const fastgltf::math::fmat4x4& m )
        {
            glm::mat4 out( 1.0f );
            for( int c = 0; c < 4; ++c )
            {
                for( int r = 0; r < 4; ++r )
                {
                    out[ c ][ r ] = m[ static_cast<std::size_t>( c ) ][ static_cast<std::size_t>( r ) ];
                }
            }
            return out;
        }

        mf::material convert_material( const fastgltf::Material& source )
        {
            mf::material m = {};
            for( int i = 0; i < 4; ++i )
            {
                m.base_color[ i ] = static_cast<float>( source.pbrData.baseColorFactor[ static_cast<std::size_t>( i ) ] );
            }
            for( int i = 0; i < 3; ++i )
            {
                m.emissive[ i ] = static_cast<float>( source.emissiveFactor[ static_cast<std::size_t>( i ) ] *
                                                      source.emissiveStrength );
            }
            m.metallic = static_cast<float>( source.pbrData.metallicFactor );
            m.roughness = static_cast<float>( source.pbrData.roughnessFactor );
            m.alpha_cutoff = static_cast<float>( source.alphaCutoff );
            switch( source.alphaMode )
            {
            case fastgltf::AlphaMode::Opaque: m.alpha = mf::alpha_mode::opaque; break;
            case fastgltf::AlphaMode::Mask: m.alpha = mf::alpha_mode::mask; break;
            case fastgltf::AlphaMode::Blend: m.alpha = mf::alpha_mode::blend; break;
            }
            m.flags = source.doubleSided ? mf::material_flag_double_sided : 0u;
            m.normal_scale = source.normalTexture ? static_cast<float>( source.normalTexture->scale ) : 1.0f;
            m.occlusion_strength = source.occlusionTexture ? static_cast<float>( source.occlusionTexture->strength ) : 1.0f;
            // シェーディングモデル(1 つだけ。unlit → sheen → clearcoat の順に選ぶ)
            if( source.unlit )
            {
                asset::set_shading_model( m, mf::shading_model::unlit );
            }
            else if( source.sheen )
            {
                asset::set_shading_model( m, mf::shading_model::sheen );
                for( int i = 0; i < 3; ++i )
                {
                    m.model_color[ i ] = static_cast<float>( source.sheen->sheenColorFactor[ static_cast<std::size_t>( i ) ] );
                }
                m.model_values[ 0 ] = static_cast<float>( source.sheen->sheenRoughnessFactor );
            }
            else if( source.clearcoat )
            {
                asset::set_shading_model( m, mf::shading_model::clearcoat );
                m.model_values[ 0 ] = static_cast<float>( source.clearcoat->clearcoatFactor );
                m.model_values[ 1 ] = static_cast<float>( source.clearcoat->clearcoatRoughnessFactor );
            }
            return m;
        }

        // テクスチャの番号 → 画像の番号(無ければ -1)
        i32 image_of( const fastgltf::Asset& document, std::size_t texture_index )
        {
            if( texture_index >= document.textures.size() || !document.textures[ texture_index ].imageIndex )
            {
                return -1;
            }
            return static_cast<i32>( *document.textures[ texture_index ].imageIndex );
        }

        // 画像の中身(元のファイルの PNG / JPEG のバイト列)
        std::vector<std::byte> image_bytes( const fastgltf::Asset& document, const fastgltf::Image& gltf_image,
                                            const std::filesystem::path& directory )
        {
            std::vector<std::byte> out;
            std::visit( fastgltf::visitor{
                            [ & ]( const fastgltf::sources::Array& array ) { out.assign( array.bytes.begin(), array.bytes.end() ); },
                            [ & ]( const fastgltf::sources::Vector& vector ) { out = vector.bytes; },
                            [ & ]( const fastgltf::sources::ByteView& view ) { out.assign( view.bytes.begin(), view.bytes.end() ); },
                            [ & ]( const fastgltf::sources::URI& uri ) {
                                if( uri.uri->isLocalPath() )
                                {
                                    if( auto bytes = read_binary_file( directory / uri.uri->fspath() ); bytes )
                                    {
                                        out = std::move( bytes ).value();
                                    }
                                }
                            },
                            [ & ]( const fastgltf::sources::BufferView& source ) {
                                const fastgltf::BufferView& view = document.bufferViews[ source.bufferViewIndex ];
                                const fastgltf::Buffer& buffer = document.buffers[ view.bufferIndex ];
                                if( const auto* array = std::get_if<fastgltf::sources::Array>( &buffer.data ) )
                                {
                                    const auto begin = array->bytes.begin() + static_cast<std::ptrdiff_t>( view.byteOffset );
                                    out.assign( begin, begin + static_cast<std::ptrdiff_t>( view.byteLength ) );
                                }
                            },
                            []( const auto& ) {},
                        },
                        gltf_image.data );
            return out;
        }

        result<fastgltf::Asset> load_asset( fastgltf::Parser& parser, const std::filesystem::path& path,
                                            fastgltf::Options options )
        {
            auto data = fastgltf::GltfDataBuffer::FromPath( path );
            if( data.error() != fastgltf::Error::None )
            {
                return make_error( std::format( "glTF を読み込めません: {} ({})", path_to_generic_utf8( path ), error_text( data.error() ) ) );
            }
            auto parsed = parser.loadGltf( data.get(), path.parent_path(), options );
            if( parsed.error() != fastgltf::Error::None )
            {
                if( parsed.error() == fastgltf::Error::MissingExtensions || parsed.error() == fastgltf::Error::UnknownRequiredExtension )
                {
                    if( const std::string names = unsupported_required_extensions( path ); !names.empty() )
                    {
                        return make_error( std::format( "glTF を解析できません: {} (必須の拡張 {} に対応していません)", path_to_generic_utf8( path ), names ) );
                    }
                }
                return make_error( std::format( "glTF を解析できません: {} ({})", path_to_generic_utf8( path ), error_text( parsed.error() ) ) );
            }
            return std::move( parsed.get() );
        }

        // スケルトン(最初のスキン)。node_to_joint はノードの番号 → ジョイントの番号
        void import_skin( const std::filesystem::path& path, float scale, gltf::mesh_reader& reader, model_data& model, std::vector<i32>& node_to_joint )
        {
            const fastgltf::Asset& document = reader.asset;
            if( document.skins.empty() )
            {
                return;
            }
            warn_skipped( path, static_cast<u32>( document.skins.size() - 1 ), "2 つ目からのスキン", "(最初の 1 つだけを使います)" );
            model.skeleton = gltf::import_skeleton( document, document.skins[ 0 ], scale, node_to_joint );
            reader.skin_joint_count = static_cast<u32>( model.skeleton->skin_joints.size() );
            reader.mesh.skin_info = asset::mesh_format::skin_info{ {}, reader.skin_joint_count, {} };
        }

        uv_transform uv_transform_of( const fastgltf::TextureInfo& info )
        {
            if( !info.transform )
            {
                return {};
            }
            const fastgltf::TextureTransform& t = *info.transform;
            return { .offset = glm::vec2( t.uvOffset[ 0 ], t.uvOffset[ 1 ] ), .scale = glm::vec2( t.uvScale[ 0 ], t.uvScale[ 1 ] ), .rotation = t.rotation };
        }

        // マテリアルが使うテクスチャ(ベースカラーが先頭)
        std::vector<const fastgltf::TextureInfo*> texture_infos( const fastgltf::Material& material )
        {
            std::vector<const fastgltf::TextureInfo*> textures;
            const auto add = [ &textures ]( const auto& info ) {
                if( info )
                {
                    textures.push_back( &*info );
                }
            };
            add( material.pbrData.baseColorTexture );
            add( material.normalTexture );
            add( material.pbrData.metallicRoughnessTexture );
            add( material.occlusionTexture );
            add( material.emissiveTexture );
            if( material.sheen )
            {
                add( material.sheen->sheenColorTexture );
            }
            if( material.clearcoat )
            {
                add( material.clearcoat->clearcoatTexture );
                add( material.clearcoat->clearcoatRoughnessTexture );
            }
            return textures;
        }

        // マテリアルの UV の変換(KHR_texture_transform): ベースカラー(無ければ最初のテクスチャ)のもの。
        // テクスチャごとに違うもの・2 つ目の UV に変える指定(texCoord)は使えない(取り込みが uv_transform_warnings() で知らせる)
        uv_transform material_uv_transform( const fastgltf::Material& material )
        {
            const std::vector<const fastgltf::TextureInfo*> textures = texture_infos( material );
            return textures.empty() ? uv_transform{} : uv_transform_of( *textures.front() );
        }

        void uv_transform_warnings( const fastgltf::Material& material, std::vector<std::string>& warnings )
        {
            const std::vector<const fastgltf::TextureInfo*> textures = texture_infos( material );
            if( textures.empty() )
            {
                return;
            }
            const uv_transform chosen = uv_transform_of( *textures.front() );
            if( std::ranges::any_of( textures, [ & ]( const fastgltf::TextureInfo* info ) { return !( uv_transform_of( *info ) == chosen ); } ) )
            {
                warnings.push_back( std::format( "テクスチャごとに UV の変換(KHR_texture_transform)が違います({}のものだけを UV に焼き込みます)",
                                                 material.pbrData.baseColorTexture ? "ベースカラー" : "最初のテクスチャ" ) );
            }
            if( std::ranges::any_of( textures, []( const fastgltf::TextureInfo* info ) { return info->transform && info->transform->texCoordIndex; } ) )
            {
                warnings.emplace_back( "UV の変換が使う UV の組を変えています(1 つ目の UV に焼き込みます)" );
            }
        }

        // マテリアルのスロット(cook と取り込みの両方): glTF のマテリアルごとに 1 つ。名前と、頂点の UV に焼き込む変換。
        // 値とテクスチャは読まない(取り込みだけ: read_material())
        void add_material_slots( gltf::mesh_reader& reader, std::vector<std::string>& names )
        {
            for( std::size_t m = 0; m < reader.asset.materials.size(); ++m )
            {
                const fastgltf::Material& material = reader.asset.materials[ m ];
                reader.material_remap.push_back( static_cast<u32>( reader.mesh.material_count() ) );
                reader.mesh.material_sources.push_back( static_cast<i32>( m ) );   // glTF のマテリアルの番号
                names.emplace_back( material.name );
                reader.material_uv_transforms.push_back( material_uv_transform( material ) );   // 頂点の UV に焼き込む(read_uvs)
            }
        }

        // マテリアルの値とテクスチャ(取り込みだけ)。テクスチャの参照は textures に足す
        model_materials::material read_material( const fastgltf::Asset& document, const fastgltf::Material& material,
                                                 std::vector<model_materials::texture_ref>& textures )
        {
            using usage = asset::texture_format::usage;
            model_materials::material out{ .name = std::string( material.name ), .values = convert_material( material ) };
            const auto image_index = [ & ]( const auto& info ) { return info ? image_of( document, info->textureIndex ) : -1; };
            model_materials::material_textures& refs = out.textures;
            refs.base_color = texture_for( textures, usage::base_color, image_index( material.pbrData.baseColorTexture ) );
            refs.normal = texture_for( textures, usage::normal, image_index( material.normalTexture ) );
            // ORM: occlusion(R)と metallic-roughness(G、B)を1枚にする(同じ画像でも別の画像でもよい)
            refs.orm = texture_for( textures, usage::orm, image_index( material.pbrData.metallicRoughnessTexture ), image_index( material.occlusionTexture ) );
            refs.emissive = texture_for( textures, usage::emissive, image_index( material.emissiveTexture ) );
            // モデルのテクスチャ(1 枚): シーンは色(rgb)と粗さ(a)、クリアコートは強さ(R)と粗さ(G)を ORM と同じ組み方で
            if( out.values.model == mf::shading_model::sheen )
            {
                const i32 color = image_index( material.sheen->sheenColorTexture );
                const i32 roughness = image_index( material.sheen->sheenRoughnessTexture );
                if( roughness >= 0 && roughness != color )
                {
                    out.warnings.emplace_back( "シーンの粗さのテクスチャが色のテクスチャと別の画像です(粗さのテクスチャは使いません)" );
                }
                refs.model = texture_for( textures, usage::base_color, color );
            }
            else if( out.values.model == mf::shading_model::clearcoat )
            {
                refs.model = texture_for( textures, usage::orm, image_index( material.clearcoat->clearcoatRoughnessTexture ), image_index( material.clearcoat->clearcoatTexture ) );
            }
            if( material.sheen && material.clearcoat )
            {
                out.warnings.emplace_back( "シーンとクリアコートの両方があります(シーンだけを使います)" );
            }
            uv_transform_warnings( material, out.warnings );
            return out;
        }

        // 既定のシーンのメッシュを足す。スキンのあるファイルは、最初のスキンを使うメッシュだけ(バインドポーズのまま)。
        // 読み飛ばしたスキンの無いメッシュの数を返す
        u32 import_meshes( gltf::mesh_reader& reader, bool skinned )
        {
            fastgltf::Asset& document = reader.asset;
            if( document.scenes.empty() )
            {
                if( !skinned )
                {
                    // シーンが無い glTF: メッシュをそのまま並べる
                    for( std::size_t m = 0; m < document.meshes.size(); ++m )
                    {
                        reader.add_mesh( document.meshes[ m ], m, glm::mat4( 1.0f ), nullptr );
                    }
                }
                return 0;
            }
            u32 skipped_unskinned = 0;
            const std::size_t scene_index = document.defaultScene.value_or( 0 );
            fastgltf::iterateSceneNodes( document, scene_index, fastgltf::math::fmat4x4(), [ & ]( fastgltf::Node& node, const fastgltf::math::fmat4x4& matrix ) {
                if( !node.meshIndex )
                {
                    return;
                }
                if( !skinned )
                {
                    reader.add_mesh( document.meshes[ *node.meshIndex ], *node.meshIndex, to_glm( matrix ), &node );
                }
                else if( node.skinIndex && *node.skinIndex == 0 )
                {
                    reader.add_mesh( document.meshes[ *node.meshIndex ], *node.meshIndex, glm::mat4( 1.0f ), &node, true );
                }
                else
                {
                    ++skipped_unskinned;
                }
            } );
            return skipped_unskinned;
        }

        // 既定のシーンの光(KHR_lights_punctual)を持つノードの数(光は読まない。知らせるだけ)
        u32 scene_lights( fastgltf::Asset& document )
        {
            u32 count = 0;
            if( document.scenes.empty() )
            {
                return 0;
            }
            fastgltf::iterateSceneNodes( document, document.defaultScene.value_or( 0 ), fastgltf::math::fmat4x4(),
                                         [ & ]( fastgltf::Node& node, const fastgltf::math::fmat4x4& ) {
                                             if( node.lightIndex )
                                             {
                                                 ++count;
                                             }
                                         } );
            return count;
        }

        // 読み飛ばしたものと、直したものを知らせる(マテリアルは知らせない: 取り込みが知らせる)
        void report_skipped( const std::filesystem::path& path, const gltf::mesh_reader& reader, u32 skipped_unskinned, u32 skipped_channels, u32 lights )
        {
            warn_skipped( path, skipped_channels, "スケルトンのジョイントの移動・回転・拡大と、ブレンドシェイプの重み以外のアニメーションのチャンネル(ノードの動きなど)",
                          "(ノードのポーズはメッシュに焼き込みます)" );
            warn_skipped( path, lights, "光(KHR_lights_punctual)", "(モデルは 1 つのメッシュです。光はシーンに置いてください)" );
            warn_skipped( path, skipped_unskinned, "スキンのあるファイルの、スキンの無いメッシュ" );
            warn_found( path, reader.unweighted_primitives, "スキンの重みの無いプリミティブ", "(最初のジョイントに付けます)" );
            warn_skipped( path, reader.invalid_joints, "範囲外のジョイントを指すスキンの重み" );
            warn_skipped( path, reader.skipped_primitives, "三角形以外、または POSITION の無いプリミティブ" );
            warn_skipped( path, reader.invalid_index_primitives, "インデックスが頂点の数を超えるプリミティブ" );
        }
    }

    // 読む → スケルトン → マテリアルのスロット → シーンのメッシュ → アニメーション。マテリアルの値と画像は読まない(取り込みで実体にする)
    result<model_data> import_gltf( const std::filesystem::path& path, const model_import_options& options )
    {
        fastgltf::Parser parser( supported_extensions );
        std::vector<std::vector<std::string>> target_names;
        parser.setExtrasParseCallback( &read_extras );
        parser.setUserPointer( &target_names );
        auto loaded = load_asset( parser, path,
                                  fastgltf::Options::LoadExternalBuffers | fastgltf::Options::GenerateMeshIndices | fastgltf::Options::DecomposeNodeMatrices );
        if( !loaded )
        {
            return loaded.error();
        }
        fastgltf::Asset& document = loaded.value();

        model_data model;
        mesh_data& mesh = model.mesh;
        gltf::mesh_reader reader( document, mesh );
        reader.scale = options.scale;
        reader.target_names = std::move( target_names );

        std::vector<i32> node_to_joint;
        import_skin( path, options.scale, reader, model, node_to_joint );
        add_material_slots( reader, model.material_names );
        const u32 skipped_unskinned = import_meshes( reader, model.skeleton.has_value() );
        // アニメーション(スケルトンのジョイントと、ブレンドシェイプの重み。ノードのブレンドシェイプはメッシュを足した後に決まる)
        u32 skipped_channels = 0;
        model.animations = gltf::import_animations( document, node_to_joint, reader.node_morphs, options.scale, std::max( options.animation_rate, 1.0f ),
                                                    skipped_channels );
        report_skipped( path, reader, skipped_unskinned, skipped_channels, scene_lights( document ) );
        return model;
    }

    result<model_materials> read_gltf_materials( const std::filesystem::path& path )
    {
        fastgltf::Parser parser( supported_extensions );
        auto loaded = load_asset( parser, path, fastgltf::Options::LoadExternalBuffers );   // bufferView の画像(.glb の中は常に読む)
        if( !loaded )
        {
            return loaded.error();
        }
        const fastgltf::Asset& document = loaded.value();
        model_materials out;
        for( const fastgltf::Material& material : document.materials )
        {
            out.materials.push_back( read_material( document, material, out.textures ) );
        }
        for( const fastgltf::Image& gltf_image : document.images )
        {
            model_materials::image& entry = out.images.emplace_back();
            entry.name = std::string( gltf_image.name );
            if( const auto* uri = std::get_if<fastgltf::sources::URI>( &gltf_image.data ) )
            {
                if( uri->uri->isLocalPath() )
                {
                    entry.uri = path_to_generic_utf8( uri->uri->fspath() );
                    entry.file = path.parent_path() / uri->uri->fspath();
                }
                continue;
            }
            entry.bytes = image_bytes( document, gltf_image, path.parent_path() );
        }
        return out;
    }

    result<std::vector<std::filesystem::path>> gltf_dependencies( const std::filesystem::path& path )
    {
        fastgltf::Parser parser( supported_extensions );
        auto loaded = load_asset( parser, path, fastgltf::Options::None );
        if( !loaded )
        {
            return loaded.error();
        }

        std::vector<std::filesystem::path> files;
        const auto add = [ & ]( const fastgltf::DataSource& data ) {
            if( const auto* uri = std::get_if<fastgltf::sources::URI>( &data ) )
            {
                if( uri->uri->isLocalPath() )
                {
                    files.push_back( path.parent_path() / uri->uri->fspath() );
                }
            }
        };
        for( const fastgltf::Buffer& buffer : loaded.value().buffers )
        {
            add( buffer.data );
        }
        return files;
    }
}
