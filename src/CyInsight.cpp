// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include "Format.hpp"
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <new>
#include <queue>
#include <set>
#include <thread>
#include <tuple>
#if CYI_HAS_EXCEPTIONS
#include <exception>
#endif
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <time.h>
#endif

namespace cyi {
namespace {
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559, "IEEE-754 binary64 required");
static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
              "CyInsightLib requires lock-free 64-bit atomics");

struct LazyErrorGuard {
    bool saved = false;
#ifdef _WIN32
    // QPC and the producer's memory operations never touch CRT errno. Avoid
    // _errno(): it can lazily allocate CRT state on a raw CreateThread thread.
    DWORD saved_error = 0;
#else
    int saved_errno = 0;
#endif
    void Save() noexcept {
        if (saved)
            return;
        saved = true;
#ifdef _WIN32
        saved_error = GetLastError();
#else
        saved_errno = errno;
#endif
    }
    ~LazyErrorGuard() noexcept {
        if (!saved)
            return;
#ifdef _WIN32
        SetLastError(saved_error);
#else
        errno = saved_errno;
#endif
    }
};

std::uint64_t Clock() noexcept {
#ifdef _WIN32
    static std::atomic<std::uint64_t> frequency{0};
    auto f = frequency.load(std::memory_order_relaxed);
    if (!f) {
        LARGE_INTEGER v{};
        if (!QueryPerformanceFrequency(&v) || v.QuadPart <= 0)
            return 0;
        f = static_cast<std::uint64_t>(v.QuadPart);
        frequency.store(f, std::memory_order_relaxed);
    }
    LARGE_INTEGER v{};
    if (!QueryPerformanceCounter(&v) || v.QuadPart <= 0)
        return 0;
    const auto ticks = static_cast<std::uint64_t>(v.QuadPart);
    const auto remainder = ticks % f;
    std::uint64_t fraction = 0;
    if (remainder <= UINT64_MAX / 1000000000ull)
        fraction = remainder * 1000000000ull / f;
    else {
        // Overflow-safe integer mul/div for an unusually high QPC frequency.
        // Keeping clock conversion entirely integer also preserves FP flags.
        std::uint64_t rest = 0;
        for (int bit = 29; bit >= 0; --bit) {
            fraction *= 2;
            if (rest >= f - rest) {
                rest -= f - rest;
                ++fraction;
            } else
                rest *= 2;
            if ((1000000000u >> bit) & 1u) {
                if (rest >= f - remainder) {
                    rest -= f - remainder;
                    ++fraction;
                } else
                    rest += remainder;
            }
        }
    }
    return (ticks / f) * 1000000000ull + fraction;
#else
    timespec t{};
    if (clock_gettime(CLOCK_MONOTONIC, &t) || t.tv_sec < 0)
        return 0;
    return static_cast<std::uint64_t>(t.tv_sec) * 1000000000ull + static_cast<std::uint64_t>(t.tv_nsec);
#endif
}

std::size_t NextPow2(std::size_t n) noexcept {
    if (n <= 1)
        return 1;
    if (n > (std::numeric_limits<std::size_t>::max() >> 1) + 1)
        return 0;
    std::size_t p = 1;
    while (p < n)
        p <<= 1;
    return p;
}

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4324)
#endif
struct alignas(64) Ring {
    // Producer-written fields share one cache line.
    std::atomic<std::uint64_t> head{0}, payload_head{0}, metric_version{0}, metric_time{0}, dropped{0};
    // Collector-written fields sit on their own cache line to avoid false sharing.
    alignas(64) std::atomic<std::uint64_t> tail{0}, payload_tail{0};
    // Immutable pointers after Session::Start.
    alignas(64) std::unique_ptr<detail::Header[]> events;
    std::unique_ptr<std::uint8_t[]> payloads;
};

inline constexpr std::size_t ReaderStripes = 64;
struct alignas(64) ReaderStripe {
    std::atomic<std::uint64_t> count{0};
};

