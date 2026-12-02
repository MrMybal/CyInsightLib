---
id: logs
title: Logs and custom types
description: Attach categories, severity and structured payloads to messages.
section: Guides
order: 3
revision: 1
parent: welcome
---

## Describe your data {#custom}

```cpp
CYI_TYPE_DEFINE(AssetError, "com.myapp.asset-error", 1, "application/json",
                R"({"type":"object","properties":{"asset":{"type":"string"}}})");
void ReportAssetError() {
    const char details[] = R"({"asset":"textures/brick","code":404})";
    CYI_LOG_DATA(Warning, "Assets", "Optional texture unavailable", AssetError,
                 cyi::Bytes{details, sizeof(details) - 1});
    CYI_EVENT_DATA("Asset result", AssetError,
                   cyi::Bytes{details, sizeof(details) - 1});
}
```

The stable type ID and version describe your format; `encoding` and `schema`
are opaque strings. Use JSON, text or your own portable binary representation.
The application serializes data before emission. No serializer is imposed and
embedded zero bytes are retained. Do not copy raw C++ objects with pointers or
padding as a portable representation.

The collector discovers types without producer registration. Definitions with
the same ID and version must agree on encoding/schema; conflicting definitions
cause a collection error and declared loss. A log's readable message stays
separate from its structured payload. Levels are `Trace`, `Debug`, `Info`,
`Warning` and `Error`; `CYI_LOG` emits a plain message and category.

Custom events carry at most 1024 payload bytes. Logs carry up to 256 message
bytes and 768 structured bytes. Long messages are flagged and truncated at a
UTF-8 boundary. Oversized binary payloads are rejected entirely. Thread names
accept up to 1024 bytes. These bounds keep copy work finite and emission allocation-free.

Manually supplied `Site`, `EventType` and `GpuQueue` descriptions and their strings
must remain immutable and alive until `Stop()` returns. Macro descriptions are
static. Stop and drain the session before unloading a module that owns them.
