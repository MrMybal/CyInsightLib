// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include "../src/Format.hpp"
#include "LegacyReader10.hpp"
#include <CyInsightLib/Trace.hpp>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cfenv>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <limits>
#include <new>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#include <malloc.h>
#include <windows.h>
#endif

thread_local bool measure_allocations = false;
thread_local unsigned allocations = 0;
thread_local unsigned locks = 0;
#ifdef CYI_TEST_WRAP
#include <pthread.h>
extern "C" void *__real_malloc(std::size_t);
extern "C" void *__real_calloc(std::size_t, std::size_t);
extern "C" void *__real_realloc(void *, std::size_t);
extern "C" int __real_pthread_mutex_lock(pthread_mutex_t *);
extern "C" void *__wrap_malloc(std::size_t n) {
    if (measure_allocations)
        ++allocations;
    return __real_malloc(n);
}
extern "C" void *__wrap_calloc(std::size_t n, std::size_t s) {
    if (measure_allocations)
        ++allocations;
    return __real_calloc(n, s);
}
extern "C" void *__wrap_realloc(void *p, std::size_t n) {
    if (measure_allocations)
        ++allocations;
    return __real_realloc(p, n);
}
extern "C" int __wrap_pthread_mutex_lock(pthread_mutex_t *m) {
    if (measure_allocations)
        ++locks;
    return __real_pthread_mutex_lock(m);
}
#endif

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define CYI_TEST_TSAN 1
#endif
#endif
#if !defined(CYI_TEST_TSAN) && !defined(__SANITIZE_THREAD__)
void *operator new(std::size_t n) {
    if (measure_allocations)
        ++allocations;
    if (auto *p = std::malloc(n ? n : 1))
        return p;
    throw std::bad_alloc();
}
void *operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void *p) noexcept { std::free(p); }
void operator delete[](void *p) noexcept { std::free(p); }
void operator delete(void *p, std::size_t) noexcept { std::free(p); }
void operator delete[](void *p, std::size_t) noexcept { std::free(p); }
void *operator new(std::size_t n, std::align_val_t align) {
    if (measure_allocations)
        ++allocations;
    void *p = nullptr;
#ifdef _WIN32
    p = _aligned_malloc(n ? n : 1, static_cast<std::size_t>(align));
#else
    if (posix_memalign(&p, static_cast<std::size_t>(align), n ? n : 1))
        p = nullptr;
#endif
    if (!p)
        throw std::bad_alloc();
    return p;
}
void *operator new[](std::size_t n, std::align_val_t a) { return ::operator new(n, a); }
void operator delete(void *p, std::align_val_t) noexcept {
#ifdef _WIN32
    _aligned_free(p);
#else
    std::free(p);
#endif
}
void operator delete[](void *p, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete(void *p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
void operator delete[](void *p, std::size_t, std::align_val_t a) noexcept { ::operator delete(p, a); }
// The nothrow forms must be replaced as well: sanitizer runtimes intercept them
// directly instead of forwarding to the replaced throwing forms above.
void *operator new(std::size_t n, const std::nothrow_t &) noexcept {
    if (measure_allocations)
        ++allocations;
    return std::malloc(n ? n : 1);
}
void *operator new[](std::size_t n, const std::nothrow_t &t) noexcept { return ::operator new(n, t); }
void operator delete(void *p, const std::nothrow_t &) noexcept { std::free(p); }
void operator delete[](void *p, const std::nothrow_t &) noexcept { std::free(p); }
void *operator new(std::size_t n, std::align_val_t align, const std::nothrow_t &) noexcept {
    if (measure_allocations)
        ++allocations;
    void *p = nullptr;
#ifdef _WIN32
    p = _aligned_malloc(n ? n : 1, static_cast<std::size_t>(align));
#else
    if (posix_memalign(&p, static_cast<std::size_t>(align), n ? n : 1))
        p = nullptr;
#endif
    return p;
}
void *operator new[](std::size_t n, std::align_val_t a, const std::nothrow_t &t) noexcept {
    return ::operator new(n, a, t);
}
void operator delete(void *p, std::align_val_t a, const std::nothrow_t &) noexcept { ::operator delete(p, a); }
void operator delete[](void *p, std::align_val_t a, const std::nothrow_t &) noexcept { ::operator delete(p, a); }
#endif

CYI_COUNTER_DEFINE(Counter, "Counter", "items");
CYI_VALUE_DEFINE(Unsigned, "Unsigned", "bytes", UInt64);
CYI_VALUE_DEFINE(Signed, "Signed", "items", Int64);
CYI_VALUE_DEFINE(Real, "Real", "ms", Double);
CYI_TYPE_DEFINE(CustomType, "org.cyinsight.test.detail", 3, "application/octet-stream",
                "u8 code; bytes context");
CYI_TYPE_DEFINE(JsonType, "org.cyinsight.test.json", 1, "application/json", "{\"type\":\"object\"}");
namespace {
unsigned checks = 0;
#define CHECK(x)                                                                                             \
    do {                                                                                                     \
        ++checks;                                                                                            \
        if (!(x))                                                                                            \
            throw std::runtime_error(std::string("Failed: ") + #x + " at line " + std::to_string(__LINE__)); \
    } while (false)
struct Capture : cyi::TraceVisitor {
    std::vector<cyi::SiteInfo> sites;
    std::vector<cyi::TypeInfo> types;
    std::vector<cyi::QueueInfo> queues;
    std::vector<cyi::TrackInfo> tracks;
    std::vector<cyi::TraceEvent> events;
    void Site(const cyi::SiteInfo &v) override { sites.push_back(v); }
    void Type(const cyi::TypeInfo &v) override { types.push_back(v); }
    void Queue(const cyi::QueueInfo &v) override { queues.push_back(v); }
    void Track(const cyi::TrackInfo &v) override { tracks.push_back(v); }
    void Event(const cyi::TraceEvent &v) override { events.push_back(v); }
    const cyi::SiteInfo *SiteNamed(const std::string &name) const {
        for (const auto &v : sites)
            if (v.name == name)
                return &v;
        return nullptr;
    }
    std::uint64_t TrackNamed(const std::string &name) const {
        for (const auto &v : tracks)
            if (v.name == name)
                return v.id;
        return 0;
    }
    std::vector<cyi::TraceEvent> Scopes(const std::string &name) const {
        std::vector<cyi::TraceEvent> out;
        const auto *site = SiteNamed(name);
        for (const auto &e : events)
            if (site && e.kind == cyi::Kind::Scope && e.site == site->id)
                out.push_back(e);
        return out;
    }
    std::vector<cyi::TraceEvent> OfKind(cyi::Kind kind) const {
        std::vector<cyi::TraceEvent> out;
        for (const auto &e : events)
            if (e.kind == kind)
                out.push_back(e);
        return out;
    }
};
cyi::Config Config(const char *file = "") {
    cyi::Config c;
    c.file = file;
    c.max_threads = 8;
    c.events_per_thread = 2048;
    c.background_thread = false;
    return c;
}
int ReturnEarly() {
    CYI_FUNCTION();
    return 42;
}
void Throw() {
    CYI_FUNCTION();
    throw std::runtime_error("expected");
}
void Recursive(int n) {
    CYI_FUNCTION();
    if (n)
        Recursive(n - 1);
}
Capture Read(const std::string &path, cyi::TraceSummary &s) {
    Capture c;
    std::string error;
    CHECK(cyi::ReadTrace(path, c, s, error));
    CHECK(error.empty());
    return c;
}
void Basics() {
    cyi::Session session;
    auto config = Config("basic.cytrace");
    std::string error;
    CHECK(session.Start(config, error));
    static const std::uint8_t payload[] = {0, 255, 42, 0, 13};
    cyi::GpuQueue queue{"Graphics", true, 1000, cyi::NowNs()};
    cyi::GpuQueue unaligned{"Unmapped"};
    allocations = 0;
    measure_allocations = true;
    errno = ERANGE;
#ifdef _WIN32
    SetLastError(0x1234abcd);
#endif
    CYI_THREAD_NAME("Main");
    CYI_FRAME_BEGIN(7);
    {
        CYI_SCOPE("outer");
        { CYI_SCOPE("inner"); }
        CYI_COUNTER_SET(Counter, 4);
        CYI_COUNTER_ADD(Counter, -1);
    }
    CYI_VALUE_SET(Unsigned, UINT64_MAX);
    CYI_VALUE_SET(Signed, INT64_MIN);
    CYI_VALUE_SET(Real, 1.25);
    CYI_EVENT("ready");
    CYI_LOG(Warning, "Assets", "missing");
    CYI_EVENT_DATA("detail", CustomType, cyi::Bytes{payload, sizeof(payload)});
    CYI_LOG_DATA(Error, "Assets", "bad asset", CustomType, cyi::Bytes{payload, sizeof(payload)});
    CYI_GPU_ZONE("Lighting", queue, 7, 1000, 5000);
    CYI_GPU_ZONE("Other", unaligned, 7, 100, 900);
    CYI_FRAME_END();
    const auto saved_errno = errno;
#ifdef _WIN32
    const auto saved_error = GetLastError();
#endif
    measure_allocations = false;
    CHECK(allocations == 0);
    CHECK(locks == 0);
    CHECK(saved_errno == ERANGE);
#ifdef _WIN32
    CHECK(saved_error == 0x1234abcd);
#endif
    CHECK(ReturnEarly() == 42);
    try {
        Throw();
    } catch (const std::runtime_error &) {
    }
    Recursive(3);
    session.Pump();
    auto live = session.Read();
    CHECK(live.error.empty());
    CHECK(live.dropped == 0);
    CHECK(live.frames.size() == 1);
    CHECK(live.frames[0].complete);
    CHECK(live.values.size() == 4);
    CHECK(!live.latest_scopes.empty());
    CHECK(live.frame_scopes.size() == 4);
    bool counter = false;
    for (const auto &v : live.values)
        if (v.name == "Counter") {
            CHECK(v.value.AsSigned() == 3);
            counter = true;
        }
    CHECK(counter);
    session.Stop();
    cyi::TraceSummary summary;
    auto c = Read(config.file, summary);
    CHECK(summary.complete);
    CHECK(summary.dropped == 0);
    CHECK(c.types.size() == 1);
    CHECK(c.types[0].version == 3);
    CHECK(c.queues.size() == 2);
    unsigned scopes = 0, custom = 0, gpu = 0, logs = 0;
    bool exact_u = false, exact_i = false, real = false, parent = false;
    for (const auto &e : c.events) {
        if (e.kind == cyi::Kind::Scope) {
            ++scopes;
            CHECK(e.end_ns >= e.timestamp_ns);
            parent |= e.parent != 0;
        }
        if (e.kind == cyi::Kind::Custom || e.type) {
            CHECK(e.payload == std::vector<std::uint8_t>(payload, payload + sizeof(payload)));
            ++custom;
        }
        if (e.kind == cyi::Kind::Value) {
            if (e.value.type == cyi::NumericType::UInt64)
                exact_u = e.value.bits == UINT64_MAX;
            else if (e.value.type == cyi::NumericType::Int64)
                exact_i = e.value.AsSigned() == INT64_MIN;
            else
                real = e.value.AsReal() == 1.25;
        }
        if (e.kind == cyi::Kind::GpuZone) {
            ++gpu;
            CHECK(e.end_ns - e.timestamp_ns == ((e.flags & cyi::UnalignedGpu) ? 800 : 4000));
        }
        if (e.kind == cyi::Kind::Log)
            ++logs;
    }
    CHECK(scopes == 8);
    CHECK(custom == 2);
    CHECK(gpu == 2);
    CHECK(logs == 2);
    CHECK(parent);
    CHECK(exact_u && exact_i && real);
    const auto revisions = session.Read().revision;
    session.Pump();
    CHECK(session.Read().revision == revisions);
    // Queue metadata may now go out of scope: collection is stopped.
}
void FloatingEnvironment() {
    cyi::Session session;
    std::string error;
    CHECK(session.Start(Config(), error));
    fenv_t original;
    std::fegetenv(&original);
    std::feclearexcept(FE_ALL_EXCEPT);
    std::fesetround(FE_DOWNWARD);
    {
        CYI_SCOPE("fp state");
        CYI_EVENT("fp mark");
    }
    const auto exceptions = std::fetestexcept(FE_ALL_EXCEPT);
    const auto rounding = std::fegetround();
    std::fesetenv(&original);
    CHECK(exceptions == 0);
    CHECK(rounding == FE_DOWNWARD);
    session.Stop();
}
void Saturation() {
    cyi::Session s;
    auto c = Config("overflow.cytrace");
    c.events_per_thread = 2;
    c.max_threads = 1;
    std::string error;
    CHECK(s.Start(c, error));
    for (int i = 0; i < 10; ++i) {
        CYI_EVENT("full");
    }
    std::thread t([] {
        measure_allocations = true;
        allocations = 0;
        CYI_EVENT("no slot");
        measure_allocations = false;
        if (allocations || locks)
            std::abort();
    });
    t.join();
    s.Stop();
    auto live = s.Read();
    CHECK(live.events == 2);
    CHECK(live.dropped == 9);
    cyi::TraceSummary sum;
    Read(c.file, sum);
    CHECK(sum.dropped == 9);
    CHECK(sum.events == 2);
}
void Payloads() {
    cyi::Session s;
    auto c = Config("payload.cytrace");
    std::string error;
    CHECK(s.Start(c, error));
    const std::string long_text(300, 'x');
    const std::string oversized(cyi::MaxEventBytes + 1, 'z');
    CYI_LOG(Info, "Utf8", long_text.c_str());
    const std::string utf8 = std::string(255, 'a') + "\xe2\x82\xac";
    CYI_LOG(Info, "Utf8", utf8.c_str());
    CYI_EVENT_DATA("big", CustomType, cyi::Bytes{oversized.data(), oversized.size()});
    const char json[] = "{\"code\":42}";
    CYI_LOG_DATA(Warning, "Structured", "fallback", JsonType, cyi::Bytes{json, sizeof(json) - 1});
    s.Stop();
    CHECK(s.Read().oversized == 1);
    CHECK(s.Read().dropped == 1);
    cyi::TraceSummary sum;
    auto cap = Read(c.file, sum);
    CHECK(cap.events.size() == 3);
    CHECK(cap.events[0].text.size() == 256);
    CHECK(cap.events[0].flags & cyi::TextTruncated);
    CHECK(cap.events[1].text.size() == 255);
    CHECK(cap.types[0].encoding == "application/json");
    CHECK(cap.events[2].text == "fallback");
}
void Threads() {
    cyi::Session s;
    auto c = Config("threads.cytrace");
    c.events_per_thread = 4096;
    std::string error;
    CHECK(s.Start(c, error));
    std::vector<std::thread> threads;
    for (int j = 0; j < 4; ++j)
        threads.emplace_back([] {
            allocations = 0;
            measure_allocations = true;
            CYI_THREAD_NAME("Worker");
            for (int i = 0; i < 1000; ++i) {
                CYI_SCOPE("work");
                CYI_COUNTER_ADD(Counter, 1);
            }
            measure_allocations = false;
            if (allocations || locks)
                std::abort();
        });
    for (auto &t : threads)
        t.join();
    s.Stop();
    auto live = s.Read();
    CHECK(live.dropped == 0);
    CHECK(live.values[0].value.AsSigned() == 4000);
    CHECK(live.latest_scopes.size() == 4);
    cyi::TraceSummary sum;
    auto cap = Read(c.file, sum);
    CHECK(sum.events == 8004);
    CHECK(cap.sites.size() == 2);
}
void Lifetime() {
    cyi::Session s;
    auto c = Config();
    c.background_thread = true;
    c.events_per_thread = 128;
    std::string error;
    CHECK(s.Start(c, error));
    std::atomic<bool> done{false}, ready{false};
    std::thread t([&] {
        ready = true;
        while (!done.load()) {
            CYI_SCOPE("racing");
        }
    });
    while (!ready.load())
        std::this_thread::yield();
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    s.Stop();
    done = true;
    t.join();
    CHECK(s.Read().revision > 0);
    CHECK(s.Start(Config(), error));
    { CYI_SCOPE("after restart"); }
    s.Stop();
    CHECK(s.Read().latest_scopes.size() == 1);
    // Long scopes ending after Stop (or during another session) are ignored.
    CHECK(s.Start(Config(), error));
    const cyi::Site site{"long", __FILE__, __LINE__};
    auto scope = std::make_unique<cyi::Scope>(&site);
    s.Stop();
    CHECK(s.Start(Config(), error));
    scope.reset();
    s.Stop();
    CHECK(s.Read().events == 0);
    cyi::Session a, b;
    auto same = Config("same.cytrace");
    CHECK(a.Start(same, error));
    CYI_EVENT("keep");
    CHECK(!b.Start(same, error));
    a.Stop();
    cyi::TraceSummary sum;
    Read(same.file, sum);
    CHECK(sum.events == 1);
}
void History() {
    cyi::Session s;
    auto c = Config();
    c.history_frames = 2;
    std::string error;
    CHECK(s.Start(c, error));
    for (std::uint64_t i = 0; i < 8; ++i) {
        CYI_FRAME_BEGIN(i);
        { CYI_SCOPE("per frame"); }
        s.Pump();
    }
    CYI_FRAME_END();
    s.Stop();
    auto snap = s.Read();
    CHECK(snap.frames.size() == 2);
    CHECK(snap.frames[0].frame == 6);
    CHECK(snap.frame_scopes.size() == 2);
    CHECK(snap.frames[1].complete);
}
std::vector<std::uint8_t> File(const char *path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
void Save(const char *path, const std::vector<std::uint8_t> &bytes) {
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
void Recovery() {
    auto file = File("basic.cytrace");
    CHECK(file.size() > 64);
    CHECK(std::string(file.begin(), file.begin() + 8) == "CYITR001");
    CHECK(file[8] == 1 && file[9] == 0 && file[12] == 32);
    auto truncated = file;
    truncated.resize(truncated.size() - 8);
    Save("truncated.cytrace", truncated);
    cyi::TraceSummary sum;
    auto cap = Read("truncated.cytrace", sum);
    CHECK(!sum.complete);
    CHECK(!sum.warning.empty());
    CHECK(!cap.events.empty());
    std::string error;
    CHECK(!cyi::ReadTrace("truncated.cytrace", cap, sum, error, false));
    auto corrupt = file;
    corrupt[50] ^= 4;
    Save("corrupt.cytrace", corrupt);
    CHECK(!cyi::ReadTrace("corrupt.cytrace", cap, sum, error));
    auto unknown = file;
    cyi::detail::Buffer body, prefix;
    cyi::detail::U16(body, 999);
    cyi::detail::U16(body, 0);
    cyi::detail::U64(body, 1234);
    cyi::detail::U32(prefix, static_cast<std::uint32_t>(body.size()));
    cyi::detail::U32(prefix, cyi::detail::Crc(body.data(), body.size()));
    prefix.insert(prefix.end(), body.begin(), body.end());
    unknown.insert(unknown.begin() + 32, prefix.begin(), prefix.end());
    Save("unknown.cytrace", unknown);
    auto c = Read("unknown.cytrace", sum);
    CHECK(sum.complete);
    cyi::TraceSummary original_summary;
    auto original = Read("basic.cytrace", original_summary);
    CHECK(c.events.size() == original.events.size());
    Capture cancel;
    CHECK(!cyi::ReadTrace("basic.cytrace", cancel, sum, error, true, [] { return true; }));
    CHECK(error == "Analysis cancelled");
}
void NumericOrdering() {
    cyi::Session session;
    auto config = Config("ordered.cytrace");
    std::string error;
    CHECK(session.Start(config, error));
    std::atomic<int> stage{0};
    std::thread first([&] {
        CYI_THREAD_NAME("First slot");
        stage.store(1, std::memory_order_release);
        while (stage.load(std::memory_order_acquire) != 2)
            std::this_thread::yield();
        CYI_COUNTER_SET(Counter, 7);
        CYI_VALUE_SET(Unsigned, 200u);
    });
    while (stage.load(std::memory_order_acquire) != 1)
        std::this_thread::yield();
    CYI_COUNTER_ADD(Counter, 5);
    CYI_VALUE_SET(Unsigned, 100u);
    stage.store(2, std::memory_order_release);
    first.join();
    session.Pump();
    auto values = session.Read();
    CHECK(values.pending_metrics == 0);
    CHECK(values.live_dropped == 0);
    bool counter = false, gauge = false;
    for (const auto &v : values.values) {
        if (v.name == "Counter") {
            CHECK(v.value.AsSigned() == 7);
            counter = true;
        }
        if (v.name == "Unsigned") {
            CHECK(v.value.bits == 200);
            gauge = true;
        }
    }
    CHECK(counter && gauge);
    session.Stop();
    cyi::TraceSummary summary;
    auto file = Read(config.file, summary);
    std::uint64_t last_order = 0;
    std::vector<cyi::TraceEvent> numbers;
    for (const auto &e : file.events)
        if (e.kind == cyi::Kind::CounterAdd || e.kind == cyi::Kind::CounterSet || e.kind == cyi::Kind::Value)
            numbers.push_back(e);
    std::sort(numbers.begin(), numbers.end(), [](const auto &a, const auto &b) { return a.scope < b.scope; });
    for (const auto &e : numbers) {
        CHECK(e.scope > last_order);
        last_order = e.scope;
    }
    cyi::Session limited_session;
    config = Config();
    config.live_event_capacity = 1;
    CHECK(limited_session.Start(config, error));
    CYI_COUNTER_ADD(Counter, 1);
    CYI_COUNTER_ADD(Counter, 2);
    limited_session.Stop();
    CHECK(limited_session.Read().live_dropped == 1);
    CHECK(limited_session.Read().dropped == 0);
}
void NumericOrderingStress() {
    cyi::Session session;
    auto config = Config();
    config.background_thread = true;
    std::string error;
    CHECK(session.Start(config, error));
    std::atomic<int> stage{0};
    std::atomic<bool> ready{false};
    std::thread worker([&] {
        CYI_THREAD_NAME("Reset owner");
        ready.store(true, std::memory_order_release);
        for (int i = 1; i <= 500; ++i) {
            while (stage.load(std::memory_order_acquire) != i * 2 - 1)
                std::this_thread::yield();
            CYI_COUNTER_SET(Counter, i * 10);
            CYI_VALUE_SET(Unsigned, static_cast<std::uint64_t>(i) * 100u);
            stage.store(i * 2, std::memory_order_release);
        }
    });
    while (!ready.load(std::memory_order_acquire))
        std::this_thread::yield();
    for (int i = 1; i <= 500; ++i) {
        CYI_COUNTER_ADD(Counter, 1);
        stage.store(i * 2 - 1, std::memory_order_release);
        if (i % 3 == 0)
            session.Pump();
        while (stage.load(std::memory_order_acquire) != i * 2)
            std::this_thread::yield();
    }
    worker.join();
    session.Stop();
    auto snapshot = session.Read();
    CHECK(snapshot.dropped == 0);
    CHECK(snapshot.live_dropped == 0);
    CHECK(snapshot.pending_metrics == 0);
    bool counter = false, gauge = false;
    for (const auto &value : snapshot.values) {
        if (value.name == "Counter") {
            CHECK(value.value.AsSigned() == 5000);
            counter = true;
        }
        if (value.name == "Unsigned") {
            CHECK(value.value.bits == 50000);
            gauge = true;
        }
    }
    CHECK(counter && gauge);
}
void RawWindowsThread() {
#ifdef _WIN32
    cyi::Session session;
    std::string error;
    CHECK(session.Start(Config(), error));
    std::atomic<unsigned> result{1};
    const auto callback = [](void *context) -> DWORD {
        allocations = 0;
        locks = 0;
        measure_allocations = true;
        SetLastError(0x4567);
        {
            CYI_SCOPE("raw Win32 thread");
            CYI_EVENT("raw marker");
        }
        const auto preserved = GetLastError() == 0x4567;
        measure_allocations = false;
        static_cast<std::atomic<unsigned> *>(context)->store(allocations + locks + (preserved ? 0u : 1u),
                                                             std::memory_order_release);
        return 0;
    };
    HANDLE thread = CreateThread(nullptr, 0, callback, &result, 0, nullptr);
    CHECK(thread != nullptr);
    CHECK(WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
    CloseHandle(thread);
    CHECK(result.load(std::memory_order_acquire) == 0);
    session.Stop();
    CHECK(session.Read().events == 2);
#endif
}
void InvalidControlAndUnicode() {
    cyi::Session s;
    auto c = Config();
    c.events_per_thread = 0;
    std::string error;
    CHECK(!s.Start(c, error));
    CHECK(!error.empty());
    c = Config("missing-directory/source.cytrace");
    CHECK(!s.Start(c, error));
    CHECK(!error.empty());
    c = Config("trace-\xc3\xa9.cytrace");
    CHECK(s.Start(c, error));
    CYI_EVENT("unicode path");
    s.Stop();
    cyi::TraceSummary summary;
    Read(c.file, summary);
    CHECK(summary.events == 1);
#ifdef __linux__
    c = Config("/dev/full");
    CHECK(!s.Start(c, error));
    CHECK(!error.empty());
#endif
}
void SchemaConflict() {
    static const cyi::EventType a{"org.conflict", 1, "application/json", "a"},
        b{"org.conflict", 1, "application/json", "b"};
    cyi::Session s;
    std::string error;
    CHECK(s.Start(Config(), error));
    CYI_EVENT_DATA("a", a, cyi::Bytes{});
    CYI_EVENT_DATA("b", b, cyi::Bytes{});
    s.Stop();
    CHECK(s.Read().dropped == 1);
    CHECK(!s.Read().error.empty());
}
void AuditRegressions() {
    // 1. Number::AsUnsigned() + cyi_site variable shadowing safety.
    CHECK(cyi::Number::Unsigned(123456789ull).AsUnsigned() == 123456789ull);
    {
        cyi::Session s;
        auto c = Config("audit_safety.cytrace");
        std::string error;
        CHECK(s.Start(c, error));
        const char *cyi_site = "no-shadow-message";
        CYI_LOG(Info, "Shadow", cyi_site);
        CYI_LOG_DATA(Debug, "Shadow", cyi_site, JsonType, cyi::Bytes{"{}", 2});
        // Null site pointers must be ignored without corrupting the trace.
        cyi::GpuQueue q{"Q"};
        { cyi::Scope null_scope(nullptr); }
        cyi::MetricValue(nullptr, cyi::Kind::CounterAdd, cyi::Number::Signed(1));
        cyi::Mark(nullptr);
        cyi::GpuZone(nullptr, &q, 0, 1, 2);
        cyi::Log(nullptr, cyi::Level::Info, "ignored");
        cyi::Custom(nullptr, &JsonType, cyi::Bytes{"{}", 2});
        // Direct C++ MetricValue mismatch must be rejected without corrupting the file.
        cyi::MetricValue(&Real, cyi::Kind::CounterAdd, cyi::Number::Signed(5));
        s.Stop();
        auto snap = s.Read();
        CHECK(snap.events == 2);
        CHECK(snap.dropped == 1);
        CHECK(!snap.error.empty());
        cyi::TraceSummary sum;
        auto cap = Read(c.file, sum);
        CHECK(sum.complete);
        CHECK(cap.events.size() == 2);
        CHECK(cap.events[0].text == "no-shadow-message");
    }
    // 2. Multi-DLL shared counter deduplication (same name/file/line/unit/numeric, distinct addresses).
    {
        static const cyi::Site dll_a{"SharedCounter", "shared.hpp", 42, "ops", cyi::NumericType::Int64};
        static const cyi::Site dll_b{"SharedCounter", "shared.hpp", 42, "ops", cyi::NumericType::Int64};
        cyi::Session s;
        auto c = Config("audit_dedup.cytrace");
        std::string error;
        CHECK(s.Start(c, error));
        cyi::MetricValue(&dll_a, cyi::Kind::CounterAdd, cyi::Number::Signed(10));
        cyi::MetricValue(&dll_b, cyi::Kind::CounterAdd, cyi::Number::Signed(7));
        s.Stop();
        auto snap = s.Read();
        CHECK(snap.values.size() == 1);
        CHECK(snap.values[0].value.AsSigned() == 17);
        cyi::TraceSummary sum;
        auto cap = Read(c.file, sum);
        CHECK(cap.sites.size() == 1);
    }
    // 3. Circular payload byte ring wrap-around integrity + non-power-of-two events_per_thread.
    {
        cyi::Session s;
        auto c = Config("audit_payload_wrap.cytrace");
        c.events_per_thread = 3;
        c.payload_bytes_per_thread = 1024;
        std::string error;
        CHECK(s.Start(c, error));
        std::vector<std::uint8_t> p1(700), p2(700);
        for (std::size_t i = 0; i < 700; ++i) {
            p1[i] = static_cast<std::uint8_t>(i & 0xffu);
            p2[i] = static_cast<std::uint8_t>((i * 7u + 3u) & 0xffu);
        }
        CYI_EVENT_DATA("first", CustomType, cyi::Bytes{p1.data(), p1.size()});
        s.Pump();
        CYI_EVENT_DATA("second", CustomType, cyi::Bytes{p2.data(), p2.size()});
        s.Pump();
        // Verify exact non-power-of-two event capacity (3 kept, 2 dropped).
        for (int i = 0; i < 5; ++i)
            CYI_EVENT("cap3");
        s.Stop();
        CHECK(s.Read().events == 5);
        CHECK(s.Read().dropped == 2);
        cyi::TraceSummary sum;
        auto cap = Read(c.file, sum);
        CHECK(sum.complete);
        CHECK(cap.events.size() == 5);
        CHECK(cap.events[0].payload == p1);
        CHECK(cap.events[1].payload == p2);
    }
    // 4. Concurrent Session::Read() while Start()/Stop() cycles (including failed Start).
    {
        cyi::Session s;
        std::atomic<bool> stop_reader{false};
        std::thread reader([&] {
            while (!stop_reader.load(std::memory_order_acquire)) {
                auto snap = s.Read();
                (void)snap.revision;
            }
        });
        std::string error;
        for (int i = 0; i < 30; ++i) {
            auto c = Config();
            c.background_thread = true;
            CHECK(s.Start(c, error));
            { CYI_SCOPE("cycle"); }
            auto bad = Config("missing-dir-audit/file.cytrace");
            CHECK(!s.Start(bad, error));
            s.Stop();
        }
        stop_reader.store(true, std::memory_order_release);
        reader.join();
    }
    // 5. Instant Stop() wakeup with large collect_interval_ms.
    {
        cyi::Session s;
        auto c = Config();
        c.background_thread = true;
        c.collect_interval_ms = 1000;
        std::string error;
        CHECK(s.Start(c, error));
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        const auto t0 = std::chrono::steady_clock::now();
        s.Stop();
        const auto elapsed_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0)
                .count();
        CHECK(elapsed_ms < 500);
    }
    // 6. TraceReader rejects invalid kind == 0 event chunk.
    {
        cyi::detail::Buffer file, hdr, body, prefix;
        file.insert(file.end(), cyi::detail::Magic, cyi::detail::Magic + 8);
        cyi::detail::U16(hdr, 1);
        cyi::detail::U16(hdr, 0);
        cyi::detail::U32(hdr, 32);
        cyi::detail::U64(hdr, 100);
        cyi::detail::U64(hdr, 0);
        file.insert(file.end(), hdr.begin(), hdr.end());
        cyi::detail::U16(body, static_cast<std::uint16_t>(cyi::detail::Chunk::Event));
        cyi::detail::U16(body, 0);
        cyi::detail::U16(body, 0); // invalid kind == 0
        cyi::detail::U16(body, 0);
        cyi::detail::U32(body, 1); // thread
        cyi::detail::U64(body, 1); // sequence
        for (int i = 0; i < 8; ++i)
            cyi::detail::U64(body, 0);
        cyi::detail::U32(body, 0);
        cyi::detail::U8(body, 0);
        cyi::detail::U8(body, 0);
        cyi::detail::U16(body, 0);
        cyi::detail::U64(body, 0);
        cyi::detail::U32(body, 0); // text
        cyi::detail::U32(body, 0); // payload
        cyi::detail::U32(prefix, static_cast<std::uint32_t>(body.size()));
        cyi::detail::U32(prefix, cyi::detail::Crc(body.data(), body.size()));
        file.insert(file.end(), prefix.begin(), prefix.end());
        file.insert(file.end(), body.begin(), body.end());
        Save("invalid_kind0.cytrace", file);
        Capture cap;
        cyi::TraceSummary sum;
        std::string error;
        CHECK(!cyi::ReadTrace("invalid_kind0.cytrace", cap, sum, error));
        CHECK(!error.empty());
    }
}
// ---------------------------------------------------------------------------
// Runtime sites, explicit scopes and logical tracks.
std::vector<cyi::ScopeErrorCode> ErrorCodes(const Capture &c) {
    std::vector<cyi::ScopeErrorCode> out;
    for (const auto &e : c.events)
        if (e.kind == cyi::Kind::ScopeError)
            out.push_back(e.ErrorCode());
    return out;
}
void DynamicSites() {
    static_assert(cyi::Enabled, "runtime tests require instrumentation");
    // Created before any session from temporaries: the strings are copied.
    const auto *update =
        cyi::MakeSite(std::string("Update"), std::string("game.luau"), 10, std::string("Luau"));
    CHECK(update && std::string(update->name) == "Update" && std::string(update->file) == "game.luau");
    CHECK(update->line == 10 && std::string(update->unit).empty());
    CHECK(cyi::MakeSite("Update", "game.luau", 10, "Luau") == update);
    CHECK(cyi::MakeSite("Update", "game.luau", 11, "Luau") != update);
    CHECK(cyi::MakeSite("Update", "game.luau", 10, "AngelScript") != update);
    CHECK(cyi::MakeSite("Update", "game.luau", 10) != update);
    CHECK(cyi::MakeSite("") == nullptr);
    CHECK(cyi::MakeSite(std::string_view("a\0b", 3)) == nullptr);
    CHECK(cyi::MakeSite("ok", std::string(cyi::MaxSiteText + 1, 'f')) == nullptr);
    CHECK(cyi::MakeSite(std::string(cyi::MaxSiteText, 'n')) != nullptr);
    cyi::SiteDesc metric;
    metric.name = "Script heap";
    metric.unit = "bytes";
    metric.category = "Luau";
    metric.numeric = cyi::NumericType::UInt64;
    const auto *heap = cyi::MakeSite(metric);
    CHECK(heap && heap->numeric == cyi::NumericType::UInt64 && std::string(heap->unit) == "bytes");
    metric.numeric = cyi::NumericType::Double;
    CHECK(cyi::MakeSite(metric) != heap);

    // Concurrent creation of one key returns one site.
    std::vector<std::thread> threads;
    std::atomic<const cyi::Site *> seen[8];
    for (int i = 0; i < 8; ++i)
        threads.emplace_back([&seen, i] { seen[i] = cyi::MakeSite("Concurrent", "vm.cpp", 1, "VM"); });
    for (auto &t : threads)
        t.join();
    for (auto &v : seen)
        CHECK(v.load() && v.load() == seen[0].load());

    cyi::Session s;
    auto c = Config("dynamic.cytrace");
    std::string error;
    CHECK(s.Start(c, error));
    // Hot reload: recreating the same functions returns the same sites.
    std::vector<const cyi::Site *> first;
    for (int reload = 0; reload < 50; ++reload)
        for (int f = 0; f < 20; ++f) {
            const auto *site =
                cyi::MakeSite("fn" + std::to_string(f), "reload.luau", static_cast<std::uint32_t>(f + 1), "Luau");
            CHECK(site);
            if (!reload)
                first.push_back(site);
            else
                CHECK(first[static_cast<std::size_t>(f)] == site);
            auto token = cyi::ScopeBegin(site);
            cyi::ScopeEnd(token);
        }
    { cyi::Scope raii(update); }
    cyi::Mark(update);
    cyi::MetricValue(heap, cyi::Kind::Value, cyi::Number::Unsigned(4096));
    s.Pump();
    const auto live = s.Read();
    const auto sites_after_first = live.dynamic_sites;
    CHECK(live.dynamic_sites >= 27);
    CHECK(live.dynamic_site_bytes > 0);
    CHECK(live.rejected_sites >= 3);
    bool category = false;
    for (const auto &v : live.latest_scopes)
        if (v.name == "Update")
            category = v.category == "Luau";
    CHECK(category);
    for (int f = 0; f < 20; ++f)
        CHECK(cyi::MakeSite("fn" + std::to_string(f), "reload.luau", static_cast<std::uint32_t>(f + 1), "Luau") ==
              first[static_cast<std::size_t>(f)]);
    s.Pump();
    CHECK(s.Read().dynamic_sites == sites_after_first);
    s.Stop();
    // Valid after Stop and in a new session.
    CHECK(std::string(update->name) == "Update" && std::string(first[3]->name) == "fn3");
    cyi::TraceSummary sum;
    auto cap = Read(c.file, sum);
    CHECK(sum.complete && sum.version_minor == 1);
    const auto *update_info = cap.SiteNamed("Update");
    CHECK(update_info && update_info->category == "Luau" && update_info->file == "game.luau");
    CHECK(cap.Scopes("fn7").size() == 50);
    unsigned fn7 = 0;
    for (const auto &v : cap.sites)
        fn7 += v.name == "fn7";
    CHECK(fn7 == 1);
    CHECK(cap.SiteNamed("Script heap")->unit == "bytes");
    CHECK(s.Start(Config(), error));
    { cyi::Scope again(update); }
    s.Stop();
    CHECK(s.Read().latest_scopes.size() == 1 && s.Read().latest_scopes[0].name == "Update");

    // The process-wide limit refuses new keys, never existing ones.
    cyi::SetDynamicSiteLimit(0);
    CHECK(cyi::MakeSite("Update", "game.luau", 10, "Luau") == update);
    CHECK(cyi::MakeSite("Brand new", "limit.luau", 1) == nullptr);
    cyi::SetDynamicSiteLimit(cyi::DefaultDynamicSiteLimit);
    CHECK(cyi::MakeSite("Brand new", "limit.luau", 1) != nullptr);
}
void ExplicitScopes() {
    cyi::Session s;
    auto c = Config("explicit.cytrace");
    std::string error;
    // Without a session, tokens are empty and ending them does nothing.
    const auto *outer = cyi::MakeSite("outer", "vm.cys", 1, "Test");
    const auto *inner = cyi::MakeSite("inner", "vm.cys", 2, "Test");
    auto idle = cyi::ScopeBegin(outer);
    CHECK(idle.generation == 0);
    cyi::ScopeEnd(idle);
    CHECK(s.Start(c, error));
    allocations = 0;
    locks = 0;
    measure_allocations = true;
    auto t1 = cyi::ScopeBegin(outer);
    {
        CYI_SCOPE("native");
        auto t2 = cyi::ScopeBegin(inner);
        auto t3 = cyi::ScopeBegin(inner);
        cyi::ScopeEnd(t3);
        cyi::ScopeEnd(t2);
    }
    cyi::ScopeEnd(t1);
    cyi::ScopeEnd(cyi::ScopeBegin(nullptr));
    cyi::ScopeEnd(cyi::ScopeToken{});
    measure_allocations = false;
    CHECK(allocations == 0);
    CHECK(locks == 0);
    // Deeper than the verified depth: nesting still works.
    std::vector<cyi::ScopeToken> deep;
    for (int i = 0; i < 100; ++i)
        deep.push_back(cyi::ScopeBegin(inner));
    while (!deep.empty()) {
        cyi::ScopeEnd(deep.back());
        deep.pop_back();
    }
    s.Stop();
    const auto live = s.Read();
    CHECK(live.scope_errors == 0 && live.dropped == 0);
    cyi::TraceSummary sum;
    auto cap = Read(c.file, sum);
    CHECK(sum.complete && sum.extended_events == 0);
    const auto o = cap.Scopes("outer"), n = cap.Scopes("native"), i = cap.Scopes("inner");
    CHECK(o.size() == 1 && n.size() == 1 && i.size() == 102);
    CHECK(o[0].depth == 0 && o[0].parent == 0 && o[0].track == 0);
    CHECK(n[0].depth == 1 && n[0].parent == o[0].scope);
    CHECK(i[1].depth == 2 && i[1].parent == n[0].scope);
    CHECK(i[0].depth == 3 && i[0].parent == i[1].scope);
    CHECK(o[0].timestamp_ns <= n[0].timestamp_ns && n[0].end_ns <= o[0].end_ns);
    std::uint32_t max_depth = 0;
    for (const auto &e : i)
        max_depth = (std::max)(max_depth, e.depth);
    CHECK(max_depth == 99);
}
void ScopeErrors() {
    cyi::Session s;
    auto c = Config("errors.cytrace");
    std::string error;
    const auto *a = cyi::MakeSite("A", "errors.cys", 1, "Test");
    const auto *parent = cyi::MakeSite("Parent", "errors.cys", 2, "Test");
    const auto *child = cyi::MakeSite("Child", "errors.cys", 3, "Test");
    CHECK(s.Start(c, error));
    auto first = cyi::ScopeBegin(a);
    cyi::ScopeEnd(first);
    cyi::ScopeEnd(first); // duplicate: EndNotCurrent
    auto p = cyi::ScopeBegin(parent);
    auto k = cyi::ScopeBegin(child);
    cyi::ScopeEnd(p); // ancestor: closes the child, UnclosedChildren(1)
    cyi::ScopeEnd(k); // stale: EndNotCurrent
    auto after = cyi::ScopeBegin(a);
    cyi::ScopeEnd(after); // state recovered: depth 0
    auto mine = cyi::ScopeBegin(a);
    std::thread([&] { cyi::ScopeEnd(mine); }).join(); // WrongContext
    cyi::ScopeEnd(mine);
    {
        CYI_SCOPE("RAII parent");
        auto leaked = cyi::ScopeBegin(child);
        (void)leaked;
    } // the RAII end closes the leaked explicit child: UnclosedChildren(1)
    { CYI_SCOPE("RAII after"); }
    s.Pump();
    const auto live = s.Read();
    CHECK(live.scope_errors == 5);
    CHECK(live.recent_scope_errors.size() == 5);
    // One pass drains the main thread first, then the helper thread: newest first.
    CHECK(live.recent_scope_errors[0].code == cyi::ScopeErrorCode::WrongContext);
    CHECK(live.recent_scope_errors[1].code == cyi::ScopeErrorCode::UnclosedChildren);
    CHECK(live.recent_scope_errors[1].count == 1);
    CHECK(!live.recent_scope_errors[0].message.empty());
    // A token from a previous session is ignored without an error.
    auto old = cyi::ScopeBegin(a);
    s.Stop();
    cyi::TraceSummary sum;
    auto cap = Read(c.file, sum);
    CHECK(sum.complete && sum.scope_errors == 5 && sum.dropped == 0);
    const std::vector<cyi::ScopeErrorCode> expected{
        cyi::ScopeErrorCode::EndNotCurrent, cyi::ScopeErrorCode::UnclosedChildren,
        cyi::ScopeErrorCode::EndNotCurrent, cyi::ScopeErrorCode::WrongContext,
        cyi::ScopeErrorCode::UnclosedChildren};
    auto codes = ErrorCodes(cap);
    // Errors from the helper thread are collected from its own ring.
    std::sort(codes.begin(), codes.end());
    auto sorted = expected;
    std::sort(sorted.begin(), sorted.end());
    CHECK(codes == sorted);
    for (const auto &e : cap.OfKind(cyi::Kind::ScopeError))
        CHECK(e.level == cyi::Level::Error && !e.text.empty() && e.site);
    CHECK(cap.Scopes("A").size() == 3);
    CHECK(cap.Scopes("Parent").size() == 1 && cap.Scopes("Child").empty());
    CHECK(cap.Scopes("A")[1].depth == 0 && cap.Scopes("A")[1].parent == 0);
    const auto raii_after = cap.Scopes("RAII after");
    CHECK(raii_after.size() == 1 && raii_after[0].depth == 0 && raii_after[0].parent == 0);
    CHECK(s.Start(Config(), error));
    cyi::ScopeEnd(old);
    auto forged = cyi::ScopeBegin(a);
    forged.identity += 1000; // never crashes: unknown identity
    cyi::ScopeEnd(forged);
    cyi::ScopeEnd(cyi::ScopeBegin(a));
    s.Stop();
    CHECK(s.Read().scope_errors == 1);
    CHECK(s.Read().recent_scope_errors[0].code == cyi::ScopeErrorCode::EndNotCurrent);
}
void Coroutines() {
    // Created before the session; suspended on the main thread, resumed on another.
    auto *co = cyi::TrackCreate("coroutine A");
    CHECK(co != nullptr);
    cyi::Session s;
    auto c = Config("tracks.cytrace");
    std::string error;
    CHECK(s.Start(c, error));
    CYI_THREAD_NAME("Main");
    const auto *body = cyi::MakeSite("co_body", "co.luau", 3, "Luau");
    allocations = 0;
    locks = 0;
    measure_allocations = true;
    CHECK(cyi::TrackEnter(co));
    auto token = cyi::ScopeBegin(body);
    { CYI_SCOPE("native in coroutine"); }
    cyi::TrackLeave(co); // suspension: token stays open
    { CYI_SCOPE("main after leave"); }
    measure_allocations = false;
    CHECK(allocations == 0 && locks == 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    std::atomic<unsigned> worker_result{100};
    std::thread worker([&] {
        CYI_THREAD_NAME("Worker");
        allocations = 0;
        locks = 0;
        measure_allocations = true;
        const bool entered = cyi::TrackEnter(co);
        { CYI_SCOPE("native after resume"); }
        cyi::ScopeEnd(token);
        cyi::TrackLeave(co);
        measure_allocations = false;
        worker_result = (entered ? 0u : 1u) + allocations + locks;
    });
    worker.join();
    CHECK(worker_result == 0);
    s.Pump();
    const auto live = s.Read();
    CHECK(live.scope_errors == 0 && live.dropped == 0);
    CHECK(live.tracks.size() == 1);
    CHECK(live.tracks[0].name == "coroutine A" && live.tracks[0].runs == 2);
    CHECK(live.tracks[0].suspended_total_ns >= 20000000u);
    bool body_seen = false;
    for (const auto &v : live.latest_scopes)
        if (v.name == "co_body") {
            body_seen = true;
            CHECK(v.track == live.tracks[0].track && v.count == 1);
            CHECK(v.suspended_total_ns >= 20000000u && v.total_ns >= v.suspended_total_ns);
            CHECK(v.category == "Luau");
        }
    CHECK(body_seen);
    s.Stop();
    cyi::TrackDestroy(co);
    cyi::TraceSummary sum;
    auto cap = Read(c.file, sum);
    CHECK(sum.complete && sum.dropped == 0 && sum.scope_errors == 0);
    const auto track = cap.TrackNamed("coroutine A");
    CHECK(track != 0 && cap.tracks.size() == 1);
    const auto bodies = cap.Scopes("co_body");
    const auto main_after = cap.Scopes("main after leave");
    const auto native = cap.Scopes("native in coroutine");
    const auto resumed = cap.Scopes("native after resume");
    CHECK(bodies.size() == 1 && main_after.size() == 1 && native.size() == 1 && resumed.size() == 1);
    const auto main_thread = main_after[0].thread;
    CHECK(main_after[0].track == 0 && main_after[0].depth == 0);
    CHECK(bodies[0].track == track && bodies[0].thread != main_thread); // ended on the worker
    CHECK(bodies[0].suspended_ns >= 20000000u);
    CHECK(bodies[0].end_ns - bodies[0].timestamp_ns >= bodies[0].suspended_ns);
    CHECK(native[0].track == track && native[0].parent == bodies[0].scope && native[0].depth == 1);
    CHECK(native[0].thread == main_thread && native[0].suspended_ns == 0);
    CHECK(resumed[0].track == track && resumed[0].parent == bodies[0].scope && resumed[0].thread != main_thread);
    const auto runs = cap.OfKind(cyi::Kind::TrackRun);
    CHECK(runs.size() == 2);
    CHECK(runs[0].track == track && runs[1].track == track);
    const auto &first_run = runs[0].thread == main_thread ? runs[0] : runs[1];
    const auto &second_run = runs[0].thread == main_thread ? runs[1] : runs[0];
    CHECK(first_run.thread == main_thread && second_run.thread != main_thread);
    CHECK(second_run.suspended_ns >= 20000000u && first_run.suspended_ns == 0);
    CHECK(second_run.timestamp_ns >= first_run.end_ns + second_run.suspended_ns - 1000000u);
}
void TrackMisuse() {
    cyi::Session s;
    auto c = Config("track_errors.cytrace");
    std::string error;
    const auto *site = cyi::MakeSite("track work", "misuse.cys", 1, "Test");
    // Entered before the session: the run is reported from the session origin.
    auto *pre = cyi::TrackCreate("pre-start");
    CHECK(cyi::TrackEnter(pre));
    CHECK(cyi::ScopeBegin(site).generation == 0);
    CHECK(s.Start(c, error));
    cyi::ScopeEnd(cyi::ScopeBegin(site));
    cyi::TrackLeave(pre);
    cyi::TrackDestroy(pre);

    auto *busy = cyi::TrackCreate("busy");
    std::atomic<int> stage{0};
    std::thread holder([&] {
        cyi::TrackEnter(busy);
        stage = 1;
        while (stage.load() != 2)
            std::this_thread::yield();
        cyi::TrackLeave(busy); // finalizes the deferred destruction
        stage = 3;
    });
    while (stage.load() != 1)
        std::this_thread::yield();
    CHECK(!cyi::TrackEnter(busy)); // TrackBusy
    cyi::TrackLeave(busy);         // TrackNotCurrent
    cyi::TrackDestroy(busy);       // deferred: entered on the holder thread
    stage = 2;
    holder.join();

    auto *leaky = cyi::TrackCreate("leaky");
    CHECK(cyi::TrackEnter(leaky));
    auto open = cyi::ScopeBegin(site);
    (void)open;
    cyi::TrackLeave(leaky);
    cyi::TrackDestroy(leaky); // TrackDestroyedOpen(1)

    auto *outer = cyi::TrackCreate("outer");
    auto *inner = cyi::TrackCreate("inner");
    CHECK(cyi::TrackEnter(outer));
    auto a = cyi::ScopeBegin(site);
    CHECK(!cyi::TrackEnter(outer)); // re-entrance: TrackBusy
    CHECK(cyi::TrackEnter(inner));  // a coroutine resuming another one
    auto b = cyi::ScopeBegin(site);
    cyi::TrackLeave(inner);
    cyi::ScopeEnd(a); // back on outer
    cyi::TrackLeave(outer);
    CHECK(cyi::TrackEnter(inner));
    cyi::ScopeEnd(b);
    cyi::TrackDestroy(inner); // leaves first
    { CYI_SCOPE("thread again"); }
    cyi::TrackDestroy(outer);
    auto *named = cyi::TrackCreate(std::string(254, 'n') + "\xe2\x82\xac"); // 257 bytes
    CHECK(cyi::TrackEnter(named));
    cyi::TrackLeave(named);
    cyi::TrackDestroy(named);
    cyi::TrackDestroy(nullptr);
    CHECK(!cyi::TrackEnter(nullptr));
    cyi::TrackLeave(nullptr);
    s.Pump();
    s.Pump();
    s.Pump();
    const auto live = s.Read();
    CHECK(live.scope_errors == 4);
    CHECK(live.tracks.empty()); // every track was destroyed
    CHECK(live.retired_tracks == 6);
    s.Stop();
    cyi::TraceSummary sum;
    auto cap = Read(c.file, sum);
    CHECK(sum.complete && sum.scope_errors == 4);
    auto codes = ErrorCodes(cap);
    std::sort(codes.begin(), codes.end());
    CHECK((codes == std::vector<cyi::ScopeErrorCode>{cyi::ScopeErrorCode::TrackBusy, cyi::ScopeErrorCode::TrackBusy,
                                                     cyi::ScopeErrorCode::TrackNotCurrent,
                                                     cyi::ScopeErrorCode::TrackDestroyedOpen}));
    bool busy_message = false;
    for (const auto &e : cap.OfKind(cyi::Kind::ScopeError))
        busy_message |= e.text.find("'busy'") != std::string::npos;
    CHECK(busy_message);
    const auto pre_id = cap.TrackNamed("pre-start");
    bool pre_run = false;
    for (const auto &e : cap.OfKind(cyi::Kind::TrackRun))
        if (e.track == pre_id)
            pre_run = e.timestamp_ns == 0;
    CHECK(pre_id && pre_run);
    const auto work = cap.Scopes("track work");
    CHECK(work.size() == 3); // pre-start, a, b; the leaky scope never ended
    const auto thread_again = cap.Scopes("thread again");
    CHECK(thread_again.size() == 1 && thread_again[0].track == 0 && thread_again[0].depth == 0);
    bool truncated = false;
    for (const auto &t : cap.tracks)
        if (t.name.size() > 100) {
            truncated = t.name.size() <= cyi::MaxTrackName;
            CHECK(t.name == std::string(254, 'n'));
        }
    CHECK(truncated);
}
void TrackScheduler() {
    // Coroutines bounced between worker threads with background collection.
    cyi::Session s;
    auto c = Config("scheduler.cytrace");
    c.background_thread = true;
    c.events_per_thread = 8192;
    std::string error;
    CHECK(s.Start(c, error));
    constexpr int coroutines = 16, workers = 4, resumes = 100;
    const auto *body = cyi::MakeSite("scheduled", "scheduler.cys", 1, "Test");
    const auto *step = cyi::MakeSite("step", "scheduler.cys", 2, "Test");
    std::vector<cyi::Track *> tracks;
    std::vector<cyi::ScopeToken> tokens(coroutines);
    std::vector<std::atomic<int>> turns(coroutines);
    for (int i = 0; i < coroutines; ++i) {
        turns[static_cast<std::size_t>(i)].store(0);
        tracks.push_back(cyi::TrackCreate("co" + std::to_string(i)));
    }
    std::vector<std::thread> threads;
    std::atomic<unsigned> failures{0};
    for (int w = 0; w < workers; ++w)
        threads.emplace_back([&, w] {
            for (int r = 0; r < resumes; ++r)
                for (int i = 0; i < coroutines; ++i) {
                    // Resume r of every coroutine runs on worker r % workers.
                    if (r % workers != w)
                        continue;
                    while (turns[static_cast<std::size_t>(i)].load(std::memory_order_acquire) != r)
                        std::this_thread::yield();
                    if (!cyi::TrackEnter(tracks[static_cast<std::size_t>(i)]))
                        ++failures;
                    if (r == 0)
                        tokens[static_cast<std::size_t>(i)] = cyi::ScopeBegin(body);
                    cyi::ScopeEnd(cyi::ScopeBegin(step));
                    if (r == resumes - 1)
                        cyi::ScopeEnd(tokens[static_cast<std::size_t>(i)]);
                    cyi::TrackLeave(tracks[static_cast<std::size_t>(i)]);
                    turns[static_cast<std::size_t>(i)].store(r + 1, std::memory_order_release);
                }
        });
    for (auto &t : threads)
        t.join();
    for (auto *t : tracks)
        cyi::TrackDestroy(t);
    s.Stop();
    const auto live = s.Read();
    CHECK(failures == 0 && live.scope_errors == 0 && live.dropped == 0);
    CHECK(live.tracks.empty() && live.retired_tracks == coroutines);
    bool retired = false;
    for (const auto &v : live.latest_scopes)
        if (v.name == "scheduled" && v.track == cyi::RetiredTracks)
            retired = v.count == coroutines;
    CHECK(retired);
    cyi::TraceSummary sum;
    auto cap = Read(c.file, sum);
    CHECK(sum.complete && sum.dropped == 0);
    CHECK(cap.tracks.size() == coroutines);
    CHECK(cap.Scopes("scheduled").size() == coroutines);
    CHECK(cap.Scopes("step").size() == coroutines * resumes);
    CHECK(cap.OfKind(cyi::Kind::TrackRun).size() == coroutines * resumes);
    for (const auto &e : cap.Scopes("scheduled"))
        CHECK(e.track && e.suspended_ns > 0 && e.suspended_ns <= e.end_ns - e.timestamp_ns);
}
struct ChunkView {
    std::size_t offset = 0, size = 0; // whole chunk including its 8-byte prefix
    std::uint16_t type = 0;
};
std::vector<ChunkView> Chunks(const std::vector<std::uint8_t> &file) {
    std::vector<ChunkView> out;
    std::size_t at = 32;
    while (at + 8 <= file.size()) {
        cyi::detail::Cursor prefix(file.data() + at, 8);
        const auto length = static_cast<std::size_t>(prefix.Get(4));
        ChunkView v;
        v.offset = at;
        v.size = length + 8;
        v.type = static_cast<std::uint16_t>(file[at + 8] | (file[at + 9] << 8));
        out.push_back(v);
        at += v.size;
    }
    return out;
}
std::vector<std::uint8_t> MakeChunk(const cyi::detail::Buffer &body) {
    cyi::detail::Buffer prefix;
    cyi::detail::U32(prefix, static_cast<std::uint32_t>(body.size()));
    cyi::detail::U32(prefix, cyi::detail::Crc(body.data(), body.size()));
    prefix.insert(prefix.end(), body.begin(), body.end());
    return prefix;
}
void FormatCompatibility() {
    // Files with tracks, errors and categories stay readable by the 1.0 reader.
    for (const char *path : {"tracks.cytrace", "errors.cytrace", "dynamic.cytrace", "track_errors.cytrace"}) {
        cyi::TraceSummary modern, legacy;
        auto now = Read(path, modern);
        Capture old;
        std::string error;
        CHECK(cyi::legacy10::ReadTrace(path, old, legacy, error));
        CHECK(error.empty() && legacy.complete);
        CHECK(legacy.events == modern.events - modern.extended_events);
        CHECK(old.sites.size() == now.sites.size() && old.tracks.empty());
        for (const auto &e : old.events)
            CHECK(e.kind != cyi::Kind::TrackRun && e.kind != cyi::Kind::ScopeError);
    }
    // A 1.0 file (no extension chunks, minor 0) is read by the new reader.
    auto file = File("basic.cytrace");
    auto chunks = Chunks(file);
    CHECK(!chunks.empty() && chunks.back().type == 5 && chunks[chunks.size() - 2].type == 9);
    auto v10 = file;
    v10.erase(v10.begin() + static_cast<std::ptrdiff_t>(chunks[chunks.size() - 2].offset),
              v10.begin() + static_cast<std::ptrdiff_t>(chunks[chunks.size() - 2].offset +
                                                        chunks[chunks.size() - 2].size));
    v10[10] = 0;
    Save("v10.cytrace", v10);
    cyi::TraceSummary sum;
    auto old_file = Read("v10.cytrace", sum);
    CHECK(sum.complete && sum.version_minor == 0 && !old_file.events.empty());
    // Minor 1 requires matching totals.
    auto missing = v10;
    missing[10] = 1;
    Save("missing_totals.cytrace", missing);
    Capture cap;
    std::string error;
    CHECK(!cyi::ReadTrace("missing_totals.cytrace", cap, sum, error));
    file = File("tracks.cytrace");
    chunks = Chunks(file);
    const auto totals = chunks[chunks.size() - 2];
    CHECK(totals.type == 9);
    cyi::detail::Buffer body;
    cyi::detail::U16(body, 9);
    cyi::detail::U16(body, 0);
    cyi::detail::U64(body, 1); // wrong extended event count
    cyi::detail::U64(body, 0);
    auto wrong = file;
    const auto replacement = MakeChunk(body);
    std::copy(replacement.begin(), replacement.end(), wrong.begin() + static_cast<std::ptrdiff_t>(totals.offset));
    Save("wrong_totals.cytrace", wrong);
    CHECK(!cyi::ReadTrace("wrong_totals.cytrace", cap, sum, error));
    CHECK(error == "Inconsistent .cytrace extension totals");
    // Truncated before its totals, a 1.1 file is still recoverable.
    auto truncated = file;
    truncated.resize(totals.offset + 3);
    Save("tracks_truncated.cytrace", truncated);
    Capture partial;
    CHECK(cyi::ReadTrace("tracks_truncated.cytrace", partial, sum, error));
    CHECK(!sum.complete && sum.extended_events > 0 && !partial.tracks.empty());
    // An attribute chunk must follow its site.
    body.clear();
    cyi::detail::U16(body, 6);
    cyi::detail::U16(body, 0);
    cyi::detail::U64(body, 999);
    cyi::detail::U32(body, 3);
    body.insert(body.end(), {'b', 'a', 'd'});
    auto orphan = File("basic.cytrace");
    const auto chunk = MakeChunk(body);
    orphan.insert(orphan.begin() + 32, chunk.begin(), chunk.end());
    Save("orphan_attributes.cytrace", orphan);
    CHECK(!cyi::ReadTrace("orphan_attributes.cytrace", cap, sum, error));
    CHECK(error == "Invalid site attributes");
}
} // namespace
int main() {
    try {
        Basics();
        FloatingEnvironment();
        Saturation();
        Payloads();
        Threads();
        Lifetime();
        History();
        Recovery();
        NumericOrdering();
        NumericOrderingStress();
        RawWindowsThread();
        InvalidControlAndUnicode();
        SchemaConflict();
        AuditRegressions();
        DynamicSites();
        ExplicitScopes();
        ScopeErrors();
        Coroutines();
        TrackMisuse();
        TrackScheduler();
        FormatCompatibility();
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
