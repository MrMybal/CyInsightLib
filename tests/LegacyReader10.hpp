// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
// Frozen copy of the format 1.0 reader (src/TraceReader.cpp at 3f8c9f4), kept
// only to prove that files written in format 1.1 stay readable by 1.0 readers.
// Do not update it with the library.
#pragma once
#include "../src/Format.hpp"
#include <set>

namespace cyi::legacy10 {
namespace {
bool ReadTraceImpl(const std::string &path, TraceVisitor &visitor, TraceSummary &summary, std::string &error,
                   bool recover, const std::function<bool()> &cancelled) {
    using namespace detail;
    auto fail = [&](const char *msg) {
        error = msg;
        return false;
    };
    std::ifstream in(Utf8Path(path), std::ios::binary);
    if (!in)
        return fail("Cannot open .cytrace");
    char magic[8];
    if (!in.read(magic, 8) || std::memcmp(magic, Magic, 8))
        return fail("Unsupported .cytrace signature");
    std::uint8_t header[24];
    if (!in.read(reinterpret_cast<char *>(header), 24))
        return fail("Truncated .cytrace header");
    Cursor h(header, sizeof(header));
    if (h.Get(2) != 1)
        return fail("Unsupported .cytrace major version");
    h.Get(2);
    const auto header_size = h.Get(4);
    summary.origin_ns = h.Get(8);
    if (h.Get(8) || !h.End() || header_size < 32 || header_size > MaxChunk)
        return fail("Invalid .cytrace header");
    in.ignore(static_cast<std::streamsize>(header_size - 32));
    if (in.bad())
        return fail("Trace read failed");
    if (static_cast<std::uint64_t>(in.gcount()) != header_size - 32)
        return fail("Truncated .cytrace header extension");

    std::map<std::uint64_t, SiteInfo> sites;
    std::set<std::uint64_t> types, queues;
    std::set<std::pair<std::string, std::uint32_t>> type_keys;
    std::map<std::uint32_t, std::uint64_t> sequences;
    Buffer body;
    std::uint8_t prefix[8];

    auto partial = [&]() {
        if (in.bad())
            return fail("Trace read failed");
        if (!recover)
            return fail("Incomplete .cytrace");
        summary.warning = "Incomplete capture: only complete chunks recovered";
        return true;
    };
    for (;;) {
        if (cancelled && cancelled())
            return fail("Analysis cancelled");
        in.read(reinterpret_cast<char *>(prefix), 8);
        if (in.gcount() != 8)
            return partial();
        Cursor p(prefix, sizeof(prefix));
        const auto length = p.Get(4), crc = p.Get(4);
        if (length < 4 || length > MaxChunk)
            return fail("Invalid .cytrace chunk length");
        body.resize(static_cast<std::size_t>(length));
        in.read(reinterpret_cast<char *>(body.data()), static_cast<std::streamsize>(length));
        if (static_cast<std::uint64_t>(in.gcount()) != length)
            return partial();
        if (Crc(body.data(), body.size()) != crc)
            return fail("Corrupt .cytrace chunk (CRC mismatch)");
        Cursor c(body);
        const auto kind = static_cast<Chunk>(c.Get(2));
        const auto flags = c.Get(2);
        if (flags)
            continue; // a future chunk with unsupported semantics
        if (kind == Chunk::Site) {
            SiteInfo s;
            s.id = c.Get(8);
            s.name = c.Text();
            s.file = c.Text();
            s.line = static_cast<std::uint32_t>(c.Get(4));
            s.unit = c.Text();
            const auto n = c.Get(1);
            if (!c.End())
                return fail(c.Error());
            if (!s.id || n > 2 || sites.count(s.id))
                return fail("Invalid site definition");
            s.numeric = static_cast<NumericType>(n);
            sites.emplace(s.id, s);
            visitor.Site(s);
        } else if (kind == Chunk::Type) {
            TypeInfo t;
            t.id = c.Get(8);
            t.stable_id = c.Text();
            t.version = static_cast<std::uint32_t>(c.Get(4));
            t.encoding = c.Text();
            t.schema = c.Text();
            if (!c.End())
                return fail(c.Error());
            if (!t.id || t.stable_id.empty() || t.encoding.empty() || !types.insert(t.id).second ||
                !type_keys.emplace(t.stable_id, t.version).second)
                return fail("Invalid custom type definition");
            visitor.Type(t);
        } else if (kind == Chunk::Queue) {
            QueueInfo q;
            q.id = c.Get(8);
            q.name = c.Text();
            const auto cal = c.Get(1);
            q.gpu_origin_ns = c.Get(8);
            q.cpu_origin_ns = c.Get(8);
            if (!c.End())
                return fail(c.Error());
            if (!q.id || cal > 1 || !queues.insert(q.id).second)
                return fail("Invalid GPU queue definition");
            q.calibrated = cal != 0;
            visitor.Queue(q);
        } else if (kind == Chunk::Event) {
            TraceEvent e;
            const auto k = c.Get(2);
            e.kind = static_cast<Kind>(k);
            e.flags = static_cast<std::uint16_t>(c.Get(2));
            e.thread = static_cast<std::uint32_t>(c.Get(4));
            e.sequence = c.Get(8);
            e.site = c.Get(8);
            e.type = c.Get(8);
            e.queue = c.Get(8);
            e.timestamp_ns = c.Get(8);
            e.end_ns = c.Get(8);
            e.frame = c.Get(8);
            e.scope = c.Get(8);
            e.parent = c.Get(8);
            e.depth = static_cast<std::uint32_t>(c.Get(4));
            const auto level = c.Get(1), number = c.Get(1);
            const auto reserved = c.Get(2);
            e.value.bits = c.Get(8);
            e.text = c.Text();
            const auto n = c.Get(4);
            e.payload = c.Bytes(static_cast<std::size_t>(n));
            if (!c.End())
                return fail(c.Error());
            if (!k || !e.thread || !e.sequence || e.sequence <= sequences[e.thread] || level > 4 ||
                number > 2 || reserved || (e.site && !sites.count(e.site)) ||
                (e.type && !types.count(e.type)) || (e.queue && !queues.count(e.queue)))
                return fail("Invalid event reference or ordering");
            sequences[e.thread] = e.sequence;
            e.level = static_cast<Level>(level);
            e.value.type = static_cast<NumericType>(number);
            if ((e.kind == Kind::Scope || e.kind == Kind::GpuZone) && e.end_ns < e.timestamp_ns)
                return fail("Invalid scope duration");
            if ((e.kind == Kind::Scope || e.kind == Kind::Marker || e.kind == Kind::Log ||
                 e.kind == Kind::Custom || e.kind == Kind::Value || e.kind == Kind::CounterAdd ||
                 e.kind == Kind::CounterSet || e.kind == Kind::GpuZone) &&
                !e.site)
                return fail("Missing event site");
            if (e.kind == Kind::Custom && !e.type)
                return fail("Missing custom event type");
            if (e.kind == Kind::GpuZone && !e.queue)
                return fail("Missing GPU queue");
            if (e.site &&
                (e.kind == Kind::Value || e.kind == Kind::CounterAdd || e.kind == Kind::CounterSet) &&
                sites.at(e.site).numeric != e.value.type)
                return fail("Metric type mismatch");
            ++summary.events;
            visitor.Event(e);
        } else if (kind == Chunk::End) {
            const auto count = c.Get(8);
            summary.dropped = c.Get(8);
            summary.oversized = c.Get(8);
            summary.end_ns = c.Get(8);
            if (!c.End())
                return fail(c.Error());
            if (count != summary.events || in.peek() != std::char_traits<char>::eof())
                return fail("Inconsistent .cytrace completion");
            summary.complete = true;
            return true;
        }
        // Unknown chunks carry their own size and checksum; no plugin is needed.
    }
}
} // namespace

inline bool ReadTrace(const std::string &path, TraceVisitor &visitor, TraceSummary &summary, std::string &error,
                      bool recover = true, const std::function<bool()> &cancelled = {}) {
    summary = {};
    error.clear();
#if CYI_HAS_EXCEPTIONS
    try {
        return ReadTraceImpl(path, visitor, summary, error, recover, cancelled);
    } catch (const std::exception &e) {
        error = e.what();
        return false;
    }
#else
    return ReadTraceImpl(path, visitor, summary, error, recover, cancelled);
#endif
}
} // namespace cyi::legacy10
