# A LOG_* call whose arguments do not fit its format is caught by the compiler, whether NDEBUG is defined or not: the fixture compiles clean as written under -Wpedantic, fails under -Werror=format with a call given arguments its format does not take, and fails with a category spelled like a level, given to a _C macro or as the file's VKM_LOG_CATEGORY, which a log call alone carries (cmake -P, -DCXX=<compiler> -DSOURCE_DIR=<the library's root> -DFIXTURE=<fixture>).

# Run with -P, which sets no policies.
cmake_minimum_required(VERSION 3.28)

foreach(_build "" -DNDEBUG)
    set(_where "")
    if(_build)
        set(_where " under NDEBUG")
    endif()
    foreach(_misfit NONE LOG CATEGORY LOG_CATEGORY)
        set(_defines ${_build})
        if(_misfit STREQUAL LOG_CATEGORY)
            list(APPEND _defines -DVKM_LOG_CATEGORY=\"error\" -DVKM_TEST_LOG_ONLY)
        elseif(NOT _misfit STREQUAL NONE)
            list(APPEND _defines -DVKM_TEST_MISFIT_${_misfit})
        endif()
        execute_process(
            COMMAND "${CXX}" -std=c++17 -fsyntax-only -Werror=format -Wpedantic -Werror=pedantic -I "${SOURCE_DIR}" ${_defines} "${FIXTURE}"
            RESULT_VARIABLE _status
            ERROR_VARIABLE _errors
        )
        if(_misfit STREQUAL NONE AND NOT _status EQUAL 0)
            message(FATAL_ERROR "The fixture as written does not compile${_where}:\n${_errors}")
        endif()
        if(_misfit MATCHES "CATEGORY" AND (_status EQUAL 0 OR NOT _errors MATCHES "no level's name"))
            message(FATAL_ERROR "The ${_misfit} case, a category spelled like a level, did not fail on it${_where}:\n${_errors}")
        endif()
        # The format warning by its flag: GCC's -Werror=format=, Clang's -Wformat. Any other error fails too.
        if(_misfit STREQUAL LOG AND (_status EQUAL 0 OR NOT _errors MATCHES "-Werror=format|-Wformat"))
            message(FATAL_ERROR "A ${_misfit} call that does not fit its format did not fail on it${_where}:\n${_errors}")
        endif()
    endforeach()
endforeach()
