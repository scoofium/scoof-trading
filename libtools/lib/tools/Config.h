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
