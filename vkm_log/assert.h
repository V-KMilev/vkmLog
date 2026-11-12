#pragma once

#include "vkm_log/logger.h"

namespace Vkm::Log {

/**
 * @brief Stop the program where a check failed: break into the debugger on Windows, abort elsewhere.
 *
 * A caller logs why first, at Fatal, which no level holds back. On Windows the breakpoint ends the program as a crash does, unless a debugger is attached; continuing the run there returns from it.
 */
void stopProgram();

/**
 * @brief What VKM_ASSERT calls when its condition is false: log it at Fatal, which no level holds back, then stopProgram.
 *
 * @param suffix    The asserting code's VKM_LOG_SUFFIX, so the line says whose it is.
 * @param category  The asserting code's VKM_LOG_CATEGORY.
 * @param condition The condition as written.
 * @param file      Where it failed.
 * @param line      The line in @p file.
 * @param format    printf's, saying why the condition must hold, with the arguments after it.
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
 * @brief What VKM_GUARD calls when its condition is false: where @p asserts, as assertFail; elsewhere log it at Error, in the words assertFail would, and return.
 *
 * @param asserts   Whether asserts run in the guarding file: its ASSERTS.
 * @param suffix    The guarding code's VKM_LOG_SUFFIX.
 * @param category  The guarding code's VKM_LOG_CATEGORY.
 * @param condition The condition as written.
 * @param file      Where it failed.
 * @param line      The line in @p file.
 * @param format    printf's, saying why the condition must hold, with the arguments after it.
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

/// Whether VKM_ASSERT runs its check in this file, for a test to ask of the code it tests: where the build turns VKM_LOG_ASSERTS on, which the library's target carries to every file that links it, or NDEBUG is not defined; elsewhere an assert is compiled, its reason checked against its format, and never run.
#if defined(VKM_LOG_ASSERTS) || !defined(NDEBUG)
constexpr bool ASSERTS = true;
#else
constexpr bool ASSERTS = false;
#endif

} // namespace Vkm::Log

// What a failed VKM_ASSERT or VKM_GUARD hands on of the check: the code's suffix and category, the condition as written, its file and line.
#define VKM_LOG_DETAIL_CHECK(written) \
    VKM_LOG_SUFFIX, VKM_LOG_DETAIL_CATEGORY(VKM_LOG_CATEGORY), written, __FILE__, __LINE__

/**
 * @brief Stop the program, saying why, when @p condition is false, where ASSERTS says asserts run.
 *
 *     VKM_ASSERT(index < count, "slot %u of %zu", index, count);
 *
 * @param condition Checked once; where asserts do not run, not evaluated, so it has no side effects.
 * @param ...       A printf format saying why it must hold, and its arguments: required in every build, and checked against each other under -Wformat.
 */
#define VKM_ASSERT(condition, ...)                                                    \
    do {                                                                              \
        if (Vkm::Log::ASSERTS && !(condition)) {                                      \
            Vkm::Log::assertFail(VKM_LOG_DETAIL_CHECK(#condition), __VA_ARGS__);      \
        }                                                                             \
    } while (0)

/**
 * @brief A guard on a public input or a destructive operation, where the code goes on after the check in a build without asserts: where ASSERTS says asserts run, VKM_ASSERT; elsewhere a false @p condition is logged at Error, in the words a failed assert's line has, and the guard yields false, a constant, so the compiler knows the code a refused guard skips holds @p condition.
 *
 *     if (!VKM_GUARD(index < count, "slot %u of %zu", index, count)) return;
 *
 * @param condition Evaluated once, in every build.
 * @param ...       A printf format saying why it must hold, and its arguments, as VKM_ASSERT's.
 * @return Whether @p condition holds, as a bool.
 */
#define VKM_GUARD(condition, ...) \
    ((condition) ? true : (Vkm::Log::guardFail(Vkm::Log::ASSERTS, VKM_LOG_DETAIL_CHECK(#condition), __VA_ARGS__), false))
