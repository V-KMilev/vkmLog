# How vkmLog works

What happens to a line after its call, what a call waits for, and what becomes of the lines when the program ends. The [README](../README.md) says what the library is, and the headers document every call; this page explains what happens behind them and why.

## The path of a line

A call formats its message, stamps the line with the time, and puts it into a queue. The writer, a thread of the log's own, takes what is in the queue and writes it to the console and the file. Lines are written in the order of their stamps.

The first `open` that opens a file starts the writer, and nothing ends it. So nothing ever waits for the writer to end, only for what it writes.

**Where there is no writer, a call writes its line itself.** That is so:

- before a file first opens;
- in a forked child, until it closes the file it was born with and opens one of its own;
- after the program's end has had the writer write every line, as for a line from a static's destructor;
- when the writer's thread will not start.

## What a call waits for

A frame may log. The budget of a line below `Error` is 10 microseconds of a running thread at the median, and none of that is spent on the disk, the console or the writer.

| Call                                                                               | What its caller pays for                                                   |
|------------------------------------------------------------------------------------|----------------------------------------------------------------------------|
| Below the level given to `open`                                                    | The call, its arguments and one comparison                                 |
| Below `Error`, with a writer                                                       | Formatting the line, handing it over, and waking the writer when it sleeps |
| `Error` or `Fatal`, `flush`, `close`                                               | Writing every line handed over so far, to the console and the file         |
| A line written by its call (above)                                                 | Writing it                                                                 |
| Any line, while another thread opens or closes the file, forks or ends the program | The wait for the file to open, or for the writer to write what it has      |

**A line below `Error` takes nothing from the heap** in a steady run, when its message is under 512 bytes. In a stall two calls take some: the one that first fills the queue, at most twice in a run, and the one that finds it full and has the log say so, once for a file.

**The writer does not push a caller off its processor.** On Linux it is a batch thread (`SCHED_BATCH`), and waking one preempts no running thread, except one of the idle policy (`SCHED_IDLE`). So any other caller keeps its processor, even when the writer is to run on the same one. The writer keeps the idle policy where the thread that started it has it and may not leave it.

**A caller that has itself just woken up** pays for that as well.

**When the queue is full, a call waits for room.** It is full at `QUEUE_BYTES` of waiting lines, which is the lines of many frames. No line is lost, and the log says so once for the file.

On Linux the suite checks what does not depend on a machine's speed: that a line below `Error` returns while the file takes nothing, and that it takes nothing from the heap.

## When the program ends

**By `exit` or a return from `main`,** every line is written. The log is never destroyed, so a line from a static's destructor still reaches the file.

**When it is ended at once,** the lines that the writer had yet to write are lost. `abort`, `_exit`, a crash and a signal that kills the program all end it at once, and so does `exec`, which replaces it. Only lines below `Error` and the log's own lines can be lost, because a call at `Error` or `Fatal` waits for its line. So a failed assert is always in the log.

- **Log at `Error`, or call `flush`,** before a step that may end the program like this.
- **Call `flushAtCrash` first in a crash handler.** It keeps the lines that were handed over before the crash.

**The last line may be cut short** when a program is ended while the writer writes it. The next `open` of that file ends it first, so the lines of the new run start on lines of their own.

**On Windows, code may still run after the program was ended at once,** such as a library's static destructor. Windows also ends the writer, so the lines that it was writing are missing. A line logged now is written once a line at `Error`, a `flush` or a `close` follows. That call waits until Windows has ended the writer, and looks for that every 10 milliseconds, because Windows tells nobody. The log cannot help in one case. If the program was ended while another thread held the log's lock, inside a log call or in the writer, a log call that comes later waits for good.

## What the writer thread asks of a program

The writer is one of the program's threads, and that matters to a program that handles signals, locks `stderr`, forks or ends threads by hand.

**Signals that are sent to the program go to its own threads.** On Linux the writer blocks them.

**Signals that the writer's own running raises act as if the caller had written the line.** They are those of a fault (`SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGFPE`, `SIGTRAP`, `SIGSYS`) and of a write (`SIGPIPE`, `SIGXFSZ`, `SIGTTOU`). The writer has them as the thread that called `open` has them. So a program's crash handler runs. A console whose reader has gone, a file past its size limit, or a terminal that holds back a background job's output ends or stops the program, unless that thread blocks the signal, or the program ignores or handles it.

**A signal handler makes no log call, and does not call `exit`,** which writes the log's last lines. Either may wait for a lock that the interrupted thread holds, or for the writer when the handler runs on the writer. A handler ends a program with `_exit`.

**A thread that holds the lock of `stderr` (`flockfile`) makes no log call.** It does not call `open`, `flush` or `close` either, and does not fork or exit. Each may wait for the writer, and the writer needs that lock.

**A program ends by `exit` or a return from `main`,** not by the end of its last thread, as with `pthread_exit` in `main`. Nothing ends the writer, so it would remain as the only thread, waiting for lines. It blocks `SIGTERM` and `SIGINT`, so they would not end the program.

**A forked child has no writer.** Its lines are written by their calls, to its parent's file, until it closes that file and opens its own. A fork waits until the writer has written what it has, so nothing is half written in the child. A fork handler (`pthread_atfork`) that is registered before the log is first used must not log, because it runs while the log's lock is held across the fork.

## The file and the console

**The console is flushed with each write,** so a program whose `stderr` goes into a pipe shows each line as it is written. What the program writes to `stderr` itself is not in order with the log's lines.

**When one of the two fails, the lines go on at the other.** A file that refuses a line gets no more until another `open`. A console that refuses one is still given the rest.

## The log's own lines

The log says its own trouble in lines with the suffix `VKM-LOG`, whatever level is set:

- a file that will not open, will not take a line, or will not close while it still takes them;
- a console that will not take a line, which is said in the file, once for each file opened. A windowed Windows program that was started with no console has none that could fail;
- an `open` while a file is open;
- a category that is spelled like a level, once for each;
- a call that found the queue full, once for a file;
- a writer thread that will not start;
- what the system would not set up for the log: its end at exit, its fork handlers, and on Windows its library's pin and its writer's handle.

What it says while no file takes lines is kept for the next file opened, which gets it first.

## The library is never unloaded

The writer runs the library's code until the process ends, so that code must stay loaded. On Linux the library is linked so (`-z nodelete`). On Windows it pins itself when the log is first used.
