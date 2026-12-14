// モデルのファイルを拡張子で読み分ける

#include "model_importer.h"

#include "fbx_importer.h"
#include "gltf_importer.h"
#include "model_import_util.h"

#include "ne/asset/source_types.h"
#include "ne/core/utf8.h"

#include <format>

namespace ne::cook
{
    namespace
    {
        bool is_fbx( const std::filesystem::path& path ) { return asset::lower_extension( path ) == ".fbx"; }
    }

    // 読み込み側は三角形とマテリアルのスロットを足す。ここで形式によらない決まりをそろえる
    result<model_data> import_model( const std::filesystem::path& path, const model_import_options& options )
    {
        auto model = is_fbx( path ) ? import_fbx( path, options ) : import_gltf( path, options );
        if( !model )
        {
            return model;
        }
        mesh_data& mesh = model->mesh;
        if( mesh.parts.empty() )
        {
            return make_error( std::format( "{}: 描画できる三角形がありません", path_to_generic_utf8( path ) ) );
        }
        if( mesh.material_count() == 0 )
        {
            mesh.material_sources.push_back( -1 );   // 既定のマテリアル
        }
        merge_parts_by_material( mesh );   // 1 つのメッシュ: マテリアルごとに 1 つのサブメッシュ、使うスロットだけ
        keep_used_materials( mesh );
        return model;
    }

    result<model_materials> read_model_materials( const std::filesystem::path& path )
    {
        return is_fbx( path ) ? read_fbx_materials( path ) : read_gltf_materials( path );
    }

    result<std::vector<std::filesystem::path>> model_dependencies( const std::filesystem::path& path )
    {
        if( is_fbx( path ) )
        {
            return std::vector<std::filesystem::path>{};   // FBX は 1 つのファイル(画像は取り込みでテクスチャにする)
        }
        return gltf_dependencies( path );
    }
}
