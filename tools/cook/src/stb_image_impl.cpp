// stb_image と tinyexr の実装(このファイルだけで定義する)。
// tinyexr の zlib は stb のもの(展開は stb_image、圧縮は stb_image_write の stbi_zlib_compress。EXR は書かないがリンクに要る)
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_ONLY_HDR
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#define TINYEXR_IMPLEMENTATION
#define TINYEXR_USE_MINIZ 0
#define TINYEXR_USE_STB_ZLIB 1
#if defined( _MSC_VER )
#pragma warning( push, 0 )
#endif
#include <stb_image.h>
#include <stb_image_write.h>
#include <tinyexr.h>
#if defined( _MSC_VER )
#pragma warning( pop )
#endif
