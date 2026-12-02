<table width="100%">
  <tr>
    <td width="300" align="left" valign="top">
      <a href="https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.en.md">Integration guide</a><br>
      <a href="https://github.com/MrMybal/CyInsightLib">Repository</a><br><br>
      <sub>README</sub><br>
      <a href="https://github.com/MrMybal/CyInsightLib/blob/main/README.md">English</a> · <a href="https://github.com/MrMybal/CyInsightLib/blob/main/README.fr.md">Français</a>
    </td>
    <td width="400" align="center" valign="middle">
      <strong>CyInsightLib</strong><br><sub>C++17 · CPU · GPU · Logs</sub>
    </td>
    <td width="300" align="right" valign="top">
      <p><sub>Library license</sub><br><a href="https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE"><strong>MIT</strong></a></p>
      <p><sub>Version</sub><br><a href="https://github.com/MrMybal/CyInsightLib/blob/main/VERSION.md"><strong>0.1.0</strong></a><br><strong>SOURCE DISTRIBUTION</strong></p>
      <p><a href="https://github.com/MrMybal/CyInsightLib/archive/refs/heads/main.zip"><strong>Download source</strong></a><br><sub>Windows · Linux · Android</sub></p>
    </td>
  </tr>
</table>

<h1 align="center">CyInsightLib</h1>

An MIT C++17 instrumentation library for your applications and libraries. Add
timing scopes, counters and structured logs, collect readable traces in
CyInsights and display live timing statistics in an editor or development build.

> **SOURCE DISTRIBUTION · 0.1.0**
>
> Build from source and choose instrumentation at compile time. See the
> [version notes and limitations](https://github.com/MrMybal/CyInsightLib/blob/main/VERSION.md).

## One collector for your components

The application fetches one CyInsightLib revision from GitHub. All its libraries
link the same target and a single application-owned session receives their
events. Instrumented DLLs/plugins use one shared runtime. Several processes
can reuse one dependency installation while keeping independent session state.

The [integration guide](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.en.md) shows the actual
GitHub FetchContent recipe, shared-module setup and one central trace switch.
The disabled mode uses headers alone and has no runtime link dependency.
Libraries never create a session or open a file by themselves.

## Features

- Scoped/function timing with RAII, including early exits.
- Signed counters and exact integer/double values over time.
- Frame boundaries, events, thread names and caller-provided GPU durations.
- Categorized severity logs and versioned custom text/JSON/binary payloads.
- Default file collector, bounded buffers and live frame/scope statistics.
- Original implementation: no Unreal code, graphics SDK or external C++ runtime dependency.

---

## Installation

Use the [GitHub integration recipe](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.en.md#fetch-from-github)
in the application's CMake root. CMake needs Git and repository access on the
first configuration. Authenticate private repository access outside source files.
An installed common package is an optional offline workflow, described in the guide.

```cpp
#include <CyInsightLib/Macros.hpp>
void Update() {
    CYI_FUNCTION();
    { CYI_SCOPE("Physics"); /* application work */ }
    CYI_LOG(Info, "Simulation", "Update completed");
}
```

The application manages `cyi::Session` and reads snapshots for its editor/overlay.
Use [the complete guide](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.en.md#let-the-application-control-the-session)
to keep work running when tracing is disabled or fails to start.

## Source, build and required libraries

Requires CMake 3.21+, C++17, and the platform thread implementation. Ninja is
used below. Under Windows use a Visual Studio developer prompt and `clang-cl`
or `cl`; Linux supports Clang/GCC. Android uses NDK Clang. macOS remains unvalidated.

```sh
git clone https://github.com/MrMybal/CyInsightLib.git
cd CyInsightLib
cmake -S . -B build/shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON
cmake --build build/shared
ctest --test-dir build/shared --output-on-failure
cmake --install build/shared --prefix /path/to/deps/cyinsightlib
```

The public targets are `CyInsightLib::CyInsightLib` (runtime),
`CyInsightLib::Headers` (headers alone; macros default to disabled), and
`CyInsightLib::Trace` (streaming file reader). `BUILD_SHARED_LIBS=ON` produces
the common DLL/`.so`; the default runtime build is static. Match the ABI and
runtime settings across modules. No C++ target invokes the documentation tools.

## Manual

A complete English/French manual is generated with **CyDoc 0.2.0**. Download
the repository ZIP, extract it, and open `Documentation/Documentation.html`
with the entire `DocData/` directory beside it. Reading needs no Node.js, server
or network. GitHub's HTML source view does not run the manual; the integration
guide above is directly readable on GitHub.

---

## License

CyInsightLib, its collector, reader, examples and tests use [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE).

| Library · source | License · terms | Use / scope |
|---|---|---|
| CyInsightLib | [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/LICENSE) | C++ instrumentation and trace reader. |
| [CyDoc 0.2.0](https://github.com/MrMybal/CyDoc) | [MIT](https://github.com/MrMybal/CyInsightLib/blob/main/.CyDocBuild/vendor/LICENSE) | Optional manual generator and exported reader; no C++ runtime linkage. |
| marked, PrismJS | [Included notices](https://github.com/MrMybal/CyInsightLib/tree/main/Documentation/DocData/licenses) | Markdown/highlighting generation. |
| esbuild | [Included MIT notice](https://github.com/MrMybal/CyInsightLib/blob/main/Documentation/DocData/licenses/esbuild.txt) | Documentation build tooling. |

Retain the complete notices when distributing the generated manual.

## References

- [Integration guide](https://github.com/MrMybal/CyInsightLib/blob/main/docs/Integration.en.md)
- [Two-library example](https://github.com/MrMybal/CyInsightLib/tree/main/examples/multi_module)
- [File format](https://github.com/MrMybal/CyInsightLib/blob/main/FORMAT.md)
- [Issues](https://github.com/MrMybal/CyInsightLib/issues)
