// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include <CyInsightLib/Macros.hpp>
CYI_COUNTER_DEFINE(Count, "count", "items");
CYI_VALUE_DEFINE(Value, "value", "bytes", UInt64);
CYI_TYPE_DEFINE(Type, "org.test", 1, "application/json", "{}");
extern int missing_symbol();
extern cyi::GpuQueue missing_queue;
int main() {
    int effects = 0;
    const char *cyi_site = "no shadow";
    (void)cyi_site;
    CYI_FUNCTION();
    CYI_SCOPE(missing_symbol());
    CYI_COUNTER_ADD(Count, ++effects);
    CYI_COUNTER_SET(Count, missing_symbol());
    CYI_VALUE_SET(Value, ++effects);
    CYI_FRAME_BEGIN(++effects);
    CYI_FRAME_END();
    CYI_EVENT(missing_symbol());
    CYI_THREAD_NAME(missing_symbol());
    CYI_GPU_ZONE("gpu", missing_queue, ++effects, 0, 1);
    CYI_LOG(Warning, missing_symbol(), missing_symbol());
    CYI_EVENT_DATA("custom", Type, cyi::Bytes{nullptr, ++effects});
    CYI_LOG_DATA(Error, "category", missing_symbol(), Type, cyi::Bytes{nullptr, ++effects});
    // Runtime sites, explicit scopes and tracks compile to no-ops without a runtime link.
    static_assert(!cyi::Enabled, "instrumentation must be compiled out");
    static_assert(std::is_empty<cyi::ScopeToken>::value, "an empty token in OFF builds");
    cyi::SiteDesc desc;
    desc.name = "dynamic";
    const cyi::Site *site = cyi::MakeSite("dynamic", "script.luau", 1, "Luau");
    if (site || cyi::MakeSite(desc))
        return 100;
    cyi::SetDynamicSiteLimit(0);
    const auto token = cyi::ScopeBegin(site);
    cyi::ScopeEnd(token);
    cyi::Track *track = cyi::TrackCreate("coroutine");
    if (track || cyi::TrackEnter(track))
        return 101;
    cyi::TrackLeave(track);
    cyi::TrackDestroy(track);
    return effects;
}
