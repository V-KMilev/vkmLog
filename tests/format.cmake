# A LOG_*, VKM_ASSERT or VKM_GUARD call whose arguments do not fit its format is caught by the compiler, and so is an assert or a guard that gives no reason, whether NDEBUG is defined or not: the fixture compiles clean as written under -Wpedantic, fails under -Werror=format with any of them given arguments its format does not take, and fails with a bare assert or guard, and with a category spelled like a level, given to a _C macro or as the file's VKM_LOG_CATEGORY, which a log call alone and an assert alone each carry (cmake -P, -DCXX=<compiler> -DSOURCE_DIR=<the library's root> -DFIXTURE=<fixture>).

# Run with -P, which sets no policies.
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
        # A call with no reason must fail on its own, not on the empty "..." that C++17's pedantic refuses.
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
        # The format warning by its flag: GCC's -Werror=format=, Clang's -Wformat. Any other error fails too.
        if(_misfit MATCHES "^(LOG|ASSERT|GUARD)$" AND (_status EQUAL 0 OR NOT _errors MATCHES "-Werror=format|-Wformat"))
            message(FATAL_ERROR "A ${_misfit} call that does not fit its format did not fail on it${_where}:\n${_errors}")
        endif()
    endforeach()
endforeach()
