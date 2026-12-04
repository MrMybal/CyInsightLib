// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include "Format.hpp"
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <new>
#include <queue>
#include <set>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_set>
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

#if defined(_MSC_VER) && !defined(__clang__)
#define CYI_INLINE __forceinline
#define CYI_COLD __declspec(noinline)
#else
#define CYI_INLINE inline __attribute__((always_inline))
#define CYI_COLD __attribute__((noinline, cold))
#endif

namespace cyi {
namespace detail {
// Verified open-scope slot: identity for end checks, track suspension at begin.
struct OpenSlot {
    std::uint64_t identity, suspended;
};
} // namespace detail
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
    std::uint32_t tag = 0; // thread context tag for scope ownership checks
    // Producer-only: identities of open scopes on this thread, by depth.
    alignas(64) detail::OpenSlot open[VerifiedScopeDepth]{};
};

// Process-wide registry of runtime-created sites. Never destroyed: a Site it
// returns stays valid for the life of the process, across sessions.
struct SiteRecord {
    Site site;
    const char *category;
};
struct SiteRegistry {
    std::mutex mutex;
    std::unordered_set<std::string> strings; // interned, node addresses are stable
    std::unordered_map<std::string, const SiteRecord *> by_key;
    std::unordered_map<const Site *, const char *> categories;
    std::deque<SiteRecord> records; // push_back keeps element addresses
    std::size_t limit = DefaultDynamicSiteLimit;
    std::atomic<std::uint64_t> count{0}, bytes{0}, rejected{0};
};
std::atomic<SiteRegistry *> registry_instance{nullptr};
SiteRegistry *Registry() noexcept {
    static SiteRegistry *const instance = [] {
        auto *r = new (std::nothrow) SiteRegistry();
        registry_instance.store(r, std::memory_order_release);
        return r;
    }();
    return instance;
}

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
    // Keys start with the file track ID (0 = system thread scopes).
    using ScopeKey = std::tuple<std::uint64_t, std::uint64_t, std::uint32_t>; // track, site, thread
    std::map<ScopeKey, ScopeStats> latest;
    std::map<std::tuple<std::uint64_t, std::uint64_t, std::uint64_t, std::uint32_t>, ScopeStats>
        frame_scopes; // frame, track, site, thread
    std::map<std::uint64_t, TrackStats> tracks;
    // Destroyed tracks: in-flight events may still arrive during the next pass.
    std::map<std::uint64_t, std::uint64_t> retiring; // file track ID -> collection pass
    std::deque<ScopeErrorInfo> recent_errors;
    std::uint64_t scope_errors = 0, retired_tracks = 0, pass = 0;
    std::uint64_t last_pub_dynamic = 0, last_pub_rejected = 0;
    static constexpr std::size_t RecentErrors = 32;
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
    static std::uint64_t SaturatingAdd(std::uint64_t a, std::uint64_t b) noexcept {
        return b > UINT64_MAX - a ? UINT64_MAX : a + b;
    }
    static void Merge(ScopeStats &into, const ScopeStats &from) {
        if (!into.count) {
            into = from;
            return;
        }
        into.count = SaturatingAdd(into.count, from.count);
        into.total_ns = SaturatingAdd(into.total_ns, from.total_ns);
        into.suspended_total_ns = SaturatingAdd(into.suspended_total_ns, from.suspended_total_ns);
        into.min_ns = std::min(into.min_ns, from.min_ns);
        into.max_ns = std::max(into.max_ns, from.max_ns);
        into.last_ns = from.last_ns;
        into.suspended_last_ns = from.suspended_last_ns;
        into.thread = from.thread;
        into.frame = from.frame;
    }
    std::uint64_t LiveTrack(std::uint64_t id) const noexcept {
        return id && retiring.count(id) ? RetiredTracks : id;
    }
    void TrackDefined(std::uint64_t id) {
        if (!config.live || !id || retiring.count(id))
            return;
        auto &t = tracks[id];
        if (!t.track) {
            t.track = id;
            if (const auto *info = writer.FindTrack(id))
                t.name = info->name;
            live_dirty = true;
        }
    }
    void Live(const TraceEvent &e) {
        if (!config.live)
            return;
        if (e.kind == Kind::Scope || e.kind == Kind::GpuZone) {
            const auto sit = writer.Sites().find(e.site);
            if (sit == writer.Sites().end())
                return;
            const auto &site = sit->second;
            const auto track = LiveTrack(e.track);
            // A logical track scope may end on any thread: aggregate per track.
            const auto thread = track ? 0u : e.thread;
            auto accumulate = [&](ScopeStats &s) {
                if (s.count == 0) {
                    s.site = e.site;
                    s.track = track;
                    s.name = site.name;
                    s.file = site.file;
                    s.line = site.line;
                    s.category = site.category;
                }
                s.thread = e.thread;
                s.frame = e.frame;
                const auto duration = e.end_ns - e.timestamp_ns;
                ++s.count;
                s.last_ns = duration;
                s.total_ns = SaturatingAdd(s.total_ns, duration);
                s.min_ns = std::min(s.min_ns, duration);
                s.max_ns = std::max(s.max_ns, duration);
                s.suspended_last_ns = e.suspended_ns;
                s.suspended_total_ns = SaturatingAdd(s.suspended_total_ns, e.suspended_ns);
            };
            accumulate(latest[ScopeKey{track, e.site, thread}]);
            if (e.frame != NoFrame) {
                if (frames.empty() || e.frame >= frames.begin()->first)
                    accumulate(frame_scopes[{e.frame, track, e.site, thread}]);
                else
                    ++history_misses;
            }
            live_dirty = true;
        } else if (e.kind == Kind::TrackRun) {
            if (LiveTrack(e.track) == RetiredTracks)
                return;
            TrackDefined(e.track);
            auto &t = tracks[e.track];
            t.thread = e.thread;
            ++t.runs;
            t.run_total_ns = SaturatingAdd(t.run_total_ns, e.end_ns - e.timestamp_ns);
            t.suspended_total_ns = SaturatingAdd(t.suspended_total_ns, e.suspended_ns);
            t.last_run_end_ns = e.end_ns;
            live_dirty = true;
        } else if (e.kind == Kind::ScopeError) {
            ++scope_errors;
            ScopeErrorInfo info;
            info.code = e.ErrorCode();
            info.count = e.ErrorCount();
            info.site = e.site;
            info.track = LiveTrack(e.track);
            info.thread = e.thread;
            info.timestamp_ns = e.timestamp_ns;
            info.message = e.text;
            recent_errors.push_front(std::move(info));
            if (recent_errors.size() > RecentErrors)
                recent_errors.pop_back();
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
        const auto *registry = registry_instance.load(std::memory_order_acquire);
        const auto cur_dynamic = registry ? registry->count.load(std::memory_order_relaxed) : 0;
        const auto cur_rejected = registry ? registry->rejected.load(std::memory_order_relaxed) : 0;
        const bool counters_changed = events != last_pub_events || cur_dropped != last_pub_dropped ||
                                      cur_dynamic != last_pub_dynamic || cur_rejected != last_pub_rejected ||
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
        next.tracks.reserve(tracks.size());
        for (const auto &v : tracks)
            next.tracks.push_back(v.second);
        next.recent_scope_errors.assign(recent_errors.begin(), recent_errors.end());
        next.scope_errors = scope_errors;
        next.retired_tracks = retired_tracks;
        next.dynamic_sites = cur_dynamic;
        next.dynamic_site_bytes = registry ? registry->bytes.load(std::memory_order_relaxed) : 0;
        next.rejected_sites = cur_rejected;
        last_pub_dynamic = cur_dynamic;
        last_pub_rejected = cur_rejected;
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
    void CopyPayload(const Ring &ring, const detail::Header &raw, std::uint8_t *out) const noexcept {
        const auto total = static_cast<std::size_t>(raw.text_size) + static_cast<std::size_t>(raw.payload_size);
        if (!total || total > MaxEventBytes)
            return;
        const auto start = static_cast<std::size_t>(raw.payload_offset & payload_mask);
        const auto first = std::min(total, payload_capacity - start);
        std::memcpy(out, ring.payloads.get() + start, first);
        if (first < total)
            std::memcpy(out + first, ring.payloads.get(), total - first);
    }
    // A track can be resumed on another thread: its definition may sit in a
    // ring not drained yet. It was published before any later event of the
    // track (ownership handoff), so a scan of the published records finds it.
    void ResolveTrack(std::uint64_t serial) {
        const auto count =
            std::min<std::uint64_t>(next_thread.load(std::memory_order_acquire), config.max_threads);
        std::uint8_t text[MaxEventBytes];
        for (std::size_t i = 0; i < count; ++i) {
            const auto &ring = rings[i];
            const auto head = ring.head.load(std::memory_order_acquire);
            for (auto t = ring.tail.load(std::memory_order_relaxed); t < head; ++t) {
                const auto &raw = ring.events[t & ring_mask];
                if (raw.kind != detail::TrackDefineKind || raw.track != serial)
                    continue;
                CopyPayload(ring, raw, text);
                scratch_error.clear();
                if (writer.DefineTrack(serial, std::string(reinterpret_cast<const char *>(text), raw.text_size),
                                       scratch_error))
                    TrackDefined(writer.TrackId(serial));
                else
                    SetError(scratch_error.c_str());
                return;
            }
        }
    }
    void RetireTrack(std::uint64_t serial) {
        if (!writer.TrackId(serial))
            ResolveTrack(serial);
        const auto id = writer.TrackId(serial);
        if (!id || retiring.count(id))
            return;
        retiring.emplace(id, pass);
        ++retired_tracks;
        tracks.erase(id);
        // Keep cumulative statistics of destroyed tracks in one bounded bucket.
        auto it = latest.lower_bound(ScopeKey{id, 0, 0});
        while (it != latest.end() && std::get<0>(it->first) == id) {
            Merge(latest[ScopeKey{RetiredTracks, std::get<1>(it->first), 0}], it->second);
            latest[ScopeKey{RetiredTracks, std::get<1>(it->first), 0}].track = RetiredTracks;
            it = latest.erase(it);
        }
        live_dirty = true;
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
                bool ok = total <= MaxEventBytes;
                if (ok && raw.kind == detail::TrackDefineKind) {
                    ok = writer.DefineTrack(raw.track,
                                            std::string(reinterpret_cast<const char *>(payload_tmp), raw.text_size),
                                            scratch_error);
                    if (ok)
                        TrackDefined(writer.TrackId(raw.track));
                } else if (ok && raw.kind == detail::TrackDestroyedKind) {
                    RetireTrack(raw.track);
                } else if (ok) {
                    if (raw.track && !writer.TrackId(raw.track))
                        ResolveTrack(raw.track);
                    ok = writer.Convert(raw, payload_tmp, static_cast<std::uint32_t>(i + 1), scratch_event,
                                        scratch_error) &&
                         writer.Event(scratch_event, scratch_error);
                    if (ok) {
                        ++events;
                        Live(scratch_event);
                    }
                }
                if (!ok) {
                    dropped.fetch_add(1, std::memory_order_relaxed);
                    SetError(scratch_error.empty() ? "Invalid event record" : scratch_error.c_str());
                }
                if (total)
                    ring.payload_tail.store(raw.payload_offset + total, std::memory_order_release);
                ++tail;
                ring.tail.store(tail, std::memory_order_release);
            }
        }
        // Two passes after a track's destruction notice, every event it emitted
        // has been drained: forget it so memory follows the live tracks only.
        ++pass;
        for (auto it = retiring.begin(); it != retiring.end();) {
            if (pass - it->second >= 2) {
                writer.ForgetTrack(it->first);
                it = retiring.erase(it);
            } else
                ++it;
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
    Track *track = nullptr; // entered logical track; survives session changes
    std::uint32_t depth = 0, stripe = 0;
};
thread_local ThreadState thread_state;

struct Access {
    LazyErrorGuard errors;
    Runtime *runtime = nullptr;
    std::atomic<std::uint64_t> *stripe = nullptr;
    // Read the TLS address once: with emulated TLS (Android below API 29),
    // every `thread_state` access may otherwise cost a runtime call.
    ThreadState *ts = nullptr;
    Access() noexcept {
        if (!active.load(std::memory_order_relaxed))
            return;
        errors.Save();
        ts = &thread_state;
        auto slot = ts->stripe;
        if (!slot) {
            slot = static_cast<std::uint32_t>(
                       next_stripe.fetch_add(1, std::memory_order_relaxed) % ReaderStripes) +
                   1;
            ts->stripe = slot;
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
        if (ts->generation != runtime->generation) {
            const auto saved_stripe = ts->stripe;
            auto *const saved_track = ts->track;
            *ts = {};
            ts->stripe = saved_stripe;
            ts->track = saved_track;
            ts->generation = runtime->generation;
            const auto index = runtime->next_thread.fetch_add(1, std::memory_order_acq_rel);
            if (index < runtime->config.max_threads)
                ts->ring = &runtime->rings[index];
        }
        if (!ts->ring)
            runtime->dropped.fetch_add(1, std::memory_order_relaxed);
        return ts->ring;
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
        h.sequence = ++ts->sequence;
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

// A logical track. The owning thread (bit pattern in `state`) is the only one
// touching the mutable fields; ownership moves by acquire/release CAS.
class Track {
  public:
    std::atomic<std::uintptr_t> state{0}; // owner key, bit 0 = destruction pending
    std::uint64_t serial = 0;
    std::uint32_t tag = 0, depth = 0;
    std::string name; // immutable after creation
    Track *previous = nullptr; // context the owner returns to on leave
    std::uint64_t generation = 0, scope = 0, next_scope = 0;
    std::uint64_t suspended_total = 0, suspended_since = 0, last_suspension = 0, run_start = 0,
                  run_generation = 0;
    detail::OpenSlot open[VerifiedScopeDepth]{};
};
static_assert(std::atomic<std::uintptr_t>::is_always_lock_free, "Lock-free pointers required");
// Modules built against the previous header allocate cyi::Scope themselves:
// the context tag must fit in former padding.
struct ScopeLayout10 {
    const Site *site;
    std::uint64_t generation, start, frame, identity, parent;
    std::uint32_t depth;
};
static_assert(sizeof(Scope) == sizeof(ScopeLayout10) && alignof(Scope) == alignof(ScopeLayout10),
              "cyi::Scope layout must stay compatible");

namespace {
constexpr std::uint32_t Verified = VerifiedScopeDepth;
std::uintptr_t Owner() noexcept { return reinterpret_cast<std::uintptr_t>(&thread_state); }

// Nesting state of the current context: the entered track, or the thread.
struct Context {
    Track *track = nullptr;
    std::uint64_t *scope = nullptr, *next = nullptr;
    std::uint32_t *depth = nullptr;
    detail::OpenSlot *open = nullptr;
    std::uint32_t tag = 0;
};

// The calling thread owns `t`. Declares the track once per session and starts
// its nesting afresh: scopes left open by a previous session never continue.
CYI_COLD void DefineTrack(Access &a, Track &t) noexcept {
    auto &r = *a.runtime;
    t.generation = r.generation;
    t.scope = t.next_scope = 0;
    t.depth = 0;
    std::memset(static_cast<void *>(t.open), 0, sizeof(t.open));
    t.run_start = r.origin; // already entered when the session started
    t.run_generation = r.generation;
    detail::Header h;
    h.kind = detail::TrackDefineKind;
    h.track = t.serial;
    h.timestamp = r.origin;
    a.Emit(h, t.name.c_str());
}
CYI_INLINE void SyncTrack(Access &a, Track &t) noexcept {
    if (t.generation != a.runtime->generation)
        DefineTrack(a, t);
}

CYI_INLINE Context Current(Access &a, Ring &ring) noexcept {
    Context c;
    auto &ts = *a.ts; // set whenever a.Thread() returned a ring
    if (auto *t = ts.track) {
        SyncTrack(a, *t);
        c.track = t;
        c.scope = &t->scope;
        c.next = &t->next_scope;
        c.depth = &t->depth;
        c.open = t->open;
        c.tag = t->tag;
    } else {
        c.scope = &ts.scope;
        c.next = &ts.next_scope;
        c.depth = &ts.depth;
        c.open = ring.open;
        c.tag = ring.tag;
    }
    return c;
}

CYI_COLD void ReportScopeError(Access &a, ScopeErrorCode code, const Site *site, std::uint64_t track,
                      std::uint64_t identity, std::uint64_t current, std::uint32_t depth, std::uint64_t count,
                      const char *text = nullptr) noexcept {
    auto h = Point(*a.runtime, Kind::ScopeError, site);
    h.track = track;
    h.scope = identity;
    h.parent = current;
    h.depth = depth;
    h.level = Level::Error;
    count = std::min<std::uint64_t>(count, UINT64_MAX >> 16);
    h.value = Number::Unsigned(static_cast<std::uint64_t>(code) | (count << 16));
    a.Emit(h, text);
}

CYI_INLINE bool BeginScope(Access &a, const Site *site, detail::ScopeState &out) noexcept {
    auto *ring = a.Thread();
    if (!ring)
        return false;
    const auto c = Current(a, *ring);
    const auto start = Clock();
    if (!start) {
        a.runtime->dropped.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    out.site = site;
    out.generation = a.runtime->generation;
    out.start = start;
    out.frame = a.runtime->frame.load(std::memory_order_relaxed);
    out.identity = ++*c.next;
    out.parent = *c.scope;
    out.depth = (*c.depth)++;
    out.context = c.tag;
    out.suspended = c.track ? c.track->suspended_total : 0;
    *c.scope = out.identity;
    if (out.depth < Verified)
        c.open[out.depth] = {out.identity, out.suspended};
    return true;
}

// Shared by RAII scopes and explicit tokens. `token` scopes carry their own
// suspension origin; RAII scopes read it from the verified slots of the track.
CYI_INLINE void EndScope(Access &a, const detail::ScopeState &t, bool token) noexcept {
    if (!a.runtime || a.runtime->generation != t.generation)
        return; // opened in a previous session: ignored, as before
    auto *ring = a.Thread();
    if (!ring)
        return;
    const auto c = Current(a, *ring);
    const auto track = c.track ? c.track->serial : 0;
    const auto current = *c.scope;
    if (c.tag != t.context) {
        ReportScopeError(a, ScopeErrorCode::WrongContext, t.site, track, t.identity, current, t.depth, 0);
        return;
    }
    const auto depth = *c.depth;
    std::uint64_t unclosed = 0;
    if (current != t.identity) {
        // Only a verified ancestor may close its open descendants.
        if (t.depth < depth && t.depth < Verified && c.open[t.depth].identity == t.identity)
            unclosed = depth - t.depth - 1;
        else {
            ReportScopeError(a, ScopeErrorCode::EndNotCurrent, t.site, track, t.identity, current, t.depth, 0);
            return;
        }
    }
    detail::Header h;
    h.kind = Kind::Scope;
    h.site = t.site;
    h.timestamp = t.start;
    h.end = Clock();
    auto suspended_at = t.suspended;
    if (c.track && !token) {
        if (t.depth < Verified)
            suspended_at = c.open[t.depth].suspended;
        else
            h.flags |= UnknownSuspension;
    }
    *c.depth = t.depth;
    *c.scope = t.parent;
    for (auto d = t.depth; d < depth && d < Verified; ++d)
        c.open[d].identity = 0;
    if (unclosed)
        ReportScopeError(a, ScopeErrorCode::UnclosedChildren, t.site, track, t.identity, current, t.depth,
                         unclosed);
    if (h.end < h.timestamp) {
        a.runtime->dropped.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    h.frame = t.frame;
    h.scope = t.identity;
    h.parent = t.parent;
    h.depth = t.depth;
    if (c.track) {
        h.track = track;
        const auto total = c.track->suspended_total;
        h.value = Number::Unsigned((h.flags & UnknownSuspension) || total < suspended_at ? 0 : total - suspended_at);
    }
    a.Emit(h);
}

// Called by the thread that obtained exclusive access to a destroyed track.
void FinalizeTrack(Track *t) noexcept {
    {
        Access a;
        if (a.runtime && t->generation == a.runtime->generation && a.Thread()) {
            if (t->depth)
                ReportScopeError(a, ScopeErrorCode::TrackDestroyedOpen, nullptr, t->serial, t->scope, 0, 0, t->depth);
            detail::Header h;
            h.kind = detail::TrackDestroyedKind;
            h.track = t->serial;
            h.timestamp = a.runtime->origin;
            a.Emit(h);
        }
    }
    delete t;
}
void ReleaseTrack(Track *t) noexcept {
    auto expected = Owner();
    if (t->state.compare_exchange_strong(expected, 0, std::memory_order_release, std::memory_order_acquire))
        return;
    if (expected == (Owner() | 1u))
        FinalizeTrack(t); // destroyed by another thread while entered here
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
            r->rings[i].tag = static_cast<std::uint32_t>(i + 1) & 0x7fffffffu;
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
        r->writer.Finish(r->Losses(), r->oversized.load(std::memory_order_relaxed),
                         detail::RelativeNs(Clock(), r->origin));
        if (!r->writer.Error().empty())
            r->SetError(r->writer.Error().c_str());
    } catch (const std::exception &e) {
        r->SetError(e.what());
    } catch (...) {
        r->SetError("Trace finalization failed");
    }
#else
    r->writer.Finish(r->Losses(), r->oversized.load(std::memory_order_relaxed),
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
    detail::ScopeState state;
    if (!BeginScope(a, s, state))
        return;
    generation_ = state.generation;
    start_ = state.start;
    frame_ = state.frame;
    identity_ = state.identity;
    parent_ = state.parent;
    depth_ = state.depth;
    context_ = state.context;
}

Scope::~Scope() noexcept {
    if (!generation_)
        return;
    Access a;
    detail::ScopeState state;
    state.site = site_;
    state.generation = generation_;
    state.start = start_;
    state.frame = frame_;
    state.identity = identity_;
    state.parent = parent_;
    state.depth = depth_;
    state.context = context_;
    EndScope(a, state, false);
}

namespace detail {
const char *DynamicSiteCategory(const Site *s) noexcept {
    auto *registry = registry_instance.load(std::memory_order_acquire);
    if (!s || !registry || !registry->count.load(std::memory_order_acquire))
        return "";
    std::lock_guard<std::mutex> lock(registry->mutex);
    const auto found = registry->categories.find(s);
    return found == registry->categories.end() ? "" : found->second;
}

const Site *MakeSite(const SiteDesc &d) noexcept {
    auto *registry = Registry();
    if (!registry)
        return nullptr;
    auto valid = [](std::string_view v) {
        return v.size() <= MaxSiteText && v.find('\0') == std::string_view::npos;
    };
    if (d.name.empty() || !valid(d.name) || !valid(d.file) || !valid(d.category) || !valid(d.unit) ||
        static_cast<std::uint8_t>(d.numeric) > static_cast<std::uint8_t>(NumericType::Double)) {
        registry->rejected.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    auto make = [&]() -> const Site * {
        // NUL separators are unambiguous: NUL bytes are rejected above.
        std::string key;
        key.reserve(d.category.size() + d.name.size() + d.file.size() + d.unit.size() + 9);
        key.append(d.category).push_back('\0');
        key.append(d.name).push_back('\0');
        key.append(d.file).push_back('\0');
        key.append(d.unit).push_back('\0');
        for (unsigned i = 0; i < 4; ++i)
            key.push_back(static_cast<char>((d.line >> (i * 8)) & 0xffu));
        key.push_back(static_cast<char>(d.numeric));
        std::lock_guard<std::mutex> lock(registry->mutex);
        const auto found = registry->by_key.find(key);
        if (found != registry->by_key.end())
            return &found->second->site;
        if (registry->records.size() >= registry->limit) {
            registry->rejected.fetch_add(1, std::memory_order_relaxed);
            return nullptr;
        }
        std::uint64_t added = sizeof(SiteRecord) + key.size();
        auto intern = [&](std::string_view v) {
            const auto inserted = registry->strings.emplace(v);
            if (inserted.second)
                added += v.size() + 1;
            return inserted.first->c_str();
        };
        const auto *name = intern(d.name);
        const auto *file = intern(d.file);
        const auto *category = intern(d.category);
        const auto *unit = intern(d.unit);
        registry->records.push_back(SiteRecord{Site{name, file, d.line, unit, d.numeric}, category});
        const SiteRecord *record = &registry->records.back();
        registry->by_key.emplace(std::move(key), record);
        if (!d.category.empty())
            registry->categories.emplace(&record->site, category);
        registry->bytes.fetch_add(added, std::memory_order_relaxed);
        registry->count.store(registry->records.size(), std::memory_order_release);
        return &record->site;
    };
#if CYI_HAS_EXCEPTIONS
    try {
        return make();
    } catch (...) {
        registry->rejected.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
#else
    return make();
#endif
}

void SetDynamicSiteLimit(std::size_t sites) noexcept {
    if (auto *registry = Registry()) {
        std::lock_guard<std::mutex> lock(registry->mutex);
        registry->limit = sites;
    }
}

ScopeState ScopeBegin(const Site *site) noexcept {
    ScopeState state;
    if (!site)
        return state;
    Access a;
    BeginScope(a, site, state);
    return state;
}

void ScopeEnd(const ScopeState &token) noexcept {
    if (!token.generation || !token.site)
        return;
    Access a;
    EndScope(a, token, true);
}

Track *TrackCreate(std::string_view name) noexcept {
    static std::atomic<std::uint64_t> serials{0};
    auto *t = new (std::nothrow) Track();
    if (!t)
        return nullptr;
    auto n = std::min(name.size(), MaxTrackName);
    const auto nul = name.find('\0');
    if (nul < n)
        n = nul;
    else if (n < name.size()) // never split a UTF-8 code point
        while (n && (static_cast<unsigned char>(name[n]) & 0xc0) == 0x80)
            --n;
#if CYI_HAS_EXCEPTIONS
    try {
        t->name.assign(name.data(), n);
    } catch (...) {
        delete t;
        return nullptr;
    }
#else
    t->name.assign(name.data(), n);
#endif
    t->serial = serials.fetch_add(1, std::memory_order_relaxed) + 1;
    t->tag = 0x80000000u | static_cast<std::uint32_t>(t->serial & 0x7fffffffu);
    return t;
}

bool TrackEnter(Track *t) noexcept {
    if (!t)
        return false;
    Access a;
    auto *ring = a.runtime ? a.Thread() : nullptr;
    std::uintptr_t expected = 0;
    if (!t->state.compare_exchange_strong(expected, Owner(), std::memory_order_acquire,
                                          std::memory_order_relaxed)) {
        if (ring)
            ReportScopeError(a, ScopeErrorCode::TrackBusy, nullptr, 0, 0, 0, 0, 0, t->name.c_str());
        return false;
    }
    t->previous = thread_state.track;
    thread_state.track = t;
    t->last_suspension = 0;
    if (ring) {
        SyncTrack(a, *t);
        const auto now = Clock();
        if (now && t->suspended_since && now >= t->suspended_since) {
            t->suspended_total += now - t->suspended_since;
            t->last_suspension = now - std::max(t->suspended_since, std::min(now, a.runtime->origin));
        }
        t->run_start = now;
        t->run_generation = now ? a.runtime->generation : 0;
    }
    t->suspended_since = 0;
    return true;
}

void TrackLeave(Track *t) noexcept {
    if (!t)
        return;
    Access a;
    auto *ring = a.runtime ? a.Thread() : nullptr;
    if (thread_state.track != t) {
        if (ring)
            ReportScopeError(a, ScopeErrorCode::TrackNotCurrent, nullptr, 0, 0, 0, 0, 0, t->name.c_str());
        return;
    }
    std::uint64_t now = 0;
    if (ring) {
        SyncTrack(a, *t);
        now = Clock();
        if (now && t->run_generation == a.runtime->generation && now >= t->run_start) {
            detail::Header h;
            h.kind = Kind::TrackRun;
            h.track = t->serial;
            h.timestamp = t->run_start;
            h.end = now;
            h.frame = a.runtime->frame.load(std::memory_order_relaxed);
            h.value = Number::Unsigned(t->last_suspension);
            a.Emit(h);
        }
    }
    t->suspended_since = now; // 0 without a session: the gap is not measured
    t->last_suspension = 0;
    thread_state.track = t->previous;
    t->previous = nullptr;
    ReleaseTrack(t);
}

void TrackDestroy(Track *t) noexcept {
    if (!t)
        return;
    if (t->state.load(std::memory_order_acquire) == Owner()) {
        if (thread_state.track == t)
            detail::TrackLeave(t);
        else {
            // Entered here below another track: unlink it from the resume chain.
            for (auto *p = thread_state.track; p; p = p->previous)
                if (p->previous == t) {
                    p->previous = t->previous;
                    break;
                }
            t->previous = nullptr;
            t->state.store(0, std::memory_order_release);
        }
    }
    // Owned elsewhere: the owner finalizes the track when it leaves it.
    if (t->state.fetch_or(1u, std::memory_order_acq_rel) == 0)
        FinalizeTrack(t);
}
} // namespace detail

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
