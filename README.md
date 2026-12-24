# vkmLog

vkmLog writes a program's log, and stops the program when an assert fails. Every line goes to the console and to one file. Any thread may log, and a thread of the log's own does the writing.

It has three parts, which are headers under `vkm_log/`:

| Part                              | What it gives a program                                                          |
|-----------------------------------|----------------------------------------------------------------------------------|
| [`logger.h`](#logging-a-line)     | `LOG_INFO` and the other macros that log a line: all that most files need        |
| [`log_file.h`](#the-logs-file)    | Opening and closing the log's file, waiting for it, and reading its lines back   |
| [`assert.h`](#asserts-and-guards) | `VKM_ASSERT`, which stops the program, and `VKM_GUARD`, which can refuse instead |

A line says when it was logged, by whom, and how much it matters. Every line has the same form, so a program can read it back:

```
[2026-01-02 03:04:05.006] [SUFFIX] [CATEGORY] [LEVEL] message
```

## A first program

```cpp
#include "vkm_log/assert.h"
#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

int main() {
    Vkm::Log::open("logs/run.log", "MY-PROGRAM", Vkm::Log::Level::Info);

    const int count = 3;
    LOG_INFO("%d files loaded from %s", count, "data");
    LOG_WARNING_C("NET", "a category for this line alone");
    VKM_ASSERT(count > 0, "the folder has no files");
}
```

The end of `main` writes the last lines and needs no call.

## The parts

The headers document every call, and [how it works](docs/how-it-works.md) explains what happens behind them.

### Logging a line

`LOG_DEBUG`, `LOG_INFO`, `LOG_WARNING`, `LOG_ERROR` and `LOG_FATAL` each take a printf format and its arguments. GCC and Clang check the arguments against the format under `-Wformat`, which `-Wall` turns on. A message of several lines becomes several lines of the log, each with the same time, names and level.

**Two names say whose a line is:**

- **The suffix** is the name of a library or a program. A library defines `VKM_LOG_SUFFIX` once for its whole target (`target_compile_definitions`), never per file. Without it, a line carries the suffix given to `open`.
- **The category** is a file's subsystem. A file defines `VKM_LOG_CATEGORY` on its first line, before any include. Without it, a line has no category.

**A header names its category in each call,** with `LOG_INFO_C`, `LOG_WARNING_C` or `LOG_ERROR_C`. A macro in a header otherwise takes the names of the file that includes it, as its asserts always do.

**A category may not be spelled like a level,** in any case, because a reader could take it for the line's level. A macro given one does not compile. A category that is known only at run time goes to `Vkm::Log::write`, with `VKM_LOG_SUFFIX` as the suffix. `write` puts one that is spelled like a level in parentheses, and the log says so once.

### The log's file

`open` names the file, the program's suffix and the lowest level that is written. From then on the writer thread writes the lines, to the file and to the console. Before the first `open`, lines go to the console alone, at `Info` and above.

- **A line below `Error` is only handed over.** Its call waits for no disk and no console.
- **A line at `Error` or `Fatal` is written when its call returns,** and so is every line before it.
- **`flush` waits until every line so far is written.** A test calls it before it reads its log.
- **A program that ends by `exit` or a return from `main` loses no line.** One that crashes or is killed may lose the last lines below `Error`. A crash handler keeps them by calling `flushAtCrash` first.

`parseLine` splits a line of the file into its fields, and `runStart` says where this run's lines begin in it.

More: [what a call waits for](docs/how-it-works.md#what-a-call-waits-for), [when the program ends](docs/how-it-works.md#when-the-program-ends), and [what the writer thread asks of a program](docs/how-it-works.md#what-the-writer-thread-asks-of-a-program) that handles signals, forks or locks `stderr`.

### Asserts and guards

Both macros take a condition and the reason why it must hold, as a printf format with its arguments. One without a reason does not compile.

```cpp
VKM_ASSERT(index < count, "slot %u of %zu", index, count);
if (!VKM_GUARD(index < count, "slot %u of %zu", index, count)) return;
```

- **`VKM_ASSERT` is for a mistake in the code.** Where asserts run, a false condition is logged at `FATAL`, whatever level is set, and the program stops. Elsewhere the assert is compiled but never run.
- **`VKM_GUARD` is for a public input or a destructive operation,** which must be refused in every build. Where asserts run, it is `VKM_ASSERT`. Elsewhere a false condition is logged at `ERROR`, and the guard is false, so the code can refuse the call.

**Asserts run in a file** when the build turns `VKM_LOG_ASSERTS` on, or when `NDEBUG` is not defined there. CMake defines `NDEBUG` in `Release`, `RelWithDebInfo` and `MinSizeRel` builds. `Vkm::Log::ASSERTS` says whether they run.

## Rules that hold everywhere

- **The console is `stderr`.** `stdout` belongs to the program, for what it answers, and no log line goes there.
- **A line is never dropped because the log is busy.** When too many lines wait, a call waits for room.
- **The log says its own trouble,** such as a file that will not open, in lines with the suffix `VKM-LOG`. They are written whatever level is set.
- **A log call leaves `errno` as it was.**
- **A suffix or a category holds no `]` and no line break,** because the form of a line cannot carry them.

## Adding it to a project

Add the repository as a submodule:

```
git submodule add https://github.com/V-KMilev/vkmLog.git modules/vkmLog
```

Then `add_subdirectory` it and link `vkm_log`. It needs no other target. Include headers by the library's folder, and find everything but the macros in `Vkm::Log`:

```cpp
#include "vkm_log/logger.h"
```

The library is shared, so that a process has one log. It is [never unloaded](docs/how-it-works.md#the-library-is-never-unloaded). On Windows, set `CMAKE_RUNTIME_OUTPUT_DIRECTORY` before you add it, so that its DLL lies beside your program, where Windows looks for it.

**Requirements:** C++17 and CMake 3.28, with GCC 15.2 or Clang 21.1.8, the versions that CI builds with (`ci/toolchain.json`), on Linux or Windows. The compiler must run as `g++` or `clang++`; clang-cl is refused.

| Option                | Default | What                                                                                                                                     |
|-----------------------|---------|------------------------------------------------------------------------------------------------------------------------------------------|
| `VKM_LOG_ASSERTS`     | `OFF`   | Runs asserts whatever the build type, in every file that links `vkm_log`: one switch for the asserts of every library and of the program |
| `VKM_LOG_BUILD_TESTS` | `OFF`   | Builds `vkm_log_tests` and the programs that the suite runs beside it: each test a CTest of its own, labeled `vkm_log`                   |

## Headers

Each header is under `vkm_log/`. The library's own header is under `vkm_log/detail/`, and no program includes it.

| Header       | What                                                                                                                                                             |
|--------------|------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `logger.h`   | `Level`, `write` and the `LOG_*` macros                                                                                                                          |
| `log_file.h` | `open`, `close`, `flush`, `flushAtCrash`, `filePath`, `runStart`, `levelName`, `parseLine` with its result `Line`, and the limits `QUEUE_BYTES` and `CRASH_WAIT` |
| `assert.h`   | `VKM_ASSERT`, `VKM_GUARD`, `ASSERTS`, `stopProgram`, and `assertFail` and `guardFail`, which the macros call                                                     |

## Tests

`VKM_LOG_BUILD_TESTS` builds the library's suite, in `tests/`. It uses [vkmTest](https://github.com/V-KMilev/vkmTest), so add its target `vkm_test` before the library. Each test is a `TEST("what works")` in `tests/<topic>.cpp`. It becomes a CTest named `vkm_log: <what works>` and runs in a process of its own. In a project that calls `enable_testing()`, run them with `ctest -L vkm_log`, and add `-C <config>` under a multi-config generator.

Beside them, CTests check the library as a consumer builds it: its includes, `VKM_LOG_ASSERTS` on and off, and the calls that the compiler must refuse. Other CTests run programs that must end well. One logs and ends, and its file must hold every line. One loads and unloads libraries that log, and also ends at once, by `quick_exit`.

## License

vkmLog is source-available under the [vkmEngine License](LICENSE), the engine's own, which holds for each vkm library used alone. [CONTRIBUTING.md](CONTRIBUTING.md) says how a change is shared.
