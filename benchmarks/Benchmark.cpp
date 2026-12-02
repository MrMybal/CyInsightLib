// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include <CyInsightLib/CyInsight.hpp>
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>
#if defined(_MSC_VER)
#define CYI_NOINLINE __declspec(noinline)
#else
#define CYI_NOINLINE __attribute__((noinline))
#endif
CYI_COUNTER_DEFINE(Counter, "benchmark counter", "items");
volatile std::uint64_t benchmark_sink = 0;
// These functions deliberately have the same observable work. With macros
// disabled, their generated bodies must be identical to the baseline.
extern "C" CYI_NOINLINE void CyBenchBaseline(unsigned count) {
    for (unsigned i = 0; i < count; ++i)
        benchmark_sink = benchmark_sink + 1;
}
extern "C" CYI_NOINLINE void CyBenchScope(unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        CYI_SCOPE("bench");
        benchmark_sink = benchmark_sink + 1;
    }
}
extern "C" CYI_NOINLINE void CyBenchMarker(unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        CYI_EVENT("bench");
        benchmark_sink = benchmark_sink + 1;
    }
}
extern "C" CYI_NOINLINE void CyBenchCounter(unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        CYI_COUNTER_ADD(Counter, 1);
        benchmark_sink = benchmark_sink + 1;
    }
}
extern "C" CYI_NOINLINE void CyBenchLog(unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
        CYI_LOG(Info, "bench", "fixed short message");
        benchmark_sink = benchmark_sink + 1;
    }
}
namespace {
using Clock = std::chrono::steady_clock;
constexpr unsigned batch = 2048, samples = 101;
double Time(void (*fn)(unsigned)) {
    const auto a = Clock::now();
    fn(batch);
    const auto b = Clock::now();
    return std::chrono::duration<double, std::nano>(b - a).count() / batch;
}
void Measure(const char *name, void (*fn)(unsigned)
#if CYINSIGHTLIB_ENABLED
                                   ,
             cyi::Session *session
#endif
) {
    std::vector<double> raw, delta;
    for (unsigned i = 0; i < samples + 5; ++i) {
        const auto base = Time(CyBenchBaseline), cost = Time(fn);
#if CYINSIGHTLIB_ENABLED
        if (session)
            session->Pump();
#endif
        if (i >= 5) {
            raw.push_back(cost);
            delta.push_back(cost - base);
        }
    }
    std::sort(raw.begin(), raw.end());
    std::sort(delta.begin(), delta.end());
    std::cout << name << "," << raw[raw.size() / 2] << "," << delta[delta.size() / 2] << ","
              << delta[delta.size() * 95 / 100] << "\n";
}
} // namespace
int main(int argc, char **argv) {
    bool inactive = false, background = false;
    std::string file;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--inactive")
            inactive = true;
        else if (arg == "--background")
            background = true;
        else if (arg == "--file" && i + 1 < argc)
            file = argv[++i];
        else
            return 2;
    }
#if CYINSIGHTLIB_ENABLED
    cyi::Session session;
    std::string error;
    if (!inactive) {
        cyi::Config config;
        config.max_threads = 1;
        config.events_per_thread = 4096;
        config.background_thread = background;
        config.file = file;
        config.live = true;
        if (!session.Start(config, error)) {
            std::cerr << error << '\n';
            return 1;
        }
    }
#endif
    std::cout << std::fixed << std::setprecision(3) << "# enabled=" << CYINSIGHTLIB_ENABLED
              << ", inactive=" << inactive << ", background=" << background << ", file=" << (!file.empty())
              << ", batch=" << batch << ", samples=" << samples << "\n";
    std::cout << "macro,raw_median_ns,increment_median_ns,increment_p95_ns\n";
    for (const auto &item :
         std::vector<std::pair<const char *, void (*)(unsigned)>>{{"scope", CyBenchScope},
                                                                  {"marker", CyBenchMarker},
                                                                  {"counter_add", CyBenchCounter},
                                                                  {"log_short", CyBenchLog}}) {
        Measure(item.first, item.second
#if CYINSIGHTLIB_ENABLED
                ,
                inactive ? nullptr : &session
#endif
        );
    }
#if CYINSIGHTLIB_ENABLED
    session.Stop();
    auto snapshot = session.Read();
    std::cout << "# events=" << snapshot.events << ", dropped=" << snapshot.dropped
              << ", live_dropped=" << snapshot.live_dropped << ", pending_metrics=" << snapshot.pending_metrics << ", error=" << snapshot.error << "\n";
    return snapshot.dropped || snapshot.live_dropped || snapshot.pending_metrics || !snapshot.error.empty() ? 3 : 0;
#else
    return benchmark_sink ? 0 : 1;
#endif
}
