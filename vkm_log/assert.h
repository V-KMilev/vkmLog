#pragma once

#include "vkm_log/logger.h"

namespace Vkm::Log {

/**
 * @brief Break into the debugger on Windows, abort elsewhere; nothing is logged.
 *
 * On Windows without a debugger, the breakpoint ends the program like a crash. If a debugger continues the run, this returns.
 */
void stopProgram();

/**
 * @brief Log a failed condition at Fatal and stop the program; VKM_ASSERT calls it.
 *
 * @param suffix    The VKM_LOG_SUFFIX of the code with the assert.
 * @param category  The VKM_LOG_CATEGORY of the code with the assert.
 * @param condition The condition as the code spells it.
 * @param file      The file of the assert.
 * @param line      The line in @p file.
 * @param format    A printf format that says why the condition must hold, and its arguments.
 */
void assertFail(
    const char* suffix,
    const char* category,
    const char* condition,
    const char* file,
    int line,
    const char* format,
    ...
) VKM_LOG_PRINTF(6, 7);

/**
 * @brief Log a failed condition, and stop the program where asserts run; VKM_GUARD calls it.
 *
 * Where asserts run, it is assertFail. Elsewhere it logs the same words at Error and returns.
 *
 * @param asserts   The ASSERTS of the file with the guard.
 * @param suffix    The VKM_LOG_SUFFIX of the code with the guard.
 * @param category  The VKM_LOG_CATEGORY of the code with the guard.
 * @param condition The condition as the code spells it.
 * @param file      The file of the guard.
 * @param line      The line in @p file.
 * @param format    A printf format that says why the condition must hold, and its arguments.
 */
void guardFail(
    bool asserts,
    const char* suffix,
    const char* category,
    const char* condition,
    const char* file,
    int line,
    const char* format,
    ...
) VKM_LOG_PRINTF(7, 8);

/**
 * @brief Whether VKM_ASSERT checks its condition in this file.
 *
 * It does when the build turns VKM_LOG_ASSERTS on, for every file that links the library, or when NDEBUG is not defined. Elsewhere an assert is compiled but never runs.
 */
#if defined(VKM_LOG_ASSERTS) || !defined(NDEBUG)
constexpr bool ASSERTS = true;
#else
constexpr bool ASSERTS = false;
#endif

} // namespace Vkm::Log

/// What a failed VKM_ASSERT or VKM_GUARD passes on about the check.
#define VKM_LOG_DETAIL_CHECK(written) \
    VKM_LOG_SUFFIX, VKM_LOG_DETAIL_CATEGORY(VKM_LOG_CATEGORY), written, __FILE__, __LINE__

/**
 * @brief Log the reason and stop the program when @p condition is false, where asserts run (ASSERTS).
 *
 *     VKM_ASSERT(index < count, "slot %u of %zu", index, count);
 *
 * @param condition Not evaluated where asserts do not run, so it must have no side effects.
 * @param ...       A printf format that says why the condition must hold, and its arguments. Required, and checked, in every build.
 */
#define VKM_ASSERT(condition, ...)                                                    \
    do {                                                                              \
        if (Vkm::Log::ASSERTS && !(condition)) {                                      \
            Vkm::Log::assertFail(VKM_LOG_DETAIL_CHECK(#condition), __VA_ARGS__);      \
        }                                                                             \
    } while (0)

/**
 * @brief Check a public input or the conditions of a destructive operation, and tell the code whether to go on.
 *
 * Where asserts run (ASSERTS), it is VKM_ASSERT. Elsewhere a false condition is logged at Error, and the guard is false. That false is a constant, so the compiler knows that the condition holds in the code that a failed guard skips.
 *
 *     if (!VKM_GUARD(index < count, "slot %u of %zu", index, count)) return;
 *
 * @param condition Evaluated once, in every build.
 * @param ...       As for VKM_ASSERT.
 * @return Whether @p condition holds, as a bool.
 */
#define VKM_GUARD(condition, ...) \
    ((condition) ? true : (Vkm::Log::guardFail(Vkm::Log::ASSERTS, VKM_LOG_DETAIL_CHECK(#condition), __VA_ARGS__), false))
