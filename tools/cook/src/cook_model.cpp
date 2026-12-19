// モデル: glTF・FBX → 1 つのメッシュ(.nmesh。モデルの GUID。ノードのトランスフォームを焼き込み、同じマテリアルは 1 つのサブメッシュ)。
// スケルトン(.nskel)・アニメーション(.nanim)は子アセットとして一緒に作る。マテリアルとテクスチャは取り込みで作った実体(.nmat・画像)で、
// メタファイルの material.<名前> がスロットの既定のマテリアルになる

#include "asset_cookers.h"
#include "animation_builder.h"
#include "model_importer.h"
#include "mesh_builder.h"

#include "ne/asset/extensions.h"
#include "ne/cook/mesh_settings.h"
#include "ne/cook/model_folder.h"

#include "ne/asset/animation_format.h"
#include "ne/asset/mesh_format.h"
#include "ne/asset/skeleton_format.h"
#include "ne/core/file.h"
#include "ne/core/hash.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <optional>
#include <span>
#include <string_view>

namespace ne::cook::detail
{
    namespace
    {
        // 子アセットの GUID を求めるときの値
        constexpr u64 skeleton_salt = 0x736b656c65746f6eull;         // "skeleton"
        constexpr u64 animation_salt_base = 0x616e696d00000000ull;   // "anim" + 番号

        // 進み具合(1 つのモデルの中): 読み込み 30%、スケルトンとアニメーション 10%、メッシュの作成 55%、書き出し 5%
        constexpr float progress_animation = 0.30f;
        constexpr float progress_build = 0.40f;
        constexpr float progress_write = 0.95f;

        constexpr std::pair<std::string_view, std::string_view> mesh_defaults[] = {
            { "scale", "1" },
            { "optimize", "true" },
            { "lod_count", "4" },        // LOD の数(1 なら作らない)
            { "lod_reduction", "0.5" },  // LOD ごとに三角形の数をこの割合にする
        };

        // 変更検出のキー: 変換処理・形式のバージョン、メタファイル、元ファイルと参照先
        result<std::string> mesh_cache_key( const std::filesystem::path& source, const asset::meta_file& meta )
        {
            fnv1a64 key;
            key.update( cook_version ).update( static_cast<u64>( asset::mesh_format::version ) );
            key.update( static_cast<u64>( asset::skeleton_format::version ) ).update( static_cast<u64>( asset::animation_format::version ) );
            key.update( meta.without_editor_keys().serialize() );   // エディタだけが使うキー(editor.〜)は見ない
            auto bytes = read_binary_file( source );
            if( !bytes )
            {
                return bytes.error();
            }
            key.update( bytes.value() );
            auto dependencies = model_dependencies( source );
            if( !dependencies )
            {
                return dependencies.error();
            }
            for( const auto& dependency : dependencies.value() )
            {
                auto dependency_bytes = read_binary_file( dependency );
                if( !dependency_bytes )
                {
                    return dependency_bytes.error();
                }
                key.update( path_to_generic_utf8( dependency.filename() ) ).update( dependency_bytes.value() );
            }
            return to_hex( key.value() );
        }

        // スケルトンを .nskel にする(子アセットの先頭)。メッシュのスキンにスケルトンの GUID を書き、その GUID を返す
        result<guid> cook_skeleton( model_data& model, cooked_asset& out, const cook_options& options )
        {
            cooked_asset skeleton;
            skeleton.id = derived_guid( out.id, skeleton_salt );
            skeleton.type = "skeleton";
            skeleton.output_file = skeleton.id.to_string() + std::string( asset::extensions::skeleton );
            skeleton.source = out.source + "#skeleton";
            const std::vector<std::byte> skeleton_file = build_skeleton_file( *model.skeleton, skeleton.id );
            if( auto r = write_file_atomically( options.output_dir / skeleton.output_file, skeleton_file ); !r )
            {
                return r.error();
            }
            log_info( "変換: {} → {} (ジョイント {}、スキンのジョイント {})", skeleton.source, skeleton.output_file, model.skeleton->joints.size(),
                      model.skeleton->skin_joints.size() );
            model.mesh.skin_info->skeleton = skeleton.id;
            const guid id = skeleton.id;
            out.sub_assets.insert( out.sub_assets.begin(), std::move( skeleton ) );
            return id;
        }

        // アニメーションを .nanim にする(スケルトンのジョイントとブレンドシェイプの重み。スケルトンが無ければ skeleton は無効な GUID)
        result<void> cook_animations( const model_data& model, cooked_asset& out, const cook_options& options, const guid& skeleton )
        {
            std::vector<std::string> names;
            for( std::size_t i = 0; i < model.animations.size(); ++i )
            {
                const animation_data& animation = model.animations[ i ];
                cooked_asset clip;
                clip.id = derived_guid( out.id, animation_salt_base | i );
                clip.type = "animation";
                clip.output_file = clip.id.to_string() + std::string( asset::extensions::animation );
                std::string name = animation.name;
                if( std::find( names.begin(), names.end(), name ) != names.end() )
                {
                    name += std::format( "_{}", i );   // 同じ名前のアニメーション
                }
                names.push_back( name );
                clip.source = out.source + "#animation/" + name;
                const std::vector<std::byte> clip_file = build_animation_file( animation, clip.id, skeleton );
                if( auto r = write_file_atomically( options.output_dir / clip.output_file, clip_file ); !r )
                {
                    return r.error();
                }
                log_info( "変換: {} → {} ({:.2f} 秒、{} フレーム、トラック {}、{} バイト)", clip.source, clip.output_file, animation.duration,
                          animation.frame_count, animation.channels.size(), clip_file.size() );
                out.sub_assets.push_back( std::move( clip ) );
            }
            return {};
        }

