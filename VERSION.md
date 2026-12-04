# CyInsightLib 0.1.1

Source distribution. The library version is 0.1.1; build the C++ targets from source.

## New in 0.1.1

- Runtime-created, deduplicated sites for script functions and generated code.
- Explicit `ScopeBegin` / `ScopeEnd` scopes outside lexical C++ blocks.
- Logical tracks for coroutines and fibers, with suspension times and scope-error diagnostics.
- Trace format 1.1 and a mini script VM example in `examples/ScriptVm.cpp`.

Create dynamic sites and tracks during setup: those preparation APIs may allocate
or lock. Scope emission keeps its allocation-free, lock-free path. Rebuild all
modules against the same headers and runtime; binary ABI compatibility is not
promised. The reader still accepts format 1.0; older readers skip 1.1 extensions
and do not display the new track/suspension data.

## Contents

- C++17 instrumentation, extensible traces and live statistics.
- One runtime across the application and libraries; a headers-only target for disabled tracing.
- GitHub integration guide, two-module example and bilingual manual generated with CyDoc 0.2.0.

## Limitations

- macOS has not been built or run. Android executables have not been validated on a device.
- GPU queries and calibration belong to the caller; the example uses synthetic timestamps.
- One session per runtime/process; compatible module ABIs required. Keep the runtime loaded for the entire recording.
- Reported problems are tracked in the GitHub issue list.

[Issues](https://github.com/MrMybal/CyInsightLib/issues) · [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE)
