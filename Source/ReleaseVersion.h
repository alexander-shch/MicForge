#pragma once

#include <array>
#include <optional>
#include <string_view>

namespace turdpolish::updates
{
using ReleaseVersion = std::array<int, 3>;

// Published releases use vMAJOR.MINOR.PATCH. Reject malformed or prerelease tags.
inline std::optional<ReleaseVersion> parseReleaseVersion (std::string_view text)
{
    if (! text.empty() && text.front() == 'v') text.remove_prefix (1);
    ReleaseVersion version {};
    for (size_t part = 0; part < version.size(); ++part)
    {
        const auto end = text.find ('.');
        const auto number = text.substr (0, end);
        if (number.empty() || number.size() > 9 || (number.size() > 1 && number.front() == '0')) return {};
        for (const char digit : number)
        {
            if (digit < '0' || digit > '9') return {};
            version[part] = version[part] * 10 + digit - '0';
        }
        if (part == version.size() - 1) return end == std::string_view::npos ? std::optional<ReleaseVersion> (version) : std::nullopt;
        if (end == std::string_view::npos) return {};
        text.remove_prefix (end + 1);
    }
    return {};
}
}
