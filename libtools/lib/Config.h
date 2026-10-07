#pragma once

// Lets an empty member (like std::allocator) take no space in the enclosing class. MSVC, and
// clang targeting the MSVC ABI (which also defines _MSC_VER), ignore the standard spelling.
#if defined(_MSC_VER)
#define SCOOF_NO_UNIQUE_ADDRESS [[msvc::no_unique_address]]
#else
#define SCOOF_NO_UNIQUE_ADDRESS [[no_unique_address]]
#endif
