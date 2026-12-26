// Runs one test case in a process of its own, so a Helpers::panic in it does not hide the others.
#pragma once

#include <cstdio>
#include <cstdlib>

#ifdef _WIN32

#include <process.h>

#include <cstdint>
#include <string>

extern "C" char __ImageBase;

// There is no fork() on Windows: the program starts itself again and names the case by where its
// function sits in the image. main() calls this first, which in such a child runs the case and exits.
inline void runIsolatedChild(int argc, char** argv) {
    if (argc != 3 || std::string(argv[1]) != "--case") return;
    const auto fn = reinterpret_cast<bool (*)()>(&__ImageBase + std::strtoull(argv[2], nullptr, 10));
    const bool ok = fn();
    std::exit(ok ? 0 : 1);
}

inline bool passesIsolated(bool (*fn)()) {
    std::fflush(stdout);
    const std::string where = std::to_string(reinterpret_cast<char*>(fn) - &__ImageBase);
    const std::string quoted = std::string("\"") + _pgmptr + "\"";
    const auto status = _spawnl(_P_WAIT, _pgmptr, quoted.c_str(), "--case", where.c_str(), nullptr);
    if (status == -1) {
        std::perror("cannot start the test case");
        std::exit(1);
    }
    return status == 0;
}

#else

#include <sys/wait.h>
#include <unistd.h>

inline void runIsolatedChild(int, char**) {}

inline bool passesIsolated(bool (*fn)()) {
    std::fflush(stdout);
    const pid_t pid = fork();
    if (pid == -1) {
        std::perror("cannot start the test case");
        std::exit(1);
    }
    if (pid == 0) {
        const bool ok = fn();
        std::fflush(stdout);
        _exit(ok ? 0 : 1);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

#endif
