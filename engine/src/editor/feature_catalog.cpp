#include "feature_catalog.h"

#include <algorithm>
#include <array>

namespace ne::editor
{
    namespace
    {
        struct known_type
        {
            std::string_view type;
            std::string_view icon;
            feature_group group;
        };

        using g = feature_group;

        // 組み込みの種類(テキストは editor_texts の "feature.<種類>.title" / ".summary")
        constexpr known_type known_types[] = {
            { "ne.scene_upload", "upload", g::scene },
            { "ne.scene_raytracing", "ray", g::scene },
            { "ne.gbuffer", "cube", g::scene },
            { "ne.background", "image", g::scene },
            { "ne.particles", "flame", g::scene },
            { "ne.forward", "cube", g::lighting },
            { "ne.lighting", "sun", g::lighting },
            { "ne.directional_shadows", "shadow", g::lighting },
            { "ne.local_shadows", "spot", g::lighting },
            { "ne.light_clusters", "grid", g::lighting },
            { "ne.ddgi", "bulb", g::lighting },
            { "ne.lightmaps", "bulb", g::lighting },
            { "ne.irradiance_volume", "bulb", g::lighting },
            { "ne.gtao", "shadow", g::lighting },
            { "ne.reflections", "sparkles", g::lighting },
            { "ne.environment_background", "image", g::lighting },
            { "ne.atmosphere", "sunrise", g::lighting },
            { "ne.taa", "layers", g::camera },
            { "ne.exposure", "aperture", g::camera },
            { "ne.bloom", "sparkles", g::camera },
            { "ne.depth_of_field", "camera", g::camera },
            { "ne.motion_blur", "wind", g::camera },
            { "ne.tonemap", "contrast", g::output },
            { "ne.output", "monitor", g::output },
            { "ne.ui", "font", g::output },
            { "ne.compose", "layers", g::output },
            { "ne.pick", "target", g::tools },
            { "ne.environment_capture", "camera", g::tools },
            { "ne.outline", "pencil", g::tools },
            { "ne.material_preview", "sun", g::tools },
            { "ne.mesh_preview", "cube", g::tools },
            { "ne.debug_draw", "pencil", g::debug },
            { "ne.debug.ambient_occlusion", "bug", g::debug },
            { "ne.debug.motion_vectors", "bug", g::debug },
            { "ne.debug.light_clusters", "bug", g::debug },
            { "ne.debug.circle_of_confusion", "bug", g::debug },
            { "ne.debug.raytrace", "bug", g::debug },
            { "ne.debug.reflections", "bug", g::debug },
            { "ne.debug.ddgi", "bug", g::debug },
        };

        constexpr std::array known_names = [] {
            std::array<std::string_view, std::size( known_types )> names{};
            for( std::size_t i = 0; i < names.size(); ++i )
            {
                names[ i ] = known_types[ i ].type;
            }
            return names;
        }();

        constexpr std::string_view group_style = R"nss(
.fg-scene { background: $group-scene-bg; color: $group-scene; }
.fg-lighting { background: $group-lighting-bg; color: $group-lighting; }
.fg-camera { background: $group-camera-bg; color: $group-camera; }
.fg-output { background: $group-output-bg; color: $group-output; }
.fg-tools { background: $group-tools-bg; color: $group-tools; }
.fg-debug { background: $group-debug-bg; color: $group-debug; }
.fg-other { background: $group-other-bg; color: $group-other; }
.fg-line-scene { border-left-color: $group-scene; }
.fg-line-lighting { border-left-color: $group-lighting; }
.fg-line-camera { border-left-color: $group-camera; }
.fg-line-output { border-left-color: $group-output; }
.fg-line-tools { border-left-color: $group-tools; }
.fg-line-debug { border-left-color: $group-debug; }
.fg-line-other { border-left-color: $group-other; }
)nss";

        constexpr std::array<std::string_view, feature_group_count> group_names = { "scene", "lighting", "camera", "output", "tools", "debug", "other" };
        constexpr std::array<std::string_view, feature_group_count> group_keys = { "feature_group.scene",  "feature_group.lighting", "feature_group.camera",
                                                                                   "feature_group.output", "feature_group.tools",   "feature_group.debug",
                                                                                   "feature_group.other" };
        constexpr std::array<std::string_view, render::render_phase_count> phase_keys = {
            "phase.prepare",     "phase.opaque",       "phase.after_opaque", "phase.lighting", "phase.after_lighting",
            "phase.transparent", "phase.post_process", "phase.output",       "phase.after_output", "phase.compose",
        };
    }

    feature_look describe_feature( std::string_view type, const text_catalog& texts )
    {
        feature_look look{ .type = std::string( type ), .title = std::string( type ) };
        const auto it = std::ranges::find( known_types, type, &known_type::type );
        if( it == std::ranges::end( known_types ) )
        {
            return look;
        }
        const std::string prefix = "feature." + std::string( type );
        look.title = std::string( texts( prefix + ".title" ) );
        look.summary = std::string( texts( prefix + ".summary" ) );
        look.icon = it->icon;
        look.group = it->group;
        look.known = true;
        return look;
    }

    std::string_view group_title( feature_group group, const text_catalog& texts ) noexcept
    {
        return texts( group_keys[ static_cast<std::size_t>( group ) ] );
    }

    std::string_view group_name( feature_group group ) noexcept { return group_names[ static_cast<std::size_t>( group ) ]; }

    std::string_view phase_title( render::render_phase phase, const text_catalog& texts ) noexcept
    {
        return texts( phase_keys[ static_cast<std::size_t>( phase ) ] );
    }

    feature_group phase_group( render::render_phase phase ) noexcept
    {
        using render::render_phase;
        switch( phase )
        {
        case render_phase::prepare:
        case render_phase::opaque:
        case render_phase::transparent: return feature_group::scene;
        case render_phase::after_opaque:
        case render_phase::lighting:
        case render_phase::after_lighting: return feature_group::lighting;
        case render_phase::post_process: return feature_group::camera;
        default: return feature_group::output;
        }
    }

    std::string group_class( feature_group group ) { return "fg-" + std::string( group_name( group ) ); }
    std::string group_line_class( feature_group group ) { return "fg-line-" + std::string( group_name( group ) ); }
    std::string_view feature_group_style() noexcept { return group_style; }
    std::span<const std::string_view> known_feature_types() noexcept { return known_names; }
}
