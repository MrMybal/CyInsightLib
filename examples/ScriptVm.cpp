// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
//
// A miniature script VM instrumented the way a scripting layer would use
// CyInsightLib: every script function gets a runtime-created site (MakeSite),
// calls and returns open and close explicit scopes (ScopeBegin/ScopeEnd), and
// each coroutine is a logical track (TrackEnter/TrackLeave) suspended on one
// thread and resumed on another. A hot reload recreates every site and gets
// the same pointers back. The program checks its own capture and returns 0.
#include <CyInsightLib/Trace.hpp>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {
// One instruction per line:
//   func <name>   starts a function     work <us>   busy work
//   call <name>   calls a function      yield       suspends the coroutine
//   end           returns
const char *const SourceV1 = R"(func main
  work 200
  call physics
  call ai
end
func physics
  work 300
end
func ai
  call path
  work 100
end
func path
  work 150
end
func npc_think
  call path
  yield
  work 120
  yield
  call path
end
)";
// The reload edits function bodies only: headers keep their lines, so every
// function maps to the same site as before.
const char *const SourceV2 = R"(func main
  work 150
  call physics
  call ai
end
func physics
  work 250
end
func ai
  call path
  call path
end
func path
  work 100
end
func npc_think
  work 50
  yield
  call path
  yield
  call ai
end
)";

enum class Op { Work, Call, Yield, End };
struct Instruction {
    Op op;
    int arg;            // microseconds, or callee index
    std::string callee; // resolved into `arg` once every function is known
};
struct Function {
    std::string name;
    std::uint32_t line = 0;
    const cyi::Site *site = nullptr; // owned by CyInsightLib, valid for the process
    std::vector<Instruction> code;
};
struct Program {
    std::vector<Function> functions;
    int Find(const std::string &name) const {
        for (std::size_t i = 0; i < functions.size(); ++i)
            if (functions[i].name == name)
                return static_cast<int>(i);
        return -1;
    }
};

std::shared_ptr<const Program> Compile(const char *source, const char *file) {
    auto program = std::make_shared<Program>();
    std::istringstream lines(source);
    std::string line;
    std::uint32_t number = 0;
    while (std::getline(lines, line)) {
        ++number;
        std::istringstream words(line);
        std::string op, arg;
        words >> op >> arg;
        if (op == "func") {
            Function f;
            f.name = arg;
            f.line = number;
            // Strings are copied; reloading the same function returns the same Site.
            f.site = cyi::MakeSite(f.name, file, f.line, "CyScript");
            program->functions.push_back(std::move(f));
        } else if (!program->functions.empty() && !op.empty()) {
            auto &code = program->functions.back().code;
            if (op == "work")
                code.push_back({Op::Work, std::atoi(arg.c_str()), {}});
            else if (op == "call")
                code.push_back({Op::Call, -1, arg});
            else if (op == "yield")
                code.push_back({Op::Yield, 0, {}});
            else if (op == "end")
                code.push_back({Op::End, 0, {}});
        }
    }
    for (auto &f : program->functions)
        for (auto &i : f.code)
            if (i.op == Op::Call)
                i.arg = program->Find(i.callee);
    return program;
}

void Spin(int microseconds) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::microseconds(microseconds);
    while (std::chrono::steady_clock::now() < until) {
    }
}

struct Frame {
    const Function *function;
    std::size_t pc;
    cyi::ScopeToken token; // the open explicit scope of this call
};
struct Coroutine {
    std::shared_ptr<const Program> program; // keeps its code alive across a reload
    std::vector<Frame> stack;
    cyi::Track *track = nullptr; // nullptr: runs directly on the calling thread
    int entry = -1;              // function called by the first resume
    bool done = false;
};

void Call(Coroutine &co, int index) {
    const auto &f = co.program->functions[static_cast<std::size_t>(index)];
    co.stack.push_back({&f, 0, cyi::ScopeBegin(f.site)});
}
// Runs until the coroutine yields or returns from its first function.
void Run(Coroutine &co) {
    while (!co.stack.empty()) {
        auto &frame = co.stack.back();
        const auto &i = frame.function->code[frame.pc++];
        switch (i.op) {
        case Op::Work:
            Spin(i.arg);
            break;
        case Op::Call:
            if (i.arg >= 0)
                Call(co, i.arg);
            break;
        case Op::Yield:
            return; // the scopes on the stack stay open while suspended
        case Op::End:
            cyi::ScopeEnd(frame.token);
            co.stack.pop_back();
            break;
        }
    }
    co.done = true;
}
void Resume(Coroutine &co) {
    cyi::TrackEnter(co.track);
    // Like a Luau coroutine, the body starts at the first resume, inside the
    // track: its scope belongs to the coroutine, not to the creating thread.
    if (co.entry >= 0) {
        Call(co, co.entry);
        co.entry = -1;
    }
    Run(co);
    cyi::TrackLeave(co.track);
}

