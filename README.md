# vkmLog

A thread-safe logger and an assert. Every line goes to the console, stderr, and to one file, by a thread of the log's own once a file has opened, in one form that `parseLine` reads back:

```
[2026-01-02 03:04:05.006] [SUFFIX] [CATEGORY] [LEVEL] message
```

## Conventions

- Five levels, `Level::Debug` to `Level::Fatal`; a line below the level `open` set is written nowhere, but for the log's own (below).
- A line says whose it is. The suffix is a library's or program's name: a library defines `VKM_LOG_SUFFIX` once for its whole target (`target_compile_definitions`), never per file; left undefined, a line carries the suffix `open` was given. The category is a file's subsystem: a file defines `VKM_LOG_CATEGORY` on its first line, before any include; left undefined, the line has none. Code in a header takes the macros of the file that includes it, and an inline function's copy is whichever the build keeps: a header names its lines' category with the `_C` forms, and those with none, as its asserts, carry an includer's. Neither name holds a `]` or a line break, which a line's form cannot carry. A category spelled like a level's name, in any case, which a reader would take for the line's level (`parseLine` takes the upper-case one), is refused: a `_C` macro given one, or a file whose `VKM_LOG_CATEGORY` is one, does not compile, and `write` given one says so once and writes it in parentheses as given, `(Debug)`. The macros take a string literal; a category known only at run time goes to `write`, with `VKM_LOG_SUFFIX` as its suffix.
- Formats are printf's, and GCC and Clang check each call's arguments against its format under `-Wformat`, which `-Wall` turns on. A format the C library cannot apply leaves `(cannot format "<format>")` in its message's place.
- `VKM_ASSERT(condition, format, ...)` gives a reason, a format and its arguments; one without a reason does not compile, in any build. It runs in every file where the build turns `VKM_LOG_ASSERTS` on (below), which the library's target carries to each file that links it, and elsewhere where the file that expands it has no `NDEBUG`; where it does not run (`NDEBUG` is defined in a `Release`, `RelWithDebInfo` or `MinSizeRel` build) the assert is compiled, its reason checked against its format, and never run. A failed condition is logged at `FATAL`, whatever level `open` set, with the caller's suffix and category, and stops the program (`stopProgram`). `Vkm::Log::ASSERTS` says whether asserts run in a file, as a test asks.
- `VKM_GUARD(condition, format, ...)` is for a guard on a public input or a destructive operation, where the code goes on after the check in a build without asserts: an expression of type `bool`, it is `VKM_ASSERT` wherever asserts run, and elsewhere a false condition is logged at `ERROR`, in the words a failed assert's line has, and yields false, a constant the compiler sees, so a guard reads `if (!VKM_GUARD(index < count, "slot %u of %zu", index, count)) return;`; its condition is evaluated once in every build, and its reason checked against its format as an assert's.
- A message of several lines is written as several, each with the time, suffix, category and level of its call; a newline ending it ends its last line.
- Before `open`, a caller's lines reach the console alone, at `Info` and up, with an empty suffix.
- `open` appends to a file that exists; where it can read the file, a last line left cut short there, as a program ended at once may leave one (below), gets its end first, so the new run's lines start lines of their own, from `runStart`.
- Once a file has opened, the log's writer thread writes the lines, in the order they were stamped, for as long as the process runs: nothing ends it, so nothing waits for it to end, only for what it writes. A call formats its line, hands it over and returns. A call at `Error` or `Fatal`, so a failed assert's, returns once its line is written, with every line before it. `flush` returns once every line handed over is written, which a test that reads its log calls first; `close` writes them all, and so does a program's end, by `exit` or a return from `main`. A program ended at once, as `abort`, `_exit`, a crash or a signal that kills it does, or one that replaces itself by `exec`, loses the lines not yet written that no call waited for, those below `Error` and the log's own, and may leave the line it was writing cut short, which the next `open` ends where it is the file's last; on Windows, code that still runs then, as a library's static destructor, has its lines written, after a gap where the writer's last lines were, once a line at `Error`, a `flush` or a `close` follows, which first waits for Windows to end the writer, looking every 10 milliseconds, as Windows tells no one; and where the end came while another thread was inside a log call, or the writer was taking or counting lines, holding the log's lock, its own log calls wait for good. A step suspected of ending the program so is logged at `Error`, or followed by a `flush`; a crash handler that calls `flushAtCrash` first keeps the lines handed over before the crash. A thread that holds stderr's lock (`flockfile`) makes no log call, no `open`, `flush` or `close`, and does not fork or exit: each may wait for the writer, which needs that lock.
- A line is written by its call where no writer takes it: before a file first opens; in a forked child, until it closes the file it was born with and opens one of its own; once the program's end has had the writer write every line, as from a static's destructor; and when the writer's thread will not start.
- The writer is a thread of the program's. On Linux it blocks every signal but those its own running raises, so what is sent to the program goes to the program's own threads; those, a fault's (`SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGFPE`, `SIGTRAP`, `SIGSYS`) and a write's (`SIGPIPE`, `SIGXFSZ`, `SIGTTOU`), it leaves as the thread that started it, `open`'s caller, has them: a program's crash handler runs, and a console whose reader has gone, a file past its size limit or a terminal that holds a background job's output ends or stops the program, unless that thread blocks the signal or the program ignores or handles it. A signal handler makes no log call and does not end the program by `exit`, which writes the log's last lines: either may wait for the lock that the thread it interrupted holds, or, run on the writer, for the writer itself; `_exit` ends a program from a handler. A program does not end by its last thread's end, as `pthread_exit` from `main` would end it: the writer, which nothing ends, is then the one thread left, waiting for lines, and as it blocks `SIGTERM` and `SIGINT` they do not end the program; `exit` does. A fork handler (`pthread_atfork`) registered before the log's first use does not log: it runs while the log holds its mutex across the fork.
- The console is stderr, as a log is diagnostics: stdout is left to what the program answers, which no log line joins. It is flushed with every write, so a program whose stderr is piped shows its lines as they are written; what a program writes to stderr itself is not in order with them.
- `close` ends the file, so it can be moved or removed, which Windows refuses an open file; a caller's later lines reach the console alone until `open` opens another file, which takes the log's own first.
- A `write`, so every `LOG_*`, leaves `errno` as its caller had it.
- The log says its own trouble in lines of its own, with the suffix `VKM-LOG`: a file that will not open or take a line, or close while it still takes them, after which the lines go on at the console; a console that will not take one, said in the file, once for each file opened (a windowed Windows program started with no console has none to fail); an `open` while a file is open, refused; a category spelled like a level, once each; a call that found the writer's queue full, once for a file; a writer thread that will not start, after which each line is written by its call; what the system would not set up for it: its end at exit, its fork handlers, on Windows its library's pin and its writer's handle. What it says while no file takes lines reaches the next file opened.