struct Runtime {
    Config config;
    std::uint64_t generation = 0, origin = 0;
    std::size_t ring_capacity = 0, ring_mask = 0;
    std::size_t payload_capacity = 0, payload_mask = 0;
    std::unique_ptr<Ring[]> rings;
    alignas(64) std::atomic<std::uint64_t> next_thread{0}, dropped{0}, oversized{0}, frame{NoFrame};
    alignas(64) std::atomic<std::uint64_t> metric_order{0};
    alignas(64) std::atomic<bool> stop{false};
    detail::Writer writer;
    std::thread worker;
    std::mutex collect_mutex, snapshot_mutex, wake_mutex;
    std::condition_variable wake_cv;
    Snapshot snapshot;
    std::array<char, 256> error{};
    std::map<std::pair<std::uint64_t, std::uint32_t>, ScopeStats> latest;
    std::map<std::tuple<std::uint64_t, std::uint64_t, std::uint32_t>, ScopeStats> frame_scopes;
    std::map<std::uint64_t, FrameStats> frames;
    std::map<std::uint64_t, ValueStats> values;
    struct PendingMetric {
        std::uint64_t site, time, order, sequence;
        std::uint32_t thread;
        Kind kind;
        Number value;
    };
    struct LaterMetric {
        bool operator()(const PendingMetric &a, const PendingMetric &b) const noexcept {
            return std::tie(a.time, a.order, a.thread, a.sequence) >
                   std::tie(b.time, b.order, b.thread, b.sequence);
        }
    };
    std::priority_queue<PendingMetric, std::vector<PendingMetric>, LaterMetric> pending_metrics;
    std::vector<std::uint64_t> collected_heads;
    TraceEvent scratch_event;
    std::string scratch_error;
    std::uint64_t live_dropped = 0;
    std::uint64_t events = 0, revision = 0, history_misses = 0;
    std::uint64_t last_pub_events = 0, last_pub_dropped = 0, last_pub_oversized = 0,
                  last_pub_history_misses = 0, last_pub_pending = 0, last_pub_live_dropped = 0;
    bool live_dirty = true;

