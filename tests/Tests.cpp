// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include "../src/Format.hpp"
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
    std::vector<cyi::TraceEvent> events;
    void Site(const cyi::SiteInfo &v) override { sites.push_back(v); }
    void Type(const cyi::TypeInfo &v) override { types.push_back(v); }
    void Queue(const cyi::QueueInfo &v) override { queues.push_back(v); }
    void Event(const cyi::TraceEvent &v) override { events.push_back(v); }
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
        std::cout << checks << " checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
