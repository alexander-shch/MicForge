#pragma once

#include <juce_core/juce_core.h>

namespace turdpolish::updates
{
struct ReleaseCheckResult
{
    juce::String tag;
    int status = 0;
};

// Blocking network request. Call only from a worker thread.
inline ReleaseCheckResult fetchLatestRelease()
{
    ReleaseCheckResult result;
    try
    {
        const juce::URL endpoint ("https://api.github.com/repos/alexander-shch/TurdPolish/releases/latest");
        auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
            .withConnectionTimeoutMs (8000)
            .withNumRedirectsToFollow (3)
            .withExtraHeaders ("Accept: application/vnd.github+json\r\nUser-Agent: TurdPolish\r\n")
            .withStatusCode (&result.status);
        auto stream = endpoint.createInputStream (options);
        if (stream != nullptr && result.status == 200)
        {
            juce::MemoryOutputStream body;
            constexpr juce::int64 limit = 1024 * 1024;
            if (body.writeFromInputStream (*stream, limit + 1) <= limit)
                result.tag = juce::JSON::parse (body.toString()).getProperty ("tag_name", {}).toString();
        }
    }
    catch (...) { result.tag.clear(); }
    return result;
}
}
