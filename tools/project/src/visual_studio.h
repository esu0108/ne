#pragma once

// Visual Studio を探す(ne_project の中だけで使う。Windows だけ)。build.cpp(vcvars64.bat)と ide.cpp(devenv.exe)が使う

#include "ne/core/result.h"
#include "ne/project/messages.h"

#include <string>
#include <string_view>

namespace ne::project
{
    // vswhere で、C++ のツールのある最新の Visual Studio の property(installationPath・productPath など)を返す(UTF-8)
    result<std::string> visual_studio_property( std::string_view property, const messages& texts );
}