## What a call costs

A frame may log: the budget of a line below `Error` is 10 microseconds of a running thread at the median, none of them the disk's, the console's or the writer's: on Linux the writer is a batch thread (`SCHED_BATCH`), or an idle one (`SCHED_IDLE`) where the thread that started it is and may not leave that policy; either way its waking preempts no running thread but one of the idle policy, so a call from any other keeps its processor, even one the two share. A thread that has just woken pays for its waking as well.

| Call                                                                               | What its caller pays                                                                                                                                                                                                                                                 |
|------------------------------------------------------------------------------------|----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| Below the level `open` set                                                         | The call, its arguments and one comparison                                                                                                                                                                                                                           |
| Below `Error`, handed to the writer                                                | Its formatting and the hand-over, with the writer's waking when it sleeps: no wait for the console or the file, and in a steady run nothing from the heap for a message under 512 bytes, but for the line that first fills the queue in a stall, at most twice a run |
| `Error` or `Fatal`, `flush`, `close`                                               | The writing of every line handed over so far: the console's time and the file's                                                                                                                                                                                      |
| A line written by its call (above)                                                 | Its writing                                                                                                                                                                                                                                                          |
| Any line, while another thread opens or closes the file, forks or ends the program | The wait for the file to open, or for the writer to write what it has                                                                                                                                                                                                |