    void SetError(const char *message) noexcept {
        if (!message)
            return;
        std::lock_guard<std::mutex> lock(snapshot_mutex);
        std::size_t n = 0;
        while (n + 1 < error.size() && message[n]) {
            error[n] = message[n];
            ++n;
        }
        error[n] = 0;
    }
    std::uint64_t Losses() const noexcept {
        auto n = dropped.load(std::memory_order_relaxed);
        const auto count =
            std::min<std::uint64_t>(next_thread.load(std::memory_order_acquire), config.max_threads);
        for (std::size_t i = 0; i < count; ++i)
            n += rings[i].dropped.load(std::memory_order_relaxed);
        return n;
    }
    void Live(const TraceEvent &e) {
        if (!config.live)
            return;
        if (e.kind == Kind::Scope || e.kind == Kind::GpuZone) {
            const auto sit = writer.Sites().find(e.site);
            if (sit == writer.Sites().end())
                return;
            const auto &site = sit->second;
            auto accumulate = [&](ScopeStats &s) {
                if (s.count == 0) {
                    s.site = e.site;
                    s.thread = e.thread;
                    s.name = site.name;
                    s.file = site.file;
                    s.line = site.line;
                }
                s.frame = e.frame;
                const auto duration = e.end_ns - e.timestamp_ns;
                ++s.count;
                s.last_ns = duration;
                s.total_ns = duration > UINT64_MAX - s.total_ns ? UINT64_MAX : s.total_ns + duration;
                s.min_ns = std::min(s.min_ns, duration);
                s.max_ns = std::max(s.max_ns, duration);
            };
            accumulate(latest[{e.site, e.thread}]);
            if (e.frame != NoFrame) {
                if (frames.empty() || e.frame >= frames.begin()->first)
                    accumulate(frame_scopes[{e.frame, e.site, e.thread}]);
                else
                    ++history_misses;
            }
            live_dirty = true;
        } else if (e.kind == Kind::FrameBegin) {
            for (auto &f : frames)
                if (!f.second.complete) {
                    f.second.end_ns = e.timestamp_ns;
                    f.second.complete = true;
                }
            frames[e.frame] = {e.frame, e.timestamp_ns, 0, false};
            while (frames.size() > config.history_frames) {
                const auto old = frames.begin()->first;
                frames.erase(frames.begin());
                auto it = frame_scopes.begin();
                while (it != frame_scopes.end() && std::get<0>(it->first) <= old)
                    it = frame_scopes.erase(it);
            }
            live_dirty = true;
        } else if (e.kind == Kind::FrameEnd) {
            auto f = frames.find(e.frame);
            if (f != frames.end()) {
                f->second.end_ns = e.timestamp_ns;
                f->second.complete = true;
                live_dirty = true;
            }
        } else if (e.kind == Kind::Value || e.kind == Kind::CounterAdd || e.kind == Kind::CounterSet) {
            if (pending_metrics.size() >= config.live_event_capacity) {
                ++live_dropped;
                live_dirty = true;
                return;
            }
            pending_metrics.push({e.site, e.timestamp_ns, e.scope, e.sequence, e.thread, e.kind, e.value});
            live_dirty = true;
        }
    }
    void ApplyMetrics(std::uint64_t watermark) {
        const bool finished = stop.load(std::memory_order_acquire);
        const auto relative = detail::RelativeNs(watermark, origin);
        while (!pending_metrics.empty() && (finished || pending_metrics.top().time < relative)) {
            const auto e = pending_metrics.top();
            pending_metrics.pop();
            const auto sit = writer.Sites().find(e.site);
            if (sit == writer.Sites().end())
                continue;
            const auto &site = sit->second;
            auto &value = values[e.site];
            if (value.site == 0) {
                value.site = e.site;
                value.name = site.name;
                value.unit = site.unit;
            }
            value.timestamp_ns = e.time;
            if (e.kind == Kind::CounterAdd) {
                value.value.type = NumericType::Int64;
                value.value.bits += e.value.bits;
            } else
                value.value = e.value;
            live_dirty = true;
        }
    }
    void Publish() {
        const auto now_rel = detail::RelativeNs(Clock(), origin);
        const auto cur_dropped = Losses();
        const auto cur_oversized = oversized.load(std::memory_order_relaxed);
        const auto cur_pending = pending_metrics.size();
        const bool counters_changed = events != last_pub_events || cur_dropped != last_pub_dropped ||
                                      cur_oversized != last_pub_oversized ||
                                      history_misses != last_pub_history_misses ||
                                      cur_pending != last_pub_pending ||
                                      live_dropped != last_pub_live_dropped;
        if (!live_dirty && !counters_changed && revision > 0) {
            std::lock_guard<std::mutex> lock(snapshot_mutex);
            snapshot.collected_at_ns = now_rel;
            return;
        }
        // A producer can be drained before the frame-owning thread. Keep its
        // completed scopes pending, while bounding history even for GPU-only use.
        std::set<std::uint64_t> retained;
        for (const auto &v : frame_scopes)
            retained.insert(std::get<0>(v.first));
        while (retained.size() > config.history_frames) {
            const auto old = *retained.begin();
            retained.erase(retained.begin());
            auto it = frame_scopes.begin();
            while (it != frame_scopes.end() && std::get<0>(it->first) == old) {
                ++history_misses;
                it = frame_scopes.erase(it);
            }
        }
        Snapshot next;
        next.origin_ns = origin;
        next.revision = ++revision;
        next.collected_at_ns = now_rel;
        next.events = events;
        next.dropped = cur_dropped;
        next.oversized = cur_oversized;
        next.history_misses = history_misses;
        next.pending_metrics = cur_pending;
        next.live_dropped = live_dropped;
        next.latest_scopes.reserve(latest.size());
        for (const auto &v : latest)
            next.latest_scopes.push_back(v.second);
        next.frame_scopes.reserve(frame_scopes.size());
        for (const auto &v : frame_scopes)
            next.frame_scopes.push_back(v.second);
        next.frames.reserve(frames.size());
        for (const auto &v : frames)
            next.frames.push_back(v.second);
        next.values.reserve(values.size());
        for (const auto &v : values)
            next.values.push_back(v.second);
        last_pub_events = events;
        last_pub_dropped = cur_dropped;
        last_pub_oversized = cur_oversized;
        last_pub_history_misses = history_misses;
        last_pub_pending = cur_pending;
        last_pub_live_dropped = live_dropped;
        live_dirty = false;
        std::lock_guard<std::mutex> lock(snapshot_mutex);
        std::swap(snapshot, next);
    }
    void CollectImpl() {
        std::uint64_t watermark = Clock();
        const auto count =
            std::min<std::uint64_t>(next_thread.load(std::memory_order_acquire), config.max_threads);
        // Stable per-producer cuts. Odd/changing metric versions retain the
        // previous committed numeric time, so a preempted producer can never
        // deliver an older reset after a newer addition has been finalized.
        for (std::size_t i = 0; i < count; ++i) {
            auto &ring = rings[i];
            const auto before = ring.metric_version.load(std::memory_order_seq_cst);
            const auto last = ring.metric_time.load(std::memory_order_acquire);
            collected_heads[i] = ring.head.load(std::memory_order_acquire);
            const auto now = Clock();
            const auto after = ring.metric_version.load(std::memory_order_seq_cst);
            watermark = std::min(watermark, (before == after && !(before & 1)) ? now : last);
        }
        std::uint8_t payload_tmp[MaxEventBytes];
        // Bound every pass to the head observed here: a busy producer cannot
        // prevent another thread from being drained or Stop from completing.
        for (std::size_t i = 0; i < count; ++i) {
            auto &ring = rings[i];
            auto tail = ring.tail.load(std::memory_order_relaxed);
            const auto head = collected_heads[i];
            while (tail < head) {
                const auto &raw = ring.events[tail & ring_mask];
                const auto total =
                    static_cast<std::size_t>(raw.text_size) + static_cast<std::size_t>(raw.payload_size);
                if (total && total <= MaxEventBytes) {
                    const auto start = static_cast<std::size_t>(raw.payload_offset & payload_mask);
                    const auto first = std::min(total, payload_capacity - start);
                    std::memcpy(payload_tmp, ring.payloads.get() + start, first);
                    if (first < total)
                        std::memcpy(payload_tmp + first, ring.payloads.get(), total - first);
                }
                scratch_error.clear();
                bool ok = total <= MaxEventBytes &&
                          writer.Convert(raw, payload_tmp, static_cast<std::uint32_t>(i + 1), scratch_event,
                                         scratch_error) &&
                          writer.Event(scratch_event, scratch_error);
                if (ok) {
                    ++events;
                    Live(scratch_event);
                } else {
                    dropped.fetch_add(1, std::memory_order_relaxed);
                    SetError(scratch_error.empty() ? "Invalid event record" : scratch_error.c_str());
                }
                if (total)
                    ring.payload_tail.store(raw.payload_offset + total, std::memory_order_release);
                ++tail;
                ring.tail.store(tail, std::memory_order_release);
            }
        }
        ApplyMetrics(watermark);
        writer.Flush();
        if (!writer.Error().empty())
            SetError(writer.Error().c_str());
        Publish();
    }
    void Collect() noexcept {
        std::lock_guard<std::mutex> collect(collect_mutex);
#if CYI_HAS_EXCEPTIONS
        try {
            CollectImpl();
        } catch (const std::exception &e) {
            SetError(e.what());
        } catch (...) {
            SetError("Unexpected collection failure");
        }
#else
        CollectImpl();
#endif
    }
};

