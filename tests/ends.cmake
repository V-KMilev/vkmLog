# A program's end writes its lines: the fixture logs lines below Error to a console that reads none of them yet, more than a pipe holds and less than the writer's queue, and returns from main with its writer waiting on that console; a static's destructor that runs after the log's own end finds them all in the file and says so in a line of its own, the file's last (cmake -P, -DPROGRAM=<the fixture, built> -DLOG=<a file to write> -DEMULATOR=<what runs the program, when cross-built>).

# Run with -P, which sets no policies.
cmake_minimum_required(VERSION 3.28)

set(_logged 2000)

file(REMOVE "${LOG}")
execute_process(
    COMMAND ${EMULATOR} "${PROGRAM}" "${LOG}" ${_logged}
    COMMAND ${EMULATOR} "${PROGRAM}" --drain
    RESULTS_VARIABLE _statuses
)
if(NOT _statuses STREQUAL "0;0")
    message(FATAL_ERROR "The program and its console ended with ${_statuses}.")
endif()

file(READ "${LOG}" _text)
if(NOT _text MATCHES " line [0-9]+\n[^\n]* said at the end, after ${_logged} lines\n$")
    string(REGEX MATCH "[^\n]*\n$" _last "${_text}")
    message(FATAL_ERROR "The file does not end with a line from main and then the destructor's, said after ${_logged} lines; its last line: ${_last}")
endif()