A call that finds `QUEUE_BYTES` of lines waiting for the writer, 1 MiB, many frames' worth, waits for room, loses no line, and the log says so once for the file. On Linux the suite holds what no machine's speed changes: a line below `Error` returns while the file takes nothing, and takes nothing from the heap.

## A program's log

```cpp
#include "vkm_log/log_file.h"
#include "vkm_log/logger.h"

Vkm::Log::open("logs/run.log", "MY-PROGRAM", Vkm::Log::Level::Info);
LOG_INFO("%d files loaded from %s", count, folder.c_str());
LOG_WARNING_C("NET", "a category for this line alone");
```

## Requirements

C++17, GCC 15.2 or Clang 21.1.8, CMake 3.28: the versions CI builds with, from `ci/toolchain.json`; through `g++` or `clang++` (clang-cl is refused), on Linux or on Windows.

## Use

Add it as a submodule and `add_subdirectory` it; it requires no other target.

```
git submodule add https://github.com/V-KMilev/vkmLog.git modules/vkmLog
```

The library is `vkm_log`, shared, as the log is one per process and a consumer may link it into more than one library of its own. The log is never destroyed, so a line a static's destructor writes as the program ends still reaches the file, and the library is never unloaded, as its writer thread runs its code to the process's end: on Linux it is linked so (`-z nodelete`), and on Windows it pins itself once the log is first used. Headers are included by the library's folder: `#include "vkm_log/logger.h"`, which is all a file that logs needs; everything is in `Vkm::Log`, but the macros.

| Option                | Default | What                                                                                                                                             |
|-----------------------|---------|--------------------------------------------------------------------------------------------------------------------------------------------------|
| `VKM_LOG_ASSERTS`     | `OFF`   | Keeps `VKM_ASSERT` on, whatever the build type, in every file that links `vkm_log`: the one switch for every library's asserts and the program's |
| `VKM_LOG_BUILD_TESTS` | `OFF`   | Builds `vkm_log_tests` and the programs the suite runs beside it: each test a CTest of its own, labeled `vkm_log`                                |

## What it holds

| File                 | What                                                                                                                                                         |
|----------------------|--------------------------------------------------------------------------------------------------------------------------------------------------------------|
| `vkm_log/logger.h`   | `Level` and `write`; the `LOG_*` macros                                                                                                                      |
| `vkm_log/log_file.h` | The log's file and its lines read back: `open`, `close`, `flush`, `flushAtCrash`, `QUEUE_BYTES`, `filePath`, `runStart`, `levelName`, `Line` and `parseLine` |
| `vkm_log/assert.h`   | `VKM_ASSERT`, `VKM_GUARD`, `ASSERTS`, `assertFail`, `guardFail`, `stopProgram`                                                                               |

## Tests

`tests/` holds the library's own suite, built with `VKM_LOG_BUILD_TESTS` on [vkmTest](https://github.com/V-KMilev/vkmTest), whose target `vkm_test` the consumer adds first: each test is `TEST("what works")` in `tests/<topic>.cpp`, a CTest named `vkm_log: <what works>` and run in a process of its own, so `ctest -L vkm_log` runs them in the tree of a consumer that calls `enable_testing()`, with `-C <config>` under a multi-config generator. Beside them, CTests of the library as a consumer builds it: its includes, `VKM_LOG_ASSERTS` on and off, and the calls the compiler must refuse; and programs of their own, which must end well: one that logs, whose file must hold every line, and one that loads and unloads libraries that log, also when it ends at once, by `quick_exit`.

## License

vkmLog is source-available under the [vkmEngine License](LICENSE), the engine's own, which holds for each vkm library used alone. [CONTRIBUTING.md](CONTRIBUTING.md) says how a change is shared.
