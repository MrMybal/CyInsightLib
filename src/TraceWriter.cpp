// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include "Format.hpp"

namespace cyi::detail {
namespace {
const char *Text(const char *s) noexcept { return s ? s : ""; }
bool NeedsSite(Kind k) noexcept {
    return k == Kind::Scope || k == Kind::Marker || k == Kind::Log || k == Kind::Custom ||
           k == Kind::Value || k == Kind::CounterAdd || k == Kind::CounterSet || k == Kind::GpuZone;
}
bool IsMetricKind(Kind k) noexcept {
    return k == Kind::Value || k == Kind::CounterAdd || k == Kind::CounterSet;
}
} // namespace

bool Writer::Open(const std::string &path, std::uint64_t origin, std::string &error) {
    origin_ = origin;
    enabled_ = !path.empty();
    dirty_ = false;
    error_.clear();
    if (!enabled_)
        return true;
    out_.open(Utf8Path(path), std::ios::binary | std::ios::trunc);
    if (!out_) {
        enabled_ = false;
        error = "Cannot create trace file";
        return false;
    }
    out_.write(Magic, 8);
    meta_buf_.clear();
    U16(meta_buf_, 1);
    U16(meta_buf_, 0);
    U32(meta_buf_, 32);
    U64(meta_buf_, origin);
    U64(meta_buf_, 0);
    out_.write(reinterpret_cast<const char *>(meta_buf_.data()), static_cast<std::streamsize>(meta_buf_.size()));
    dirty_ = true;
    Flush();
    if (!error_.empty()) {
        out_.close();
        error = error_;
        return false;
    }
    return true;
}
bool Writer::Write(Chunk kind, const Buffer &payload, std::string &error) {
    if (payload.size() > MaxChunk - 4) {
        error = "Trace chunk exceeds format limit";
        return false;
    }
    if (!enabled_)
        return true;
    chunk_buf_.clear();
    chunk_buf_.reserve(payload.size() + 4);
    U16(chunk_buf_, static_cast<std::uint16_t>(kind));
    U16(chunk_buf_, 0);
    chunk_buf_.insert(chunk_buf_.end(), payload.begin(), payload.end());
    std::uint8_t prefix[8];
    const auto len = static_cast<std::uint32_t>(chunk_buf_.size());
    const auto crc = Crc(chunk_buf_.data(), chunk_buf_.size());
    for (unsigned i = 0; i < 4; ++i) {
        prefix[i] = static_cast<std::uint8_t>(len >> (i * 8));
        prefix[4 + i] = static_cast<std::uint8_t>(crc >> (i * 8));
    }
    out_.write(reinterpret_cast<const char *>(prefix), 8);
    out_.write(reinterpret_cast<const char *>(chunk_buf_.data()),
               static_cast<std::streamsize>(chunk_buf_.size()));
    dirty_ = true;
    if (!out_) {
        enabled_ = false;
        error_ = "Trace write failed; live collection continues";
    }
    return true;
}
bool Writer::SiteId(const Site *s, std::uint64_t &out_id, std::string &error) {
    if (!s) {
        out_id = 0;
        return true;
    }
    auto found = site_ids_.find(s);
    if (found != site_ids_.end()) {
        out_id = found->second;
        return true;
    }
    SiteInfo v;
    v.name = Text(s->name);
    v.file = Text(s->file);
    v.line = s->line;
    v.unit = Text(s->unit);
    v.numeric = s->numeric;
    SiteKey key{v.name, v.file, v.line, v.unit, static_cast<std::uint8_t>(v.numeric)};
    auto existing = site_keys_.find(key);
    if (existing != site_keys_.end()) {
        site_ids_.emplace(s, existing->second);
        out_id = existing->second;
        return true;
    }
    v.id = sites_.size() + 1;
    meta_buf_.clear();
    U64(meta_buf_, v.id);
    if (!String(meta_buf_, v.name, error) || !String(meta_buf_, v.file, error))
        return false;
    U32(meta_buf_, v.line);
    if (!String(meta_buf_, v.unit, error))
        return false;
    U8(meta_buf_, static_cast<std::uint8_t>(v.numeric));
    if (!Write(Chunk::Site, meta_buf_, error))
        return false;
    sites_.emplace(v.id, v);
    site_keys_.emplace(std::move(key), v.id);
    site_ids_.emplace(s, v.id);
    out_id = v.id;
    return true;
}
bool Writer::TypeId(const EventType *t, std::uint64_t &out_id, std::string &error) {
    if (!t) {
        out_id = 0;
        return true;
    }
    auto found = type_ids_.find(t);
    if (found != type_ids_.end()) {
        out_id = found->second;
        return true;
    }
    TypeInfo v;
    v.stable_id = Text(t->id);
    v.version = t->version;
    v.encoding = Text(t->encoding);
    v.schema = Text(t->schema);
    if (v.stable_id.empty() || v.encoding.empty()) {
        error = "Custom event type requires identity and encoding";
        return false;
    }
    auto key = std::make_pair(v.stable_id, v.version);
    auto previous = types_.find(key);
    if (previous != types_.end()) {
        if (previous->second.encoding != v.encoding || previous->second.schema != v.schema) {
            error = "Conflicting custom event schemas for the same identity and version";
            return false;
        }
        type_ids_.emplace(t, previous->second.id);
        out_id = previous->second.id;
        return true;
    }
    v.id = types_.size() + 1;
    meta_buf_.clear();
    U64(meta_buf_, v.id);
    if (!String(meta_buf_, v.stable_id, error))
        return false;
    U32(meta_buf_, v.version);
    if (!String(meta_buf_, v.encoding, error) || !String(meta_buf_, v.schema, error))
        return false;
    if (!Write(Chunk::Type, meta_buf_, error))
        return false;
    types_.emplace(std::move(key), v);
    type_ids_.emplace(t, v.id);
    out_id = v.id;
    return true;
}
bool Writer::QueueId(const GpuQueue *q, std::uint64_t &out_id, std::string &error) {
    if (!q) {
        out_id = 0;
        return true;
    }
    auto found = queue_ids_.find(q);
    if (found != queue_ids_.end()) {
        out_id = found->second;
        return true;
    }
    const auto id = queue_ids_.size() + 1;
    meta_buf_.clear();
    U64(meta_buf_, id);
    if (!String(meta_buf_, Text(q->name), error))
        return false;
    U8(meta_buf_, q->calibrated ? 1 : 0);
    U64(meta_buf_, q->gpu_origin_ns);
    U64(meta_buf_, q->cpu_origin_ns);
    if (!Write(Chunk::Queue, meta_buf_, error))
        return false;
    queue_ids_.emplace(q, id);
    out_id = id;
    return true;
}
bool Writer::Convert(const Header &h, const std::uint8_t *bytes, std::uint32_t thread, TraceEvent &e,
                     std::string &error) {
    if (NeedsSite(h.kind) && !h.site) {
        error = "Missing event site";
        return false;
    }
    if (h.kind == Kind::Custom && !h.type) {
        error = "Missing custom event type";
        return false;
    }
    if (h.kind == Kind::GpuZone && !h.queue) {
        error = "Missing GPU queue";
        return false;
    }
    if (IsMetricKind(h.kind) && h.site && h.site->numeric != h.value.type) {
        error = "Metric type mismatch";
        return false;
    }
    std::uint64_t site_id = 0, type_id = 0, queue_id = 0;
    if (!SiteId(h.site, site_id, error) || !TypeId(h.type, type_id, error) ||
        !QueueId(h.queue, queue_id, error))
        return false;
    e.kind = h.kind;
    e.flags = h.flags;
    e.thread = thread;
    e.sequence = h.sequence;
    e.site = site_id;
    e.type = type_id;
    e.queue = queue_id;
    if (h.queue && !h.queue->calibrated) {
        e.timestamp_ns = h.timestamp;
        e.end_ns = h.end;
    } else {
        e.timestamp_ns = RelativeNs(h.timestamp, origin_);
        e.end_ns = RelativeNs(h.end, origin_);
    }
    e.frame = h.frame;
    e.scope = h.scope;
    e.parent = h.parent;
    e.depth = h.depth;
    e.level = h.level;
    e.value = h.value;
    if (h.text_size)
        e.text.assign(reinterpret_cast<const char *>(bytes), h.text_size);
    else
        e.text.clear();
    if (h.payload_size)
        e.payload.assign(bytes + h.text_size, bytes + h.text_size + h.payload_size);
    else
        e.payload.clear();
    return true;
}
bool Writer::Event(const TraceEvent &e, std::string &error) {
    if (!enabled_)
        return true;
    record_buf_.clear();
    record_buf_.reserve(128 + e.text.size() + e.payload.size());
    U16(record_buf_, static_cast<std::uint16_t>(e.kind));
    U16(record_buf_, e.flags);
    U32(record_buf_, e.thread);
    U64(record_buf_, e.sequence);
    U64(record_buf_, e.site);
    U64(record_buf_, e.type);
    U64(record_buf_, e.queue);
    U64(record_buf_, e.timestamp_ns);
    U64(record_buf_, e.end_ns);
    U64(record_buf_, e.frame);
    U64(record_buf_, e.scope);
    U64(record_buf_, e.parent);
    U32(record_buf_, e.depth);
    U8(record_buf_, static_cast<std::uint8_t>(e.level));
    U8(record_buf_, static_cast<std::uint8_t>(e.value.type));
    U16(record_buf_, 0);
    U64(record_buf_, e.value.bits);
    if (!String(record_buf_, e.text, error))
        return false;
    U32(record_buf_, static_cast<std::uint32_t>(e.payload.size()));
    record_buf_.insert(record_buf_.end(), e.payload.begin(), e.payload.end());
    return Write(Chunk::Event, record_buf_, error);
}
void Writer::Finish(std::uint64_t events, std::uint64_t dropped, std::uint64_t oversized, std::uint64_t end) {
    record_buf_.clear();
    U64(record_buf_, events);
    U64(record_buf_, dropped);
    U64(record_buf_, oversized);
    U64(record_buf_, end);
    std::string ignored;
    Write(Chunk::End, record_buf_, ignored);
    Flush();
    if (out_.is_open()) {
        out_.close();
        if (!out_ && error_.empty())
            error_ = "Cannot close trace file";
    }
}
void Writer::Flush() {
    if (enabled_ && dirty_) {
        out_.flush();
        dirty_ = false;
        if (!out_) {
            enabled_ = false;
            error_ = "Trace flush failed; live collection continues";
        }
    }
}
} // namespace cyi::detail