        // スケルトン(子アセットの先頭)→ アニメーション(スケルトンの GUID を書く)
        result<void> cook_sub_assets( model_data& model, cooked_asset& out, const cook_options& options )
        {
            report( options, cook_stage::animation, progress_animation );
            guid skeleton;
            if( model.skeleton )
            {
                auto cooked = cook_skeleton( model, out, options );
                if( !cooked )
                {
                    return cooked.error();
                }
                skeleton = cooked.value();
            }
            return cook_animations( model, out, options, skeleton );
        }

        // スロットの名前(マテリアルのキー)と既定のマテリアル(メタファイルの material.<名前>)。
        // 元ファイルのマテリアルのキーが無い・GUID でなければ既定のマテリアルにし、警告する(モデルのフォルダを作り直していない:
        // エディタは変換の前に update_model_folder() で足す)。元ファイルにマテリアルの無いスロットは黙って既定のマテリアル
        void name_material_slots( mesh_data& mesh, std::span<const std::string> source_names, const asset::meta_file& meta, std::string_view source )
        {
            const std::vector<std::string> keys = material_keys( source_names );
            mesh.material_names.clear();
            mesh.material_ids.clear();
            std::string missing;
            for( std::size_t m = 0; m < mesh.material_count(); ++m )
            {
                const i32 index = mesh.material_source( m );
                if( index < 0 || static_cast<std::size_t>( index ) >= keys.size() )
                {
                    mesh.material_names.emplace_back();
                    mesh.material_ids.emplace_back();
                    continue;
                }
                const std::string& key = keys[ static_cast<std::size_t>( index ) ];
                const std::string meta_key = std::format( "material.{}", key );
                const std::optional<guid> id = guid::parse( meta.get( meta_key ) );
                if( !id )
                {
                    missing += std::format( "{}{}", missing.empty() ? "" : "、", meta_key );
                }
                mesh.material_names.push_back( key );
                mesh.material_ids.push_back( id.value_or( guid{} ) );
            }
            if( !missing.empty() )
            {
                log_warning( "{}: メタファイルに {} がありません(既定のマテリアルにします。エディタで変換し直すと Materials/ に .nmat を作ります)", source,
                             missing );
            }
        }

        // メタファイルの設定 → メッシュの作り方(ライトマップの UV は無ければ作らない。メタファイルには書き足さない)
        mesh_build_options build_options_of( const mesh_settings& settings )
        {
            return mesh_build_options{ .optimize = settings.optimize,
                                       .lod_count = settings.lod_count,
                                       .lod_reduction = settings.lod_reduction,
                                       .lightmap_uv = settings.lightmap_uv,
                                       .lightmap_resolution = settings.lightmap_resolution };
        }
    }

    result<cooked_asset> cook_model( const std::filesystem::path& source, const cook_options& options )
    {
        auto cook_job = begin_asset( source, options, asset::extensions::mesh, mesh_defaults );
        if( !cook_job )
        {
            return cook_job.error();
        }
        cook_job->out.type = "mesh";   // モデルは 1 つのメッシュ
        const auto key = mesh_cache_key( source, cook_job->meta );
        if( !key )
        {
            return key.error();
        }
        const std::filesystem::path sub_assets_path = sub_assets_path_of( cook_job.value(), options );
        if( reuse_cooked( cook_job.value(), sub_assets_path, key.value(), options ) )
        {
            return std::move( cook_job->out );
        }

        const auto start = std::chrono::steady_clock::now();
        const auto settings = read_mesh_settings( cook_job->meta );
        if( !settings )
        {
            return make_error( std::format( "{}: {}", cook_job->out.source, settings.error().message ) );
        }
        model_import_options import_options;
        import_options.scale = cook_job->meta.get_float( "scale", 1.0f );
        import_options.animation_rate = cook_job->meta.get_float( "animation_rate", 30.0f );   // 無ければ既定(メタファイルには書き足さない)
        auto model = import_model( source, import_options );
        if( !model )
        {
            return model.error();
        }
        mesh_build_options build_options = build_options_of( settings.value() );
        if( model->mesh.skin_info && build_options.lightmap_uv != lightmap_uv_mode::none )
        {
            log_warning( "{}: スキンのあるメッシュにはライトマップの UV を作りません", cook_job->out.source );
            build_options.lightmap_uv = lightmap_uv_mode::none;
        }
        cooked_asset& out = cook_job->out;
        if( auto r = cook_sub_assets( model.value(), out, options ); !r )
        {
            return r.error();
        }
        report( options, cook_stage::build, progress_build );

        name_material_slots( model->mesh, model->material_names, cook_job->meta, out.source );
        const u32 vertices = model->mesh.vertex_count();
        const std::size_t triangles = model->mesh.indices.size() / 3;
        const std::size_t submeshes = model->mesh.parts.size();
        auto file = build_mesh_file( std::move( model->mesh ), out.id, build_options );
        if( !file )
        {
            return make_error( std::format( "{}: {}", out.source, file.error().message ) );
        }

        report( options, cook_stage::write, progress_write );
        if( auto r = write_file_atomically( sub_assets_path, serialize_sub_assets( out.sub_assets ) ); !r )
        {
            return r.error();
        }
        if( auto r = write_cooked( cook_job.value(), file.value(), key.value() ); !r )
        {
            return r.error();
        }
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>( std::chrono::steady_clock::now() - start ).count();
        log_info( "変換: {} → {} (頂点 {}、三角形 {}、サブメッシュ {}、子アセット {}、{} バイト、{} ms)", out.source, out.output_file, vertices, triangles,
                  submeshes, out.sub_assets.size(), file->size(), elapsed );
        return std::move( out );
    }
}
