# Checks that the compiler refuses a wrong call of a LOG_* macro, VKM_ASSERT or VKM_GUARD, with NDEBUG defined and without. The fixture must compile as it is written, and must fail with:
#   - arguments that do not fit the format of a log call, an assert or a guard
#   - an assert or a guard that gives no reason
#   - a category that is spelled like a level, given to a _C macro
#   - such a category as the file's VKM_LOG_CATEGORY, with a log call alone and with an assert alone
#
# Run it with cmake -P, with -DCXX=<compiler>, -DSOURCE_DIR=<the library's root> and -DFIXTURE=<fixture>.

cmake_minimum_required(VERSION 3.28)

foreach(_build "" -DNDEBUG)
    set(_where "")
    if(_build)
        set(_where " under NDEBUG")
    endif()
    foreach(_misfit NONE LOG ASSERT GUARD ASSERT_BARE GUARD_BARE CATEGORY LOG_CATEGORY ASSERT_CATEGORY)
        set(_defines ${_build})
        if(_misfit STREQUAL LOG_CATEGORY)
            list(APPEND _defines -DVKM_LOG_CATEGORY=\"error\" -DVKM_TEST_LOG_ONLY)
        elseif(_misfit STREQUAL ASSERT_CATEGORY)
            list(APPEND _defines -DVKM_LOG_CATEGORY=\"error\" -DVKM_TEST_ASSERT_ONLY)
        elseif(NOT _misfit STREQUAL NONE)
            list(APPEND _defines -DVKM_TEST_MISFIT_${_misfit})
        endif()
        # A call with no reason must fail for that alone, and not for the empty "..." that -Wpedantic refuses in C++17.
        set(_pedantic -Werror=pedantic)
        if(_misfit MATCHES "BARE")
            set(_pedantic "")
        endif()
        execute_process(
            COMMAND "${CXX}" -std=c++17 -fsyntax-only -Werror=format -Wpedantic ${_pedantic} -I "${SOURCE_DIR}" ${_defines} "${FIXTURE}"
            RESULT_VARIABLE _status
            ERROR_VARIABLE _errors
        )
        if(_misfit STREQUAL NONE AND NOT _status EQUAL 0)
            message(FATAL_ERROR "The fixture as written does not compile${_where}:\n${_errors}")
        endif()
        if(_misfit MATCHES "BARE" AND _status EQUAL 0)
            message(FATAL_ERROR "The ${_misfit} case, an assert or a guard that gives no reason, compiled${_where}.")
        endif()
        if(_misfit MATCHES "CATEGORY" AND (_status EQUAL 0 OR NOT _errors MATCHES "no level's name"))
            message(FATAL_ERROR "The ${_misfit} case, a category spelled like a level, did not fail on it${_where}:\n${_errors}")
        endif()
        # The flag of the format warning, in GCC and in Clang.
        if(_misfit MATCHES "^(LOG|ASSERT|GUARD)$" AND (_status EQUAL 0 OR NOT _errors MATCHES "-Werror=format|-Wformat"))
            message(FATAL_ERROR "A ${_misfit} call that does not fit its format did not fail on it${_where}:\n${_errors}")
        endif()
    endforeach()
endforeach()
