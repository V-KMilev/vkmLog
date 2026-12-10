# Changelog

Notable changes to vkmLog, newest first. Each release is tagged `vX.Y.Z`.

## 1.0.0

The log is free functions now, written to its file by a thread of its own, so a frame that logs never waits on the disk; an assert gives its reason, one switch keeps every library's asserts on, and `VKM_GUARD` refuses a call where asserts do not run. Every consumer changes its includes and its calls.

- **Breaking**:
  - **Free functions in place of `Logger`**: `open(path, suffix, level)`, `close()`, `flush()` and `write()` in `Vkm::Log` replace `Logger::init` and `getInstance()`. `vkm_log/logger.h` is all a file that logs needs, `vkm_log/log_file.h` the file and its lines read back, `vkm_log/assert.h` the assert: headers are included by the library's folder, at the repository's root, in place of `src/`.
  - **Five levels**, `Level::Debug` to `Level::Fatal`, in place of `LogLevel`'s seven: `TRACE`, `VERBOSE` and their macros are gone.
  - **The console is stderr**, as a log is diagnostics; stdout is left to what the program answers.
  - **`VKM_ASSERT(condition, format, ...)` gives a reason**, and one without does not compile. Where asserts do not run it is compiled, its reason checked against its format, and never run; a failed one is logged at `FATAL`, whatever the level, and stops the program (`stopProgram`).
  - **`VKM_LOG_ASSERTS`** keeps asserts on in every file that links `vkm_log`, whatever the build type: one switch for every library's asserts and the program's.
  - **A call is checked against its format** under `-Wformat`, and a category spelled like a level is refused.
  - **The build** needs CMake 3.28 and GCC or Clang, through `g++` or `clang++`, in C++17, as CI builds it with GCC 15.2 and Clang 21.1.8: any other compiler, clang-cl too, stops at configure.
- **New**:
  - **A writer thread**: once a file is open, a thread of the log's own writes the lines. A call below `Error` formats its line, hands it over and returns, and for a message under 512 bytes takes nothing from the heap in a steady run; a line at `Error` or `Fatal`, `flush` and `close` return once what was handed over is written. A call that finds `QUEUE_BYTES` (1 MiB) waiting waits for room and loses nothing.
  - **`VKM_GUARD(condition, format, ...)`**: a `bool` for a guard on a public input or a destructive operation. Where asserts run it is `VKM_ASSERT`; elsewhere a false condition is logged at `ERROR`, in a failed assert's words, and the guard yields false, so the code after it can refuse. Its condition is evaluated once in every build.
  - **`flushAtCrash()`** writes what is waiting from a crash handler, a second at most; `filePath()` and `runStart()` say where this run's lines are, and `parseLine` reads a line back.
  - **The log says its own trouble** in lines of its own, with the suffix `VKM-LOG`: a file that will not open or take a line, a console that will not take one, a full queue, a writer thread that will not start.
  - **A message of several lines** is written as several, and `open` ends a line a crashed run left cut short, so the new run's lines start lines of their own.
- **Fixed**: the log is never destroyed, so a line a static's destructor writes as the program ends still reaches the file; a `LOG_*` leaves `errno` as its caller had it; a format the C library cannot apply leaves a note in its message's place.
- **Repository**: its license, the vkmEngine License, a contributing page and this changelog; CI builds the library alone and runs its suite on Linux and Windows.

## 0.0.6

- **The console is flushed after every line,** so a program whose output is piped - to a log collector, a service manager - shows each line as it is written, not when a buffer fills.

## 0.0.5

The library's names are in `Vkm::Log`.

- **`Logger` and `LogLevel` are `Vkm::Log::Logger` and `Vkm::Log::LogLevel`,** and the assert's failure handler, once `__assert_fail` at global scope beside glibc's own, is `Vkm::Log::assertFail`. Code that names them qualifies them; the `LOG_*` and `VKM_ASSERT` macros are used as before.

## 0.0.4

- **The target is `vkm_log`,** and so is the library file it builds, so an installed prefix says whose it is. A consumer links `vkm_log`; includes are unchanged.

## 0.0.3

- **An installed SDK can carry it:** the include path is the source tree in a build and the prefix's `include/` once installed, so a target that exports one linking it is accepted.

## 0.0.2

The first release: a thread-safe logger and an assert, as a shared library.

- **Seven levels,** `TRACE` to `FATAL`, each line written to the console and to one file, below the level `init` set written nowhere.
- **A line says whose it is:** a translation unit defines `VKM_LOG_SUFFIX` for its own suffix in place of the one `init` was given, and `VKM_LOG_CATEGORY` for a `[CATEGORY]` tag between the suffix and the level; the `LOG_*_C` macros name a category for one call.
- **`VKM_ASSERT(condition[, format, ...])`** logs a failed condition with a printf-style message and aborts; it compiles to nothing where `NDEBUG` is defined.
