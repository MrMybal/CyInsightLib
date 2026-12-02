// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include <CyInsightLib/Trace.hpp>
int main() {
    cyi::Session session;
    cyi::Config config;
    config.max_threads = 1;
    config.events_per_thread = 8;
    config.background_thread = false;
    std::string error;
    if (!session.Start(config, error))
        return 1;
    { CYI_SCOPE("installed consumer"); }
    session.Stop();
    return session.Read().error.empty() ? 0 : 2;
}
