// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include "ModuleA.hpp"
#include "ModuleB.hpp"
#include <CyInsightLib/Macros.hpp>
#include <iostream>
#if CYINSIGHTLIB_ENABLED
#include <CyInsightLib/CyInsight.hpp>
#endif

static_assert(DEMO_TRACE_ENABLED == CYINSIGHTLIB_ENABLED,
              "Build the common CyInsightLib package with CYINSIGHTLIB_ENABLED=ON to enable tracing.");

int main() {
    bool work_ok = true;
    bool trace_ok = true;
#if CYINSIGHTLIB_ENABLED
    cyi::Session session; // The application owns the only session.
    cyi::Config config;
    config.file = "multi-module.cytrace";
    config.background_thread = false;
    std::string error;
    const bool started = session.Start(config, error);
    if (!started)
        std::cerr << "Tracing unavailable: " << error << '\n';
    trace_ok = started;
#endif
    CYI_THREAD_NAME("Application");
    for (unsigned frame = 0; frame < 4; ++frame) {
        CYI_FRAME_BEGIN(frame);
        {
            CYI_SCOPE("Application/Update");
            // Work always executes, including when tracing is disabled or fails.
            const int result = WorkA(1) + WorkB(10);
            work_ok = work_ok && result == 24;
        }
        CYI_FRAME_END();
#if CYINSIGHTLIB_ENABLED
        if (started) {
            session.Pump(); // Collector control, outside the measured work.
            const auto snapshot = session.Read();
            bool app = false, a = false, b = false;
            for (const auto &scope : snapshot.latest_scopes) {
                app = app || scope.name == "Application/Update";
                a = a || scope.name == "ModuleA/Work";
                b = b || scope.name == "ModuleB/Work";
            }
            trace_ok = trace_ok && app && a && b && snapshot.error.empty() &&
                       snapshot.dropped == 0 && snapshot.live_dropped == 0;
        }
#endif
    }
#if CYINSIGHTLIB_ENABLED
    session.Stop();
    std::cout << "Trace ON: application + ModuleA + ModuleB in one session\n";
#else
    std::cout << "Trace OFF: application + ModuleA + ModuleB without runtime linkage\n";
#endif
    // This demonstration also serves as an integration check.
    return work_ok && trace_ok ? 0 : 1;
}
