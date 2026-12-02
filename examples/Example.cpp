// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include <CyInsightLib/Trace.hpp>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <thread>
CYI_COUNTER_DEFINE(Jobs, "Jobs completed", "items");
CYI_VALUE_DEFINE(Memory, "Memory used", "bytes", UInt64);
CYI_TYPE_DEFINE(AssetLog, "org.example.asset-log", 1, "application/json",
                R"({"type":"object","properties":{"asset":{"type":"string"},"code":{"type":"integer"}}})");
namespace {
void Work() {
    CYI_FUNCTION();
    std::this_thread::sleep_for(std::chrono::microseconds(400));
    CYI_COUNTER_ADD(Jobs, 1);
}
struct Verify : cyi::TraceVisitor {
    std::uint64_t scopes = 0, logs = 0;
    void Event(const cyi::TraceEvent &e) override {
        scopes += e.kind == cyi::Kind::Scope;
        logs += e.kind == cyi::Kind::Log;
    }
};
} // namespace
int main(int argc, char **argv) {
    cyi::Session session;
    cyi::Config config;
    config.file = argc > 1 ? argv[1] : "example.cytrace";
    std::string error;
    if (!session.Start(config, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    CYI_THREAD_NAME("GameThread");
    std::mutex work_mutex;
    std::condition_variable work_ready;
    std::uint64_t requested = 0, finished = 0;
    bool stopping = false;
    std::thread worker([&] {
        CYI_THREAD_NAME("Worker");
        std::unique_lock<std::mutex> lock(work_mutex);
        for (;;) {
            work_ready.wait(lock, [&] { return stopping || requested != finished; });
            if (stopping)
                break;
            const auto job = requested;
            lock.unlock();
            Work();
            lock.lock();
            finished = job;
            work_ready.notify_all();
        }
    });

    // The sample's GPU times are synthetic caller-provided data, not a GPU query.
    cyi::GpuQueue gpu{"Example graphics (synthetic)", true, 0, cyi::NowNs()};
    for (std::uint64_t frame = 0; frame < 30; ++frame) {
        CYI_FRAME_BEGIN(frame);
        {
            CYI_SCOPE("Frame work");
            Work();
            {
                CYI_SCOPE("Physics");
                Work();
            }
            {
                std::lock_guard<std::mutex> lock(work_mutex);
                ++requested;
            }
            work_ready.notify_all();
            {
                std::unique_lock<std::mutex> lock(work_mutex);
                work_ready.wait(lock, [&] { return finished == requested; });
            }
            CYI_VALUE_SET(Memory, std::uint64_t(1024 * 1024) + frame * 4096);
        }
        const auto begin = cyi::NowNs() - gpu.cpu_origin_ns;
        (void)begin;
        CYI_GPU_ZONE("Example GPU pass", gpu, frame, begin, begin + 200000);
        CYI_EVENT("Frame simulated");
        if (frame == 4) {
            const char details[] = R"({"asset":"textures/brick","code":404})";
            (void)details;
            CYI_LOG_DATA(Warning, "Assets", "Optional texture unavailable", AssetLog,
                         cyi::Bytes{details, sizeof(details) - 1});
        }
        CYI_FRAME_END();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (frame == 15) {
            const auto live = session.Read();
            std::cout << "During execution: " << live.frames.size() << " collected frames\n";
        }
    }
    {
        std::lock_guard<std::mutex> lock(work_mutex);
        stopping = true;
    }
    work_ready.notify_all();
    worker.join();
    session.Stop();
    auto latest = session.Read();
    Verify verify;
    cyi::TraceSummary summary;
    if (!cyi::ReadTrace(config.file, verify, summary, error) || !summary.complete) {
        std::cerr << error << '\n';
        return 2;
    }
    std::cout << "Trace: " << config.file << "\nEvents: " << summary.events << ", scopes: " << verify.scopes
              << ", logs: " << verify.logs << ", dropped: " << summary.dropped
              << "\nLive: " << latest.frames.size() << " frames, " << latest.latest_scopes.size()
              << " scope/thread pairs\n";
    return latest.error.empty() && latest.live_dropped == 0 && summary.dropped == 0 ? 0 : 3;
}