// A single worker thread standing in for an engine job system.
class Worker {
  public:
    Worker() : thread_([this] { Loop(); }) {}
    ~Worker() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_ = true;
        }
        ready_.notify_all();
        thread_.join();
    }
    void RunAndWait(std::function<void()> job) {
        std::unique_lock<std::mutex> lock(mutex_);
        jobs_.push_back(std::move(job));
        ready_.notify_all();
        done_.wait(lock, [this] { return jobs_.empty() && !busy_; });
    }

  private:
    void Loop() {
        CYI_THREAD_NAME("Script worker");
        std::unique_lock<std::mutex> lock(mutex_);
        for (;;) {
            ready_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
            if (jobs_.empty())
                return;
            auto job = std::move(jobs_.front());
            jobs_.pop_front();
            busy_ = true;
            lock.unlock();
            job();
            lock.lock();
            busy_ = false;
            done_.notify_all();
        }
    }
    std::mutex mutex_;
    std::condition_variable ready_, done_;
    std::deque<std::function<void()>> jobs_;
    bool stop_ = false, busy_ = false;
    std::thread thread_;
};

struct Verify : cyi::TraceVisitor {
    std::uint64_t track_scopes = 0, suspended_scopes = 0, runs = 0, errors = 0, tracks = 0;
    std::uint32_t game_thread = 0;
    bool resumed_elsewhere = false;
    void Track(const cyi::TrackInfo &) override { ++tracks; }
    void Event(const cyi::TraceEvent &e) override {
        if (e.kind == cyi::Kind::ScopeError)
            ++errors;
        else if (e.kind == cyi::Kind::TrackRun) {
            ++runs;
            resumed_elsewhere |= game_thread && e.thread != game_thread;
        } else if (e.kind == cyi::Kind::Scope && e.track) {
            ++track_scopes;
            suspended_scopes += e.suspended_ns > 0;
        } else if (e.kind == cyi::Kind::FrameBegin && !game_thread)
            game_thread = e.thread;
    }
};
} // namespace

int main(int argc, char **argv) {
    cyi::Session session;
    cyi::Config config;
    config.file = argc > 1 ? argv[1] : "script_vm.cytrace";
    config.events_per_thread = 8192;
    std::string error;
    // Sites may be created before the session starts.
    auto program = Compile(SourceV1, "game.cys");
    if (!session.Start(config, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    CYI_THREAD_NAME("Game thread");
    Worker worker;
    std::vector<std::unique_ptr<Coroutine>> npcs;
    bool reused_all = true;
    for (std::uint64_t frame = 0; frame < 8; ++frame) {
        CYI_FRAME_BEGIN(frame);
        if (frame == 4) {
            // Hot reload: new code, same function identities and sites.
            auto reloaded = Compile(SourceV2, "game.cys");
            for (std::size_t i = 0; i < program->functions.size(); ++i)
                reused_all &= reloaded->functions[i].site == program->functions[i].site;
            program = reloaded;
        }
        Coroutine main_script{program, {}, nullptr, -1, false};
        Call(main_script, program->Find("main"));
        Run(main_script);
        if (frame % 4 == 0)
            for (int i = 0; i < 3; ++i) {
                auto co = std::make_unique<Coroutine>();
                co->program = program;
                co->track = cyi::TrackCreate("npc " + std::to_string(frame) + "." + std::to_string(i));
                co->entry = program->Find("npc_think");
                npcs.push_back(std::move(co));
            }
        // Coroutines resume on the game thread on even frames, on the worker otherwise.
        for (auto &co : npcs) {
            if (co->done)
                continue;
            if (frame % 2 == 0)
                Resume(*co);
            else
                worker.RunAndWait([&co] { Resume(*co); });
            if (co->done) {
                cyi::TrackDestroy(co->track);
                co->track = nullptr;
            }
        }
        CYI_FRAME_END();
    }
    // A faulty native binding ending the same scope twice: the capture records
    // the mistake as a scope error, the program keeps running.
    {
        const auto *binding = cyi::MakeSite("buggy_binding", "bindings.cpp", 42, "Native");
        const auto token = cyi::ScopeBegin(binding);
        cyi::ScopeEnd(token);
        cyi::ScopeEnd(token);
    }
    session.Pump();
    const auto live = session.Read();
    session.Stop();

    std::cout << "Live: " << live.latest_scopes.size() << " scope entries, " << live.tracks.size()
              << " live tracks, " << live.retired_tracks << " retired tracks, " << live.scope_errors
              << " scope error(s), " << live.dynamic_sites << " dynamic sites\n";
    for (const auto &s : live.latest_scopes)
        if (s.track)
            std::cout << "  [" << (s.track == cyi::RetiredTracks ? std::string("retired") : std::to_string(s.track))
                      << "] " << s.category << ' ' << s.name << ": " << s.count << " call(s), wall "
                      << s.total_ns / 1000 << " us, suspended " << s.suspended_total_ns / 1000 << " us\n";
    for (const auto &e : live.recent_scope_errors)
        std::cout << "  error: " << e.message << '\n';

    Verify verify;
    cyi::TraceSummary summary;
    if (!cyi::ReadTrace(config.file, verify, summary, error)) {
        std::cerr << error << '\n';
        return 2;
    }
    std::cout << "Trace: " << summary.events << " events, " << verify.tracks << " tracks, " << verify.runs
              << " runs, " << verify.track_scopes << " coroutine scopes (" << verify.suspended_scopes
              << " suspended), " << summary.scope_errors << " scope error(s)\n";
    const bool ok = reused_all && summary.complete && summary.dropped == 0 && verify.tracks == 6 &&
                    verify.runs == 18 && verify.suspended_scopes >= 6 && verify.resumed_elsewhere &&
                    verify.errors == 1 && live.scope_errors == 1 && live.retired_tracks == 6;
    std::cout << (ok ? "ScriptVm OK" : "ScriptVm FAILED") << '\n';
    return ok ? 0 : 3;
}
