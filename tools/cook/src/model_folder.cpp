// モデルの取り込みとモデルのフォルダ(ne/cook/model_folder.h)

#include "ne/asset/extensions.h"
#include "ne/cook/model_folder.h"

#include "model_importer.h"

#include "ne/asset/gltf_references.h"
#include "ne/asset/material_file.h"
#include "ne/asset/meta_file.h"
#include "ne/asset/source_types.h"
#include "ne/asset/texture_format.h"
#include "ne/core/file.h"
#include "ne/core/log.h"
#include "ne/core/utf8.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <optional>
#include <set>
#include <system_error>

namespace ne::cook
{
    namespace mf = asset::material_format;
    using texture_usage = asset::texture_format::usage;

    namespace
    {
        constexpr std::string_view textures_folder = "Textures";
        constexpr std::string_view materials_folder = "Materials";
        constexpr std::string_view material_key_prefix = "material.";

        bool file_exists( const std::filesystem::path& path )
        {
            std::error_code ec;
            return std::filesystem::exists( path, ec );
        }

        // ファイルの名前に使えない文字を _ に(後ろの空白と . は除く。空なら fallback)
        std::string file_name_part( std::string_view name, std::string_view fallback )
        {
            std::string out;
            for( const char c : name )
            {
                const bool invalid = static_cast<unsigned char>( c ) < 0x20 || std::string_view( "<>:\"/\\|?*" ).find( c ) != std::string_view::npos;
                out.push_back( invalid ? '_' : c );
            }
            while( !out.empty() && ( out.back() == ' ' || out.back() == '.' ) )
            {
                out.pop_back();
            }
            return out.empty() ? std::string( fallback ) : out;
        }

