# Checks that a program's end writes its lines. The program, fixture/ends.cpp, returns from main while its writer waits for a console that does not read until then. Its last line, from a static's destructor, says how many lines the file then held.
#
# Run it with cmake -P, with -DPROGRAM=<the fixture, built>, -DLOG=<a file to write> and -DEMULATOR=<what runs the program, in a cross build>.

cmake_minimum_required(VERSION 3.28)

# More than a pipe holds, and less than the writer's queue.
set(_logged 2000)

file(REMOVE "${LOG}" "${LOG}.ended")
execute_process(
    COMMAND ${EMULATOR} "${PROGRAM}" "${LOG}" ${_logged}
    COMMAND ${EMULATOR} "${PROGRAM}" --drain "${LOG}"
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
