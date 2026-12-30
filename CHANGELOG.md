# Changelog

Notable changes to vkmLog, newest first. Each release is tagged `vX.Y.Z`.

## 1.0.1

Nothing changes for a program that uses it. The library's own tests say each thing once, and vkmEngine does not build them any more: `CONTRIBUTING.md` says how to run them here.

## 1.0.0

A thread of the log's own now writes the lines, so a frame that logs below `Error` does not wait for the disk. An assert says why its condition must hold, and a new macro can refuse a call instead of stopping the program. Every program must change its includes and some of its calls. The [README](README.md) has a first program, and [how it works](docs/how-it-works.md) explains what a call waits for and what becomes of the last lines.

- **Names**: what a program that used 0.0.6 writes differently.
  - `#include "logger.h"` is `"vkm_log/logger.h"`, and `"l_assert.h"` is `"vkm_log/assert.h"`. The calls for the log's file are in `"vkm_log/log_file.h"`.
  - `Logger::init(file, suffix, level)` is `Vkm::Log::open(path, suffix, level)`, with no defaults.
  - `Logger::getInstance().log(...)` is `Vkm::Log::write(...)`.
  - `LogLevel::INFO` is `Level::Info`, and likewise for the others.
  - `LOG_TRACE` and `LOG_VERBOSE` are gone, and so are the levels `TRACE` and `VERBOSE`. Use `LOG_DEBUG`.
  - `LOG`, `LOG_C` and most `_C` macros are gone. Call `write()` instead. Only `LOG_INFO_C`, `LOG_WARNING_C` and `LOG_ERROR_C` name a category.
- **Log calls**:
  - A call costs a frame little. Below `Error`, it hands its line to the writer thread and returns. A line at `Error` or `Fatal` is written when its call returns, with every line before it.
  - When 1 MiB of lines wait (`QUEUE_BYTES`), a call waits for room, and no line is lost.
  - GCC and Clang check each call's arguments against its format, under `-Wformat`.
  - A category spelled like a level does not compile.
  - Logging works before a file is open. The lines go to the console, where a call used to throw.
  - A message of several lines becomes several whole lines of the log.
  - Lines go to `stderr` and no longer to `stdout`, which is left to what your program answers.
- **Asserts and guards**:
  - `VKM_ASSERT(condition)` is `VKM_ASSERT(condition, "why it must hold")`. One without a reason does not compile.
  - `VKM_LOG_ASSERTS` keeps asserts on in a release build. This one CMake option holds for your program and for every library that uses vkmLog.
  - An assert is compiled in a release build too, though it does not run there.
  - A failed assert is logged at `FATAL`, where it was at `ERROR`. Its line is written whatever level the log is set to.
  - `VKM_GUARD` checks a public input in every build. Where asserts run it stops the program like `VKM_ASSERT`. Elsewhere it logs an error and is false, so that your code can refuse the call.
- **The log's file**:
  - `flush` writes what is waiting, for a test that reads its log, and `close` does before a file is moved. `flushAtCrash` does first in a crash handler, where it waits for `CRASH_WAIT` at most.
  - `filePath`, `runStart` and `parseLine` find the lines of this run in the file and split a line into its fields.
  - `open` ends a line that a crashed run left cut short.
  - The log says its own trouble, such as a file that will not open, in lines with the suffix `VKM-LOG`.
- **The build** takes CMake 3.28 and GCC 15.2 or Clang 21.1.8, in C++17. Other kinds of compiler are refused.
- **The [license](LICENSE)** is new: the library now comes with one, the vkmEngine License.
- **Fixed**:
  - A line from a static's destructor still reaches the file as the program ends.
  - A log call leaves `errno` as it was.
  - A format that cannot be applied leaves a note in the place of its message.
  - A folder that cannot be made no longer throws. `open` returns false and says why.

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