        // 大文字と小文字を区別しない名前(Windows で同じファイルになる名前を重ねない)
        std::string folded( std::string_view name )
        {
            std::string out( name );
            std::ranges::transform( out, out.begin(), []( char c ) { return static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) ); } );
            return out;
        }

        // 元ファイルの置き場からの名前('/' 区切り。置き場の外なら空)
        std::string source_of( const std::filesystem::path& root, const std::filesystem::path& file )
        {
            const std::filesystem::path relative = file.lexically_normal().lexically_relative( root.lexically_normal() );
            const std::string name = path_to_generic_utf8( relative );
            if( relative.empty() || name == "." || name.starts_with( "../" ) || name == ".." || relative.is_absolute() )
            {
                return {};
            }
            return name;
        }

        // 埋め込みの画像の拡張子(PNG・JPEG だけ。ほかは空)
        std::string_view image_extension( std::span<const std::byte> bytes )
        {
            const auto at = [ & ]( std::size_t i ) { return i < bytes.size() ? static_cast<unsigned char>( bytes[ i ] ) : 0u; };
            if( at( 0 ) == 0x89 && at( 1 ) == 'P' && at( 2 ) == 'N' && at( 3 ) == 'G' )
            {
                return ".png";
            }
            if( at( 0 ) == 0xff && at( 1 ) == 0xd8 && at( 2 ) == 0xff )
            {
                return ".jpg";
            }
            return {};
        }

        // 名前 stem + extension を、names(大文字小文字を区別しない)と重ならないようにする(_2、_3 …)
        std::string unique_name( std::string_view stem, std::string_view extension, std::set<std::string>& names )
        {
            for( int i = 1;; ++i )
            {
                std::string name = i == 1 ? std::format( "{}{}", stem, extension ) : std::format( "{}_{}{}", stem, i, extension );
                if( names.insert( folded( name ) ).second )
                {
                    return name;
                }
            }
        }

        // 書いたもの(失敗したら消す)と、変えたことの記録
        class folder_writer
        {
        public:
            folder_writer( const std::filesystem::path& source_root, model_folder_changes& out ) : m_root( source_root ), m_changes( out ) {}

            const std::filesystem::path& root() const noexcept { return m_root; }
            model_folder_changes& changes() noexcept { return m_changes; }

            void warn( std::string message ) { m_changes.warnings.push_back( std::move( message ) ); }

            result<void> write( const std::filesystem::path& file, std::span<const std::byte> bytes )
            {
                std::error_code ec;
                std::filesystem::create_directories( file.parent_path(), ec );
                if( auto written = write_file_atomically( file, bytes ); !written )
                {
                    return written;
                }
                record( file );
                return {};
            }

            result<void> write( const std::filesystem::path& file, std::string_view contents )
            {
                return write( file, std::as_bytes( std::span( contents.data(), contents.size() ) ) );
            }

            result<void> copy( const std::filesystem::path& from, const std::filesystem::path& to )
            {
                auto bytes = read_binary_file( from );
                if( !bytes )
                {
                    return bytes.error();
                }
                m_changes.used.push_back( from );
                return write( to, bytes.value() );
            }

            // 新しいメタファイル(新しい GUID。種類は拡張子から)
            result<guid> write_meta( const std::filesystem::path& file, std::span<const std::pair<std::string_view, std::string>> settings = {} )
            {
                const std::optional<std::string_view> type = asset::source_type_of( file );
                if( !type )
                {
                    return make_error( std::format( "変換できない種類です: {}", path_to_generic_utf8( file ) ) );
                }
                asset::meta_file meta;
                meta.set_id( guid::generate() );
                meta.set_type( std::string( *type ) );
                for( const auto& [ key, value ] : settings )
                {
                    meta.set( key, value );
                }
                if( auto written = write_file_atomically( asset::meta_path_for( file ), meta.serialize() ); !written )
                {
                    return written.error();
                }
                m_written.push_back( asset::meta_path_for( file ) );
                m_changes.entries.push_back( { .id = meta.id(), .type = meta.type(), .source = source_of( m_root, file ) } );
                return meta.id();
            }

            void rollback()
            {
                for( const std::filesystem::path& file : m_written )
                {
                    std::error_code ignored;
                    std::filesystem::remove( file, ignored );
                }
                m_written.clear();
            }

        private:
            void record( const std::filesystem::path& file )
            {
                m_written.push_back( file );
                m_changes.files.push_back( source_of( m_root, file ) );
            }

            std::filesystem::path m_root;
            model_folder_changes& m_changes;
            std::vector<std::filesystem::path> m_written;
        };

        // フィールドごとの画像の番号と用途(ORM は metallic-roughness の画像だけを使う)
        struct slot_image
        {
            i32 image = -1;
            texture_usage usage = texture_usage::base_color;
        };

        // 使えなかったものは warnings に足す(1 文ずつ。model_materials::material::warnings と同じ書き方)
        std::array<slot_image, 5> slot_images( const model_materials& source, const model_materials::material& material, std::vector<std::string>& warnings )
        {
            const i32 refs[] = { material.textures.base_color, material.textures.normal, material.textures.orm, material.textures.emissive,
                                 material.textures.model };
            std::array<slot_image, 5> out;
            for( std::size_t slot = 0; slot < out.size(); ++slot )
            {
                const i32 index = refs[ slot ];
                if( index < 0 || static_cast<std::size_t>( index ) >= source.textures.size() )
                {
                    continue;
                }
                const model_materials::texture_ref& ref = source.textures[ static_cast<std::size_t>( index ) ];
                out[ slot ].usage = ref.usage;
                out[ slot ].image = ref.image;
                if( ref.usage == texture_usage::orm && ref.occlusion_image >= 0 && ref.occlusion_image != ref.image )
                {
                    warnings.emplace_back( ref.image >= 0 ? "AO は別の画像です(AO は使いません)" : "AO の画像だけです(ORM のテクスチャは無しにします)" );
                }
            }
            return out;
        }

        // テクスチャのアセットを用意する(画像ごと。作れなければ無効な GUID)
        class texture_maker
        {
        public:
            texture_maker( folder_writer& writer, const model_materials& source, const std::filesystem::path& model_file )
                : m_writer( writer ), m_source( source ), m_model( model_file ), m_ids( source.images.size() ), m_done( source.images.size(), false ),
                  m_usage( source.images.size() ), m_conflicts( source.images.size() )
            {
            }

            // 最初に使ったときの用途を覚える(違えば、テクスチャを用意するときに警告)
            void use( i32 image_index, texture_usage usage, std::string_view material )
            {
                if( image_index < 0 || static_cast<std::size_t>( image_index ) >= m_usage.size() )
                {
                    return;
                }
                auto& known = m_usage[ static_cast<std::size_t>( image_index ) ];
                if( !known )
                {
                    known = usage;
                }
                else if( *known != usage )
                {
                    m_conflicts[ static_cast<std::size_t>( image_index ) ].push_back( std::format( "{}: 画像 {} を {} と {} の両方に使っています({} にします。マテリアル {})", model_name(),
                                                image_name( static_cast<std::size_t>( image_index ) ), asset::texture_format::usage_name( *known ),
                                                asset::texture_format::usage_name( usage ), asset::texture_format::usage_name( *known ), material ) );
                }
            }

            result<guid> id_of( i32 image_index )
            {
                if( image_index < 0 || static_cast<std::size_t>( image_index ) >= m_ids.size() )
                {
                    return guid{};
                }
                const auto i = static_cast<std::size_t>( image_index );
                if( !m_done[ i ] )
                {
                    auto made = make( i );
                    if( !made )
                    {
                        return made.error();
                    }
                    m_ids[ i ] = made.value();
                    m_done[ i ] = true;
                }
                return m_ids[ i ];
            }

        private:
            std::string model_name() const { return path_to_generic_utf8( m_model.filename() ); }

            std::string image_name( std::size_t i ) const
            {
                const model_materials::image& material_image = m_source.images[ i ];
                if( !material_image.uri.empty() )
                {
                    return material_image.uri;
                }
                return material_image.name.empty() ? std::format( "#{}", i ) : material_image.name;
            }

            result<guid> make( std::size_t i )
            {
                for( std::string& conflict : m_conflicts[ i ] )
                {
                    m_writer.warn( std::move( conflict ) );
                }
                const model_materials::image& material_image = m_source.images[ i ];
                const texture_usage usage = m_usage[ i ].value_or( texture_usage::base_color );
                std::filesystem::path file;
                if( material_image.file && file_exists( *material_image.file ) && !source_of( m_writer.root(), *material_image.file ).empty() )
                {
                    file = material_image.file->lexically_normal();   // 置き場の中の画像はそのまま使う
                    if( !asset::source_type_of( file ) || *asset::source_type_of( file ) != "texture" )
                    {
                        m_writer.warn( std::format( "{}: 画像 {} はテクスチャにできない形式です", model_name(), image_name( i ) ) );
                        return guid{};
                    }
                }
                else
                {
                    auto placed = place( i );
                    if( !placed )
                    {
                        return placed.error();
                    }
                    if( placed.value().empty() )
                    {
                        return guid{};
                    }
                    file = std::move( placed ).value();
                }
                if( file_exists( asset::meta_path_for( file ) ) )
                {
                    auto meta = asset::meta_file::load( asset::meta_path_for( file ) );
                    if( !meta )
                    {
                        return meta.error();
                    }
                    const std::string_view known = meta->get( "usage", asset::texture_format::usage_name( texture_usage::base_color ) );
                    if( known != asset::texture_format::usage_name( usage ) )
                    {
                        m_writer.warn( std::format( "{}: テクスチャ {} の用途は {} です(マテリアルでは {})", model_name(),
                                                    source_of( m_writer.root(), file ), known, asset::texture_format::usage_name( usage ) ) );
                    }
                    return meta->id();
                }
                const std::pair<std::string_view, std::string> settings[] = { { "usage", std::string( asset::texture_format::usage_name( usage ) ) } };
                return m_writer.write_meta( file, settings );
            }

            // 外の画像と埋め込みを Textures/ に置く(同じ名前があれば使う)。置けなければ空のパス
            result<std::filesystem::path> place( std::size_t i )
            {
                const model_materials::image& material_image = m_source.images[ i ];
                std::vector<std::byte> bytes = material_image.bytes;
                std::string stem = material_image.name;
                if( material_image.file )
                {
                    auto read = file_exists( *material_image.file ) ? read_binary_file( *material_image.file ) : result<std::vector<std::byte>>( make_error( "" ) );
                    if( !read )
                    {
                        m_writer.warn( std::format( "{}: 画像が見つかりません: {}", model_name(), image_name( i ) ) );
                        return std::filesystem::path();
                    }
                    bytes = std::move( read ).value();
                    stem = path_to_utf8( material_image.file->stem() );
                    m_writer.changes().used.push_back( *material_image.file );
                }
                else if( bytes.empty() )
                {
                    m_writer.warn( std::format( "{}: 画像 {} を読めません", model_name(), image_name( i ) ) );
                    return std::filesystem::path();
                }
                const std::string_view extension = image_extension( bytes );
                if( extension.empty() )
                {
                    m_writer.warn( std::format( "{}: 画像 {} は PNG・JPEG ではありません(テクスチャは無しにします)", model_name(), image_name( i ) ) );
                    return std::filesystem::path();
                }
                const std::string fallback = std::format( "{}_{}", path_to_utf8( m_model.stem() ), i );
                const std::string name = unique_name( file_name_part( stem, fallback ), extension, m_names );
                const std::filesystem::path file = m_model.parent_path() / textures_folder / utf8_to_path( name );
                if( !file_exists( file ) )
                {
                    if( auto written = m_writer.write( file, bytes ); !written )
                    {
                        return written.error();
                    }
                }
                return file;
            }

            folder_writer& m_writer;
            const model_materials& m_source;
            std::filesystem::path m_model;
            std::vector<guid> m_ids;
            std::vector<bool> m_done;
            std::vector<std::optional<texture_usage>> m_usage;
            std::vector<std::vector<std::string>> m_conflicts;   // 用途の違う使い方(画像ごと)
            std::set<std::string> m_names;   // Textures/ に置いた名前
        };

        result<void> update_folder( folder_writer& writer, const std::filesystem::path& model_file )
        {
            const std::string model_name = path_to_generic_utf8( model_file.filename() );
            const std::filesystem::path meta_path = asset::meta_path_for( model_file );
            if( !file_exists( meta_path ) )
            {
                if( auto created = writer.write_meta( model_file ); !created )
                {
                    return created.error();
                }
            }
            auto meta = asset::meta_file::load( meta_path );
            if( !meta )
            {
                return meta.error();
            }
            auto source = read_model_materials( model_file );
            if( !source )
            {
                return source.error();
            }
            const model_materials& materials = source.value();

            std::vector<std::string> names;
            for( const model_materials::material& material : materials.materials )
            {
                names.push_back( material.name );
            }
            const std::vector<std::string> keys = material_keys( names );   // 知らせるときのマテリアルの名前にも使う(無名でも分かる)

            // 画像の用途は、マテリアルの並びで最初に使ったもの
            texture_maker textures( writer, materials, model_file );
            std::vector<std::array<slot_image, 5>> material_slot_images;
            std::vector<std::vector<std::string>> material_warnings;   // マテリアルごと(.nmat を書くマテリアルのものだけ知らせる)
            for( std::size_t m = 0; m < materials.materials.size(); ++m )
            {
                material_warnings.push_back( materials.materials[ m ].warnings );
                material_slot_images.push_back( slot_images( materials, materials.materials[ m ], material_warnings.back() ) );
                for( const slot_image& s : material_slot_images.back() )
                {
                    textures.use( s.image, s.usage, keys[ m ] );
                }
            }

            std::vector<guid> mapped;   // 決まっている .nmat(別のマテリアルが同じファイルを使わないように)
            for( const std::string& k : keys )
            {
                if( const auto id = guid::parse( meta->get( std::format( "{}{}", material_key_prefix, k ) ) ) )
                {
                    mapped.push_back( *id );
                }
            }
            std::set<std::string> file_names;   // Materials/ に置いた名前
            bool changed = false;
            for( std::size_t m = 0; m < keys.size(); ++m )
            {
                const std::string key = std::format( "{}{}", material_key_prefix, keys[ m ] );
                if( guid::parse( meta->get( key ) ) )
                {
                    continue;   // 決まっている(.nmat は人が直しているかもしれない)
                }
                // 同じ名前の .nmat があれば使う(ほかのマテリアルが使っていなければ)
                std::filesystem::path file;
                guid id;
                for( ;; )
                {
                    const std::string file_name = unique_name( file_name_part( keys[ m ], "material" ), asset::extensions::material, file_names );
                    file = model_file.parent_path() / materials_folder / utf8_to_path( file_name );
                    if( !file_exists( file ) || !file_exists( asset::meta_path_for( file ) ) )
                    {
                        break;
                    }
                    auto known = asset::meta_file::load( asset::meta_path_for( file ) );
                    if( !known )
                    {
                        return known.error();
                    }
                    if( std::ranges::find( mapped, known->id() ) == mapped.end() )
                    {
                        id = known->id();
                        break;
                    }
                }
                if( !id )
                {
                    if( !file_exists( file ) )
                    {
                        mf::material values = materials.materials[ m ].values;
                        guid* const members[] = { &values.base_color_texture, &values.normal_texture, &values.orm_texture, &values.emissive_texture,
                                                  &values.model_texture };
                        for( std::size_t slot = 0; slot < material_slot_images[ m ].size(); ++slot )
                        {
                            auto texture = textures.id_of( material_slot_images[ m ][ slot ].image );
                            if( !texture )
                            {
                                return texture.error();
                            }
                            *members[ slot ] = texture.value();
                        }
                        if( auto written = writer.write( file, asset::serialize_material( values ) ); !written )
                        {
                            return written;
                        }
                        for( const std::string& warning : material_warnings[ m ] )
                        {
                            writer.warn( std::format( "{}: マテリアル {}: {}", model_name, keys[ m ], warning ) );
                        }
                    }
                    auto created = writer.write_meta( file );
                    if( !created )
                    {
                        return created.error();
                    }
                    id = created.value();
                }
                mapped.push_back( id );
                meta->set( key, id.to_string() );
                changed = true;
            }
            if( changed )
            {
                if( auto written = write_file_atomically( meta_path, meta->serialize() ); !written )
                {
                    return written;
                }
            }
            return {};
        }

        // 行き先の名前(あれば "<名前> (2)" …)
        std::string free_folder_name( const std::filesystem::path& parent, std::string_view stem )
        {
            for( int i = 1;; ++i )
            {
                std::string name = i == 1 ? std::string( stem ) : std::format( "{} ({})", stem, i );
                if( !file_exists( parent / utf8_to_path( name ) ) )
                {
                    return name;
                }
            }
        }

        // .gltf をコピーする: .bin はそのままの場所へ、画像は Textures/ へ(URI を書き換える)
        result<void> copy_gltf( folder_writer& writer, const std::filesystem::path& from, const std::filesystem::path& to )
        {
            auto json = read_text_file( from );
            if( !json )
            {
                return json.error();
            }
            writer.changes().used.push_back( from );
            for( const std::string& buffer : asset::gltf_buffers( json.value() ) )
            {
                if( !asset::is_inside_relative( buffer ) )
                {
                    return make_error( std::format( "{}: .gltf のフォルダの外を指しています: {}", path_to_generic_utf8( from.filename() ), buffer ) );
                }
                const std::filesystem::path file = from.parent_path() / utf8_to_path( buffer );
                if( !file_exists( file ) )
                {
                    return make_error( std::format( "{}: ファイルがありません: {}", path_to_generic_utf8( from.filename() ), buffer ) );
                }
                if( auto copied = writer.copy( file, to.parent_path() / utf8_to_path( buffer ) ); !copied )
                {
                    return copied;
                }
            }
            auto source = read_model_materials( from );
            if( !source )
            {
                return source.error();
            }
            std::set<std::string> names;
            std::vector<std::string> uris( source->images.size() );
            for( std::size_t i = 0; i < source->images.size(); ++i )
            {
                const model_materials::image& material_image = source->images[ i ];
                std::vector<std::byte> bytes = material_image.bytes;
                std::string stem = material_image.name;
                if( material_image.file )
                {
                    if( !file_exists( *material_image.file ) )
                    {
                        writer.warn( std::format( "{}: 画像が見つかりません: {}", path_to_generic_utf8( from.filename() ), material_image.uri ) );
                        continue;
                    }
                    auto read = read_binary_file( *material_image.file );
                    if( !read )
                    {
                        return read.error();
                    }
                    writer.changes().used.push_back( *material_image.file );
                    bytes = std::move( read ).value();
                    stem = path_to_utf8( material_image.file->stem() );
                }
                std::string extension = material_image.file ? asset::lower_extension( *material_image.file ) : std::string( image_extension( bytes ) );
                if( bytes.empty() || extension.empty() )
                {
                    continue;   // 読めない画像は update_model_folder() が警告する
                }
                if( extension == ".jpeg" )
                {
                    extension = ".jpg";
                }
                const std::string fallback = std::format( "{}_{}", path_to_utf8( from.stem() ), i );
                const std::string name = unique_name( file_name_part( stem, fallback ), extension, names );
                if( auto written = writer.write( to.parent_path() / textures_folder / utf8_to_path( name ), bytes ); !written )
                {
                    return written;
                }
                uris[ i ] = std::format( "{}/{}", textures_folder, name );
            }
            const std::optional<std::string> rewritten = asset::set_gltf_image_uris( json.value(), uris );
            if( !rewritten )
            {
                return make_error( std::format( "glTF を解析できません: {}", path_to_generic_utf8( from ) ) );
            }
            return writer.write( to, *rewritten );
        }

        // FBX の外の画像を Textures/ にコピーする(FBX は変えない。読むときに隣の Textures/ も探す)
        result<void> copy_fbx_images( folder_writer& writer, const std::filesystem::path& from, const std::filesystem::path& to )
        {
            auto source = read_model_materials( from );
            if( !source )
            {
                return source.error();
            }
            std::set<std::string> names;
            for( const model_materials::image& material_image : source->images )
            {
                if( !material_image.file || !file_exists( *material_image.file ) )
                {
                    continue;
                }
                const std::string name = path_to_utf8( material_image.file->filename() );
                if( !names.insert( folded( name ) ).second )
                {
                    continue;   // 同じ名前の別の画像は、読むときにどちらか分からない(最初のもの)
                }
                if( auto copied = writer.copy( *material_image.file, to.parent_path() / textures_folder / utf8_to_path( name ) ); !copied )
                {
                    return copied;
                }
            }
            return {};
        }
    }

    std::vector<std::string> material_keys( std::span<const std::string> names )
    {
        std::vector<std::string> keys;
        std::set<std::string> seen;
        for( std::size_t i = 0; i < names.size(); ++i )
        {
            std::string base;
            for( const char c : names[ i ] )
            {
                base.push_back( c == '=' || c == '#' || static_cast<unsigned char>( c ) < 0x20 ? '_' : c );
            }
            const std::size_t first = base.find_first_not_of( ' ' );
            base = first == std::string::npos ? std::string() : base.substr( first, base.find_last_not_of( ' ' ) - first + 1 );
            if( base.empty() )
            {
                base = std::format( "material_{}", i );
            }
            std::string key = base;
            for( int n = 2; !seen.insert( key ).second; ++n )
            {
                key = std::format( "{}_{}", base, n );
            }
            keys.push_back( std::move( key ) );
        }
        return keys;
    }

    result<model_folder_changes> update_model_folder( const std::filesystem::path& source_root, std::string_view model )
    {
        model_folder_changes changes{ .model = std::string( model ) };
        folder_writer writer( source_root, changes );
        const std::filesystem::path file = ( source_root / utf8_to_path( model ) ).lexically_normal();
        if( !file_exists( file ) )
        {
            return make_error( std::format( "モデルがありません: {}", model ) );
        }
        if( auto updated = update_folder( writer, file ); !updated )
        {
            writer.rollback();
            return updated.error();
        }
        return changes;
    }

    result<model_folder_changes> import_model( const std::filesystem::path& source_root, std::string_view folder, const std::filesystem::path& file )
    {
        const std::string extension = asset::lower_extension( file );
        if( extension != ".gltf" && extension != ".glb" && extension != ".fbx" )
        {
            return make_error( std::format( "モデル(.gltf・.glb・.fbx)ではありません: {}", path_to_generic_utf8( file.filename() ) ) );
        }
        std::error_code ec;
        if( source_root.empty() || !std::filesystem::is_regular_file( file, ec ) )
        {
            return make_error( std::format( "モデルがありません: {}", path_to_generic_utf8( file ) ) );
        }
        const std::filesystem::path parent = folder.empty() ? source_root : source_root / utf8_to_path( folder );
        const std::filesystem::path dir = parent / utf8_to_path( free_folder_name( parent, file_name_part( path_to_utf8( file.stem() ), "model" ) ) );
        const std::filesystem::path model_file = dir / file.filename();

        model_folder_changes changes{ .model = source_of( source_root, model_file ) };
        folder_writer writer( source_root, changes );
        std::filesystem::create_directories( dir, ec );
        const result<void> copied = [ & ]() -> result<void> {
            if( extension == ".gltf" )
            {
                return copy_gltf( writer, file, model_file );
            }
            if( auto copied_model = writer.copy( file, model_file ); !copied_model )
            {
                return copied_model;
            }
            return extension == ".fbx" ? copy_fbx_images( writer, file, model_file ) : result<void>();
        }();
        // モデルを先頭に(.gltf は .bin と画像の後に書く)
        if( const auto it = std::ranges::find( changes.files, changes.model ); it != changes.files.end() )
        {
            std::rotate( changes.files.begin(), it, it + 1 );
        }
        result<void> done = copied ? update_folder( writer, model_file ) : copied;
        // マテリアルが使わない画像(AO だけの画像など)も、コピーしたならテクスチャのアセットにする(用途は既定)
        for( std::size_t i = 0; done && i < changes.files.size(); ++i )
        {
            const std::filesystem::path placed = source_root / utf8_to_path( changes.files[ i ] );
            if( asset::source_type_of( placed ) == "texture" && !file_exists( asset::meta_path_for( placed ) ) )
            {
                if( auto created = writer.write_meta( placed ); !created )
                {
                    done = created.error();
                }
            }
        }
        if( !done )
        {
            writer.rollback();
            std::filesystem::remove_all( dir, ec );
            return done.error();
        }
        return changes;
    }
}
