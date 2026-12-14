// 環境: HDR のパノラマ(.hdr / .exr)→ .nibl(GGX でプリフィルタした BC6H のキューブマップと、照度の SH)
//
// ベイクは cook_options::environment(GPU)。メタファイルの設定:
//   face_size     キューブマップの面の一辺(2 の累乗。既定 256)
//   sample_count  プリフィルタの 1 画素の見本の数(既定 256)
//   bc6h_quality  BC6H の 2 つの区画のモードも試す(既定 true)

#include "asset_cookers.h"
#include "panorama_reader.h"

#include "ne/asset/chunk_file.h"
#include "ne/asset/environment_format.h"
#include "ne/asset/extensions.h"
#include "ne/asset/source_types.h"
#include "ne/cook/environment_baker.h"
#include "ne/core/log.h"

#include <algorithm>
#include <array>
#include <format>
#include <optional>
#include <utility>

namespace ne::cook::detail
{
    namespace
    {
        namespace ef = asset::environment_format;

        constexpr std::pair<std::string_view, std::string_view> environment_defaults[] = {
            { "face_size", "256" },
            { "sample_count", "256" },
            { "bc6h_quality", "true" },
        };

        // 範囲は environment_baker が確認する(ここでは u32 にできる範囲にするだけ)
        u32 count_of( const asset::meta_file& meta, std::string_view key, float fallback )
        {
            return static_cast<u32>( std::clamp( meta.get_float( key, fallback ), 0.0f, 1.0e6f ) );
        }

        environment_bake_settings settings_of( const asset::meta_file& meta )
        {
            return { .face_size = count_of( meta, "face_size", 256.0f ),
                     .sample_count = count_of( meta, "sample_count", 256.0f ),
                     .high_quality = meta.get_bool( "bc6h_quality", true ) };
        }
    }

    result<cooked_asset> cook_environment( const std::filesystem::path& source, const cook_options& options )
    {
        // ベイクのシェーダーが変われば作り直す(ツールのバージョン。ベイクが無ければ確認せず、前の結果を使う)
        const std::optional<u64> baker_version =
            options.environment != nullptr ? std::optional<u64>( options.environment->version() ) : std::nullopt;
        return cook_single_file(
            source, options, asset::extensions::environment, ef::version, environment_defaults, [ & ]( const asset_job& cook_job, std::span<const std::byte> bytes ) -> result<built_file> {
                if( !options.environment )
                {
                    return make_error( "環境の変換には GPU のベイク(cook_options::environment)が要ります" );
                }
                auto panorama = read_panorama( bytes, asset::lower_extension( source ) );
                if( !panorama )
                {
                    return panorama.error();
                }
                const environment_bake_settings settings = settings_of( cook_job.meta );
                auto baked = options.environment->bake( panorama.value(), settings );
                if( !baked )
                {
                    return baked.error();
                }
                const ef::environment_info info{ .format = ef::pixel_format::bc6h, .face_size = baked->face_size, .mip_count = baked->mip_count };
                if( baked->cube.size() != ef::cube_size( info.face_size, info.mip_count ) )
                {
                    return make_error( "ベイクしたキューブマップの大きさが合いません" );
                }
                std::array<ef::sh_coefficient, ef::sh_count> sh = {};
                for( u32 i = 0; i < ef::sh_count; ++i )
                {
                    sh[ i ] = { baked->sh[ i ][ 0 ], baked->sh[ i ][ 1 ], baked->sh[ i ][ 2 ] };
                }
                asset::chunk_file::writer writer;
                writer.add_value( ef::chunk_info, info );
                writer.add( ef::chunk_sh, std::span<const ef::sh_coefficient>( sh ) );
                writer.add( ef::chunk_cube, baked->cube );
                return built_file{ .bytes = writer.finish( ef::magic, ef::version, cook_job.out.id ),
                                   .summary = std::format( "パノラマ {}×{} → キューブマップ {}² BC6H、mip {}、見本 {}", panorama->width, panorama->height,
                                                           info.face_size, info.mip_count, settings.sample_count ) };
            },
            baker_version );
    }
}
