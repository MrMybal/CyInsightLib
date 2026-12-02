---
id: integration
title: Integrate from GitHub
description: Share one runtime across your application and libraries.
section: Guides
order: 1
revision: 1
parent: welcome
---


Fetch the library once in the application's top-level CMake project. Each of
your libraries links the same target; the application owns the session and sees
all their timings. No private copy of the runtime is built inside each module.

## Fetch from GitHub {#github}

Requirements: CMake 3.21+, Git, a C++17 compiler and access to
[MrMybal/CyInsightLib](https://github.com/MrMybal/CyInsightLib). The repository is private; authenticate Git with
your normal credential manager. Keep credentials out of CMake files and URLs.

Put this block after `project(...)` and before your own `add_subdirectory` calls:

```cmake
include(FetchContent)
FetchContent_Declare(CyInsightLib
    GIT_REPOSITORY https://github.com/MrMybal/CyInsightLib.git
    GIT_TAG fc67532b4e4d4a848820e537b594ccb003ef3895
    GIT_SUBMODULES "")

function(provide_cyinsightlib)
    set(BUILD_SHARED_LIBS ON)
    set(CYINSIGHTLIB_ENABLED ON)
    set(CYINSIGHTLIB_BUILD_TESTS OFF)
    set(CYINSIGHTLIB_BUILD_EXAMPLE OFF)
    set(CYINSIGHTLIB_INSTALL OFF)
    FetchContent_MakeAvailable(CyInsightLib)
endfunction()
provide_cyinsightlib()

option(MYAPP_TRACE "Enable tracing in all application components" OFF)
add_library(MyProjectTrace INTERFACE)
target_link_libraries(MyProjectTrace INTERFACE CyInsightLib::Headers)
if(MYAPP_TRACE)
    target_link_libraries(MyProjectTrace INTERFACE CyInsightLib::CyInsightLib)
else()
    target_compile_definitions(MyProjectTrace INTERFACE CYINSIGHTLIB_ENABLED=0)
endif()
```

This example pins the [integration revision](https://github.com/MrMybal/CyInsightLib/commit/fc67532b4e4d4a848820e537b594ccb003ef3895) rather
than following a moving branch. All consumers use the same revision. The
function scopes `BUILD_SHARED_LIBS` and the library's options so your own
libraries keep their chosen static/shared policy. CMake downloads one checkout
under the build directory and reuses it across components.

The C++ runtime has no Node.js, CyDoc, Unreal or graphics SDK dependency.

## Link every component to the common target {#components}

Continue in the application's CMake file:

```cmake
add_subdirectory(MyLibraryA)
add_subdirectory(MyLibraryB)
add_executable(MyApplication main.cpp)
target_link_libraries(MyApplication PRIVATE MyLibraryA MyLibraryB MyProjectTrace)
```

Inside `MyLibraryA/CMakeLists.txt` (and similarly for B):

```cmake
add_library(MyLibraryA SHARED LibraryA.cpp)
target_link_libraries(MyLibraryA PRIVATE MyProjectTrace)
```

`MyProjectTrace` is a rules target with no binary of its own. `PRIVATE` is enough
for macros in `.cpp` files. Use `PUBLIC` if public inline functions or templates
contain instrumentation (`INTERFACE` for a header-only library), and compile
those headers with one consistent mode to respect the ODR.

An independently packaged library can consume an installed CyInsightLib package.
It must use the same compatible runtime as the application. Public CMake exports
need `find_dependency(CyInsightLib CONFIG)` and must provide any referenced policy
target. An already instrumented binary needs rebuilding to compile its probes out.

## Choose the trace mode centrally {#modes}

```sh
cmake -S . -B build/trace -DCMAKE_BUILD_TYPE=RelWithDebInfo -DMYAPP_TRACE=ON
cmake --build build/trace
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DMYAPP_TRACE=OFF
cmake --build build/release
```

ON links the runtime to each instrumented component. OFF links only
`CyInsightLib::Headers`: macros compile out, arguments are not evaluated and
the application/modules have no runtime link dependency. The simple recipe
still fetches and configures the shared dependency in both builds; it does not
promise a network-free first configuration. Existing caches or the optional
installed-package workflow below support offline builds.

Tracing is independent of optimization. For a multi-config generator, replace
the `if(MYAPP_TRACE)` block with:

```cmake
target_link_libraries(MyProjectTrace INTERFACE
    "$<$<OR:$<CONFIG:Debug>,$<CONFIG:RelWithDebInfo>>:CyInsightLib::CyInsightLib>")
```

Other configurations use Headers alone. Do not define competing mode macros
inside individual libraries. Use compatible compiler, ABI, architecture, standard
library and C/C++ runtime settings throughout one process; on Windows, align
`/MD` or `/MT` and Debug/Release STL settings. Multi-config packages must provide
matching configurations.

## One runtime per process {#runtime}

| Application layout | Runtime choice |
|---|---|
| One executable and static libraries | One common static or shared runtime target. |
| Executable plus instrumented DLLs, plugins or `.so` files | One shared runtime resolved to the same file by every component. |
| Several applications | They can reuse one dependency installation; each process has its own session and buffers. |

Do not embed separate static copies of CyInsightLib into several shared modules.
On Windows, deploy one `CyInsightLib.dll` beside the executable and your module
DLLs. For a runtime built by FetchContent, the application can copy it once:

```cmake
if(WIN32 AND MYAPP_TRACE)
    add_custom_command(TARGET MyApplication POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:CyInsightLib::CyInsightLib>
        $<TARGET_FILE_DIR:MyApplication>)
endif()
```

On Linux, use the application's intended RPATH/RUNPATH or installation paths
so every module resolves the same `libCyInsightLib.so`. Android packages one
runtime `.so` per ABI. A common binary installation can serve several programs;
their deployment must still make a compatible file accessible to their loader.
This library does not share session memory between processes.

## Let the application control the session {#session}

Libraries include `<CyInsightLib/Macros.hpp>` and place `CYI_FUNCTION()`,
`CYI_SCOPE(...)`, counters and logs in their own implementation. They create
no session and open no trace file. Keep macro arguments free of side effects.

The following application skeleton uses your own `ReportTraceError`,
`IsRunning`, `UpdateLibraries`, `DisplayTimings`, `JoinApplicationWorkers` and
`ApplicationResult` functions:

```cpp
#include <CyInsightLib/Macros.hpp>
#if CYINSIGHTLIB_ENABLED
#include <CyInsightLib/CyInsight.hpp>
#endif

int main() {
#if CYINSIGHTLIB_ENABLED
    cyi::Session session;
    cyi::Config config;
    config.file = "capture.cytrace";
    std::string error;
    const bool tracing = session.Start(config, error);
    if (!tracing) ReportTraceError(error);
#endif
    CYI_THREAD_NAME("Main");
    for (std::uint64_t frame = 0; IsRunning(); ++frame) {
        CYI_FRAME_BEGIN(frame);
        UpdateLibraries();
        CYI_FRAME_END();
#if CYINSIGHTLIB_ENABLED
        if (tracing) DisplayTimings(session.Read());
#endif
    }
    JoinApplicationWorkers();
#if CYINSIGHTLIB_ENABLED
    session.Stop();
#endif
    return ApplicationResult();
}
```

Application work runs even if tracing fails to start. Set `config.file` to an
empty string for live statistics only. `Read()` returns the latest collected
snapshot and may allocate; call it from an editor/overlay outside measured work.
Collection is asynchronous by default. With `background_thread=false`, call
`Pump()` explicitly from application control code.

The application serializes Start/Stop/destruction. Finish scopes, join producers
and stop the session before unloading modules that own static site descriptions.
Never manage a session from Windows `DllMain` or a DLL static destructor. Hot
reload and coroutine migration need their own integration.

## Optional common installation and offline use {#offline}

For separately built repositories, create one shared installation from GitHub:

```sh
git clone https://github.com/MrMybal/CyInsightLib.git
cd CyInsightLib
git checkout fc67532b4e4d4a848820e537b594ccb003ef3895
cmake -S . -B build/shared -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=ON
cmake --build build/shared
cmake --install build/shared --prefix /path/to/deps/cyinsightlib
```

Replace the FetchContent block with `find_package(CyInsightLib 0.1.0 CONFIG REQUIRED)`
and point `CMAKE_PREFIX_PATH` at that common installation. Keep the same policy
target and links. Source-based offline builds can use CMake's
`FETCHCONTENT_SOURCE_DIR_CYINSIGHTLIB` override. These are optional alternatives;
the primary integration above uses the GitHub URL directly.

## Run the complete example {#example}

The [two-module example](https://github.com/MrMybal/CyInsightLib/tree/main/examples/multi_module) links an
installed shared package. After the optional install above, from its checkout:

```sh
cmake -S examples/multi_module -B build/modules-on -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/path/to/deps/cyinsightlib -DMULTIMODULE_TRACE=ON
cmake --build build/modules-on
ctest --test-dir build/modules-on --output-on-failure
cmake -S examples/multi_module -B build/modules-off -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH=/path/to/deps/cyinsightlib -DMULTIMODULE_TRACE=OFF
cmake --build build/modules-off
ctest --test-dir build/modules-off --output-on-failure
```

ON receives scopes from the application and both shared modules in one session
and writes `multi-module.cytrace`. OFF runs the same calculation without the
runtime or a trace file. On Windows use a developer prompt and `clang-cl` or `cl`;
the shell continuations above are Unix syntax. Use one-line commands in PowerShell.
