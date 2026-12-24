#pragma once

// Lets an empty member (like std::allocator) take no space in the enclosing class. MSVC, and
// clang targeting the MSVC ABI (which also defines _MSC_VER), ignore the standard spelling.
#if defined(_MSC_VER)
#define SCOOF_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define SCOOF_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif

// Inlines every call within the function into it. MSVC has no such attribute, and warns of the
// GNU spelling as of any it does not know; clang-cl takes it.
#if defined(_MSC_VER) && !defined(__clang__)
#define SCOOF_FLATTEN
#else
#define SCOOF_FLATTEN [[gnu::flatten]]
#endif

// Keeps the function out of line.
#if defined(_MSC_VER) && !defined(__clang__)
#define SCOOF_NOINLINE __declspec(noinline)
#else
#define SCOOF_NOINLINE [[gnu::noinline]]
#endif

// Tells the compiler that the condition always holds, for it to optimize by, and to warn of
// nothing that it rules out. It is not checked at run time: undefined when it does not hold. MSVC
// has not the standard spelling, and warns of it as of any attribute it does not know.
#if defined(_MSC_VER) && !defined(__clang__)
#define SCOOF_ASSUME(...) __assume(__VA_ARGS__)
#else
#define SCOOF_ASSUME(...) [[assume(__VA_ARGS__)]]
#endif