alignas(64) std::atomic<Runtime *> active{nullptr};
alignas(64) std::atomic<std::uint64_t> generations{0};
alignas(64) std::atomic<std::uint64_t> next_stripe{0};
alignas(64) std::atomic<bool> session_claimed{false};
ReaderStripe reader_stripes[ReaderStripes];
#ifdef _MSC_VER
#pragma warning(pop)
#endif

static_assert(std::atomic<Runtime *>::is_always_lock_free, "Lock-free pointers required");

// Trivial TLS: no destructor registration and no lazy heap-backed TLS objects.
struct ThreadState {
    std::uint64_t generation = 0, sequence = 0, scope = 0, next_scope = 0;
    Ring *ring = nullptr;
    std::uint32_t depth = 0, stripe = 0;
};
thread_local ThreadState thread_state;

struct Access {
    LazyErrorGuard errors;
    Runtime *runtime = nullptr;
    std::atomic<std::uint64_t> *stripe = nullptr;
    Access() noexcept {
        if (!active.load(std::memory_order_relaxed))
            return;
        errors.Save();
        auto slot = thread_state.stripe;
        if (!slot) {
            slot = static_cast<std::uint32_t>(
                       next_stripe.fetch_add(1, std::memory_order_relaxed) % ReaderStripes) +
                   1;
            thread_state.stripe = slot;
        }
        stripe = &reader_stripes[slot - 1].count;
        stripe->fetch_add(1, std::memory_order_seq_cst);
        runtime = active.load(std::memory_order_seq_cst);
    }
    ~Access() noexcept {
        if (stripe)
            stripe->fetch_sub(1, std::memory_order_release);
    }
    Ring *Thread() noexcept {
        if (!runtime)
            return nullptr;
        if (thread_state.generation != runtime->generation) {
            const auto saved_stripe = thread_state.stripe;
            thread_state = {};
            thread_state.stripe = saved_stripe;
            thread_state.generation = runtime->generation;
            const auto index = runtime->next_thread.fetch_add(1, std::memory_order_acq_rel);
            if (index < runtime->config.max_threads)
                thread_state.ring = &runtime->rings[index];
        }
        if (!thread_state.ring)
            runtime->dropped.fetch_add(1, std::memory_order_relaxed);
        return thread_state.ring;
    }
    void Emit(detail::Header &h, const char *text = nullptr, Bytes payload = {}) noexcept {
        auto *ring = Thread();
        if (!ring)
            return;
        if (h.kind != Kind::GpuZone && !h.timestamp) {
            ring->dropped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        const auto text_limit = h.kind == Kind::Log ? std::size_t(256) : MaxEventBytes;
        if (payload.size > MaxEventBytes - (h.kind == Kind::Log ? 256 : 0) ||
            (payload.size && !payload.data)) {
            runtime->oversized.fetch_add(1, std::memory_order_relaxed);
            ring->dropped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        const auto head = ring->head.load(std::memory_order_relaxed);
        if (head - ring->tail.load(std::memory_order_acquire) >= runtime->config.events_per_thread) {
            ring->dropped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        std::size_t length = 0;
        if (text) {
            while (length < text_limit && text[length])
                ++length;
            if (length == text_limit && text[length]) {
                h.flags |= TextTruncated;
                // Never split a valid UTF-8 code point at the truncation boundary.
                while (length && (static_cast<unsigned char>(text[length]) & 0xc0) == 0x80)
                    --length;
            }
        }
        const auto total = length + payload.size;
        if (total) {
            const auto p_head = ring->payload_head.load(std::memory_order_relaxed);
            const auto p_tail = ring->payload_tail.load(std::memory_order_acquire);
            if (p_head - p_tail > runtime->payload_capacity - total) {
                ring->dropped.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            auto write_bytes = [&](std::uint64_t pos, const void *src, std::size_t n) noexcept {
                if (!n)
                    return;
                const auto start = static_cast<std::size_t>(pos & runtime->payload_mask);
                const auto first = std::min(n, runtime->payload_capacity - start);
                std::memcpy(ring->payloads.get() + start, src, first);
                if (first < n)
                    std::memcpy(ring->payloads.get(), static_cast<const std::uint8_t *>(src) + first,
                                n - first);
            };
            write_bytes(p_head, text, length);
            write_bytes(p_head + length, payload.data, payload.size);
            h.payload_offset = p_head;
            ring->payload_head.store(p_head + total, std::memory_order_relaxed);
        }
        h.text_size = static_cast<std::uint16_t>(length);
        h.payload_size = static_cast<std::uint16_t>(payload.size);
        h.sequence = ++thread_state.sequence;
        ring->events[head & runtime->ring_mask] = h;
        ring->head.store(head + 1, std::memory_order_release);
    }
};

detail::Header Point(Runtime &r, Kind k, const Site *site = nullptr) noexcept {
    detail::Header h;
    h.kind = k;
    h.site = site;
    h.timestamp = Clock();
    h.frame = r.frame.load(std::memory_order_relaxed);
    return h;
}
} // namespace

struct Session::Impl {
    std::mutex runtime_mutex;
    std::shared_ptr<Runtime> runtime;
};

Session::Session() : impl_(new Impl()) {}
Session::~Session() {
    Stop();
    delete impl_;
    impl_ = nullptr;
}

bool Session::Start(const Config &config, std::string &error) noexcept {
    auto start_impl = [&]() -> bool {
        error.clear();
        if (!impl_) {
            error = "Session initialization failed";
            return false;
        }
        {
            std::lock_guard<std::mutex> lock(impl_->runtime_mutex);
            if (impl_->runtime && !impl_->runtime->stop.load(std::memory_order_acquire)) {
                error = "Session already started";
                return false;
            }
        }
        if (!config.max_threads || config.max_threads >= UINT32_MAX || config.events_per_thread < 2 ||
            !config.history_frames || (config.live && !config.live_event_capacity) ||
            config.collect_interval_ms > 1000) {
            error = "Invalid collection capacities";
            return false;
        }
        const auto ring_cap = NextPow2(config.events_per_thread);
        if (!ring_cap || ring_cap > SIZE_MAX / sizeof(detail::Header)) {
            error = "Invalid collection capacities";
            return false;
        }
        std::size_t payload_target = config.payload_bytes_per_thread;
        if (!payload_target) {
            const auto scaled =
                config.events_per_thread <= SIZE_MAX / 64 ? config.events_per_thread * 64 : SIZE_MAX;
            payload_target = std::max<std::size_t>(4096, scaled);
        } else if (payload_target < MaxEventBytes) {
            error = "Invalid collection capacities";
            return false;
        }
        const auto payload_cap = NextPow2(payload_target);
        if (!payload_cap) {
            error = "Invalid collection capacities";
            return false;
        }
        const auto event_bytes = ring_cap * sizeof(detail::Header);
        if (event_bytes > SIZE_MAX - payload_cap ||
            config.max_threads > SIZE_MAX / (event_bytes + payload_cap)) {
            error = "Invalid collection capacities";
            return false;
        }
        const auto origin = NowNs();
        if (!origin) {
            error = "Monotonic clock unavailable";
            return false;
        }
        auto r = std::make_shared<Runtime>();
        r->config = config;
        r->origin = origin;
        r->ring_capacity = ring_cap;
        r->ring_mask = ring_cap - 1;
        r->payload_capacity = payload_cap;
        r->payload_mask = payload_cap - 1;
        r->generation = generations.fetch_add(1, std::memory_order_relaxed) + 1;
        r->rings = std::make_unique<Ring[]>(config.max_threads);
        r->collected_heads.resize(config.max_threads);
        for (std::size_t i = 0; i < config.max_threads; ++i) {
            r->rings[i].events = std::make_unique<detail::Header[]>(ring_cap);
            r->rings[i].payloads = std::make_unique<std::uint8_t[]>(payload_cap);
            r->rings[i].metric_time.store(r->origin, std::memory_order_relaxed);
        }
        // Claim single-session ownership before opening any file: a rejected
        // second session must never truncate the active session's output, and
        // producers never see `active` until file creation succeeds.
        if (session_claimed.exchange(true, std::memory_order_acq_rel)) {
            error = "Another CyInsightLib session is active";
            return false;
        }
        if (!r->writer.Open(config.file, r->origin, error)) {
            session_claimed.store(false, std::memory_order_release);
            return false;
        }
        std::shared_ptr<Runtime> previous;
        {
            std::lock_guard<std::mutex> lock(impl_->runtime_mutex);
            previous = std::move(impl_->runtime);
            impl_->runtime = r;
        }
        previous.reset();
        active.store(r.get(), std::memory_order_seq_cst);
        if (config.background_thread) {
            auto *runtime = r.get();
#if CYI_HAS_EXCEPTIONS
            try {
                runtime->worker = std::thread([runtime] {
                    std::unique_lock<std::mutex> lock(runtime->wake_mutex);
                    while (!runtime->stop.load(std::memory_order_acquire)) {
                        lock.unlock();
                        runtime->Collect();
                        lock.lock();
                        runtime->wake_cv.wait_for(
                            lock, std::chrono::milliseconds(std::max(1u, runtime->config.collect_interval_ms)),
                            [runtime] { return runtime->stop.load(std::memory_order_acquire); });
                    }
                });
            } catch (...) {
                Stop();
                std::lock_guard<std::mutex> lock(impl_->runtime_mutex);
                impl_->runtime.reset();
                throw;
            }
#else
            runtime->worker = std::thread([runtime] {
                std::unique_lock<std::mutex> lock(runtime->wake_mutex);
                while (!runtime->stop.load(std::memory_order_acquire)) {
                    lock.unlock();
                    runtime->Collect();
                    lock.lock();
                    runtime->wake_cv.wait_for(
                        lock, std::chrono::milliseconds(std::max(1u, runtime->config.collect_interval_ms)),
                        [runtime] { return runtime->stop.load(std::memory_order_acquire); });
                }
            });
#endif
        }
        return true;
    };
#if CYI_HAS_EXCEPTIONS
    try {
        return start_impl();
    } catch (const std::exception &e) {
        try {
            error = e.what();
        } catch (...) {
        }
        return false;
    } catch (...) {
        return false;
    }
#else
    return start_impl();
#endif
}

void Session::Stop() noexcept {
    if (!impl_)
        return;
    std::shared_ptr<Runtime> r;
    {
        std::lock_guard<std::mutex> lock(impl_->runtime_mutex);
        r = impl_->runtime;
    }
    if (!r)
        return;
    Runtime *expected = r.get();
    if (!active.compare_exchange_strong(expected, nullptr, std::memory_order_seq_cst))
        return;
    // seq_cst gate closes the load/refcount race across every stripe. New calls
    // see null and do not extend this wait. A Scope holds no reference across
    // the measured work.
    for (auto &stripe : reader_stripes) {
        while (stripe.count.load(std::memory_order_seq_cst))
            std::this_thread::yield();
    }
    {
        std::lock_guard<std::mutex> lock(r->wake_mutex);
        r->stop.store(true, std::memory_order_release);
    }
    r->wake_cv.notify_all();
    if (r->worker.joinable())
        r->worker.join();
    r->Collect();
#if CYI_HAS_EXCEPTIONS
    try {
        r->writer.Finish(r->events, r->Losses(), r->oversized.load(std::memory_order_relaxed),
                         detail::RelativeNs(Clock(), r->origin));
        if (!r->writer.Error().empty())
            r->SetError(r->writer.Error().c_str());
    } catch (const std::exception &e) {
        r->SetError(e.what());
    } catch (...) {
        r->SetError("Trace finalization failed");
    }
#else
    r->writer.Finish(r->events, r->Losses(), r->oversized.load(std::memory_order_relaxed),
                     detail::RelativeNs(Clock(), r->origin));
    if (!r->writer.Error().empty())
        r->SetError(r->writer.Error().c_str());
#endif
    session_claimed.store(false, std::memory_order_release);
}

void Session::Pump() noexcept {
    if (!impl_)
        return;
    std::shared_ptr<Runtime> r;
    {
        std::lock_guard<std::mutex> lock(impl_->runtime_mutex);
        r = impl_->runtime;
    }
    if (r && !r->stop.load(std::memory_order_acquire))
        r->Collect();
}

Snapshot Session::Read() const {
    if (!impl_)
        return {};
    std::shared_ptr<Runtime> r;
    {
        std::lock_guard<std::mutex> lock(impl_->runtime_mutex);
        r = impl_->runtime;
    }
    if (!r)
        return {};
    std::lock_guard<std::mutex> lock(r->snapshot_mutex);
    auto result = r->snapshot;
    result.error = r->error.data();
    return result;
}

std::uint64_t NowNs() noexcept {
    LazyErrorGuard guard;
    guard.Save();
    return Clock();
}

Scope::Scope(const Site *s) noexcept : site_(s) {
    if (!s)
        return;
    Access a;
    if (!a.Thread())
        return;
    start_ = Clock();
    if (!start_) {
        a.runtime->dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    generation_ = a.runtime->generation;
    frame_ = a.runtime->frame.load(std::memory_order_relaxed);
    identity_ = ++thread_state.next_scope;
    parent_ = thread_state.scope;
    depth_ = thread_state.depth++;
    thread_state.scope = identity_;
}

Scope::~Scope() noexcept {
    if (!generation_)
        return;
    Access a;
    if (!a.runtime || a.runtime->generation != generation_ || thread_state.generation != generation_)
        return;
    thread_state.depth = depth_;
    thread_state.scope = parent_;
    detail::Header h;
    h.kind = Kind::Scope;
    h.site = site_;
    h.timestamp = start_;
    h.end = Clock();
    if (h.end < start_) {
        a.runtime->dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    h.frame = frame_;
    h.scope = identity_;
    h.parent = parent_;
    h.depth = depth_;
    a.Emit(h);
}

void MetricValue(const Site *site, Kind kind, Number value) noexcept {
    if (!site)
        return;
    Access a;
    if (!a.runtime)
        return;
    auto *ring = a.Thread();
    if (!ring)
        return;
    // The odd transition is a full store/load barrier before reading the clock.
    // No registration, allocation or software lock is introduced here.
    const auto version = ring->metric_version.fetch_add(1, std::memory_order_seq_cst);
    auto h = Point(*a.runtime, kind, site);
    h.value = value;
    h.scope = a.runtime->metric_order.fetch_add(1, std::memory_order_relaxed) + 1;
    a.Emit(h);
    if (h.timestamp)
        ring->metric_time.store(h.timestamp, std::memory_order_release);
    ring->metric_version.store(version + 2, std::memory_order_release);
}

void FrameBegin(std::uint64_t frame) noexcept {
    if (frame == NoFrame)
        return;
    Access a;
    if (!a.runtime)
        return;
    auto h = Point(*a.runtime, Kind::FrameBegin);
    h.frame = frame;
    a.runtime->frame.store(frame, std::memory_order_relaxed);
    a.Emit(h);
}

void FrameEnd() noexcept {
    Access a;
    if (!a.runtime)
        return;
    auto h = Point(*a.runtime, Kind::FrameEnd);
    h.frame = a.runtime->frame.exchange(NoFrame, std::memory_order_relaxed);
    if (h.frame != NoFrame)
        a.Emit(h);
}

void ThreadName(const char *name) noexcept {
    Access a;
    if (!a.runtime)
        return;
    auto h = Point(*a.runtime, Kind::ThreadName);
    a.Emit(h, name);
}

void Mark(const Site *s) noexcept {
    if (!s)
        return;
    Access a;
    if (!a.runtime)
        return;
    auto h = Point(*a.runtime, Kind::Marker, s);
    a.Emit(h);
}

void GpuZone(const Site *s, const GpuQueue *q, std::uint64_t frame, std::uint64_t begin,
             std::uint64_t end) noexcept {
    if (!s || !q)
        return;
    Access a;
    if (!a.runtime)
        return;
    if (end < begin) {
        a.runtime->dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    detail::Header h;
    h.kind = Kind::GpuZone;
    h.site = s;
    h.queue = q;
    h.frame = frame;
    if (q->calibrated) {
        auto convert = [&](std::uint64_t t, std::uint64_t &result) {
            if (t >= q->gpu_origin_ns) {
                const auto d = t - q->gpu_origin_ns;
                if (d > UINT64_MAX - q->cpu_origin_ns)
                    return false;
                result = q->cpu_origin_ns + d;
            } else {
                const auto d = q->gpu_origin_ns - t;
                if (d > q->cpu_origin_ns)
                    return false;
                result = q->cpu_origin_ns - d;
            }
            return true;
        };
        if (!convert(begin, h.timestamp) || !convert(end, h.end) || h.timestamp < a.runtime->origin) {
            a.runtime->dropped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
    } else {
        h.timestamp = begin;
        h.end = end;
        h.flags |= UnalignedGpu;
    }
    a.Emit(h);
}

void Log(const Site *s, Level level, const char *text, const EventType *type, Bytes payload) noexcept {
    if (!s)
        return;
    Access a;
    if (!a.runtime)
        return;
    auto h = Point(*a.runtime, Kind::Log, s);
    h.level = level;
    h.type = type;
    a.Emit(h, text, payload);
}

void Custom(const Site *s, const EventType *type, Bytes payload) noexcept {
    if (!s || !type)
        return;
    Access a;
    if (!a.runtime)
        return;
    auto h = Point(*a.runtime, Kind::Custom, s);
    h.type = type;
    a.Emit(h, nullptr, payload);
}
} // namespace cyi
