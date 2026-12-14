#include "ne/project/project.h"

#include "ne/core/utf8.h"

#include "installation_values.h"   // この ne_project をビルドした ne の値(CMake が生成する)

namespace ne::project
{
    engine_source default_engine()
    {
        if( !installation_values::git_repository.empty() )
        {
            return engine_git{ .repository = std::string( installation_values::git_repository ), .tag = std::string( installation_values::git_tag ) };
        }
        return engine_folder{ .folder = utf8_to_path( installation_values::engine_folder ) };
    }

    std::string_view engine_version() noexcept
    {
        return installation_values::engine_version;
    }
}
