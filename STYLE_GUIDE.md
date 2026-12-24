# Style Guide

Follow the style applied by Clang Format according to the rules described in the
.clang-format configuration file. Below are examples for specific cases to help
guide style.

## Snake Case
All C++ identifiers (functions, variables, members) and Bazel targets must use
`snake_case`. C++ classes also use `snake_case`.

**Good:**
```cpp
class server_context;
void handle_request();
int schema_version;
```
**Bad:**
```cpp
void HandleRequest();
int SchemaVersion;
```

## Variable Names
Use full words for variable names. Avoid abbreviations and single-letter
variable names except for well-established patterns (e.g. `itr`, `i`, `j`, `k`,
`lhs`, `rhs`, `str`). Use a leading underscore `_` for all private class
members, including private member variables, functions, structs, and classes.
Do not use a leading `_` on function-local definitions or `_g_` prefixes on
globals, and prefer omitting it in anonymous namespaces as well.

**Good:**
```cpp
int retry_count;
for (int i = 0; i < 10; ++i);
auto itr = buffer.begin();
class my_class {
 private:
  struct _entry {};
  void _helper();
  int _member_variable;
};
```
**Bad:**
```cpp
int ret_cnt;
int r;
auto it = buffer.begin();
class my_class {
 private:
  struct entry {};
  void helper();
  int member_variable;
};
```

## Capital Snake Case
Global constants and enum values must use `CAPITAL_SNAKE_CASE`. STL-style
type-trait variable templates (`*_v`) are an exception and use `snake_case`.

**Good:**
```cpp
constexpr int DEFAULT_PORT = 50051;
enum class credentials_mode { INSECURE, TLS, MTLS };
template <typename T>
inline constexpr bool is_chrono_duration_v = is_chrono_duration<T>::value;
```
**Bad:**
```cpp
constexpr int default_port = 50051;
template <typename T>
inline constexpr bool IS_CHRONO_DURATION_V = is_chrono_duration<T>::value;
```

## Pascal Case
Test fixtures, test case names, and Protobuf message names must use
`PascalCase`.

**Good:**
```cpp
class StatusErrorTest : public ::testing::Test {};
TEST_F(StatusErrorTest, MapsUnhandledExceptionToInternal) {};
// In .proto
message EchoRequest {};
```
**Bad:**
```cpp
class status_error_test;
TEST_F(status_error_test, maps_unhandled_exception_to_internal);
```

## Protobuf
Messages use `PascalCase`, while fields use `snake_case`.

**Good:**
```proto
message EchoRequest {
  string message_text = 1;
}
```

## Pragma Once
Use `#pragma once` for all header guards.

## Header Cleanliness
Do not use `using` declarations or `using namespace` in header files. Always
fully qualify types or matchers.

Do not expose internal functions or constants in headers just for testing. Keep
implementation details in `.cc` files and test observable behavior through the
public interface instead.

Do not put large inline functions into headers to avoid creating .cc files.
Inline functions in headers should be short, one or two lines.

## Absolute Includes
Include all project files using their full path from the workspace root. Include
third-party dependency headers (such as `gtest`, `absl`, `grpcpp`, and
`google/protobuf`) using double quotes; reserve angle brackets `<...>` for C/C++
standard library and system headers.

**Good:**
```cpp
#include <string>

#include "gtest/gtest.h"
#include "woof/errors/status.h"
```
**Bad:**
```cpp
#include <gtest/gtest.h>
```

## Embedded Code In Raw Strings
Use raw string literals when embedding other languages into code. Put the
language's extension (e.g. `sql`, `proto`, `json`) into the raw string
delimiter. If the raw string is very short, it is okay to omit the extension.

**Good:**
```cpp
R"proto(
  edition = "2024";
  package woof.example;
)proto"

R"({"error": "oh no!"})"
```

## Modern C++
Follow the C++23 standard.

Prefer `std::generator`, `std::string_view`, `std::span`, and
`std::move_only_function` where appropriate. Prefer `std::unique_ptr` and
`std::shared_ptr` over raw `new`/`delete`. Use `[[nodiscard]]` for functions
where ignoring the return value is likely a bug (e.g., `empty()`, `size()`,
coroutines). Use `std::views` pipe chains.

For static registration APIs (such as flag, config, or descriptor registries),
capture `std::source_location` (defaulted to `std::source_location::current()`)
and include `file_name():line()` in diagnostic errors for duplicates or
misconfigurations.

Prefer designated initializers for aggregate structs, and omit the redundant
struct type name when passing braced initialization directly to a function or
container method (e.g. `entries.push_back({.id = id, .name = name});`).

## Reuse Existing Utilities
Prefer existing repository utilities (such as `//woof/errors:status`,
`//woof/co:future`, `//woof/flags`) and standard/third-party library helpers
(such as `absl::StatusCodeToStringView`, `std::format`) over reimplementing
equivalent helpers inline.

## Thread Safety
Classes designed for multi-threaded use should explicitly state their
thread-safety guarantees (e.g., "thread-safe," "thread-compatible," or
"internally synchronized").

Use `std::atomic` only for simple, independent counters. For complex state
transitions (e.g., coordinating head and tail in a circular buffer), prefer
`std::mutex` to ensure consistency across multiple variables.

Name helper functions that operate on mutex-protected state without acquiring
the mutex themselves with an `_unsafe` suffix, and note in their comment that
the caller must hold the mutex.

**Good:**
```cpp
// Looks up a flag descriptor by name. Caller must hold state.mutex.
flag_descriptor& find_descriptor_unsafe(
    registry_state& state, std::string_view name);
```

## Bazel Naming
All Bazel targets must be `snake_case`.

## Line Length
Limit all lines to 80 columns across C++, Bazel, shell scripts, comments, and
Markdown documentation (except unbreakable URLs or tables where wrapping breaks
rendering).

## Indentation
Use 2 spaces for indentation. Never use tabs. For wrapped lines (continuation
indentation), use 4 spaces.

**Good:**
```cpp
void function() {
  int result = very_long_function_name_causing_parameters_to_wrap(
      parameter_one, parameter_two);
}
```

## Curly Braces
Always use curly braces for blocks (if, for, while, functions) unless the entire
statement fits on a single line. Single-line bodies that fit on the same line as
their condition do not need curly braces around them. When braces are used, they
should open on the same line.

**Good:**
```cpp
if (condition) do_something();

if (some_other_longer_condition) {
  this_would_not_fit_on_the_same_line_under_80_columns();
}

void function() {
  ...
}
```

## Comments
All comments should use full sentences with correct grammar, spelling, and
punctuation. Keep comments brief and succinct. Link to external documentation
when appropriate.

**Good:**
```cpp
// The circular buffer is full. Wrap around to the beginning.
if (full()) {
  _head = 0;
}
```
**Bad:**
```cpp
// wrap around
if (full()) {
  _head = 0;
}
```

## Documentation
Use Doxygen-style comments with `/** */` for documenting functions.

**Good:**
```cpp
/**
 * @brief Starts the gRPC server and binds the listening port.
 */
void start();
```
**Bad:**
```cpp
// Starts the gRPC server and binds the listening port.
void start();
```

When a `@param` description wraps lines, all `@param` descriptions in that
block should be formatted with their description on the next line indented by 2
spaces:

```cpp
/**
 * @brief Some description.
 *
 * @param foo
 *   Some extra long comment that would not have fit within the 80 character
 *   limit on the same line as the param tag.
 * @param bar
 *   Short description that would have fit.
 */
```

Keep a blank comment line between blocks of tags.

```cpp
/**
 * @brief Description.
 *
 * @param foo    Some parameter.
 * @param fizzle Some other parameter.
 *
 * @throws std::exception - When things are bad.
 *
 * @return The thing you expect.
 */
```

For private member functions and non-public helpers (in anonymous namespaces or
`*_internal` namespaces), add at least a brief `//` line comment describing what
the helper does (including any locking preconditions); full Doxygen blocks are
not required.

## Single-line Blocks
Simple if/for/while statements may be written on a single line without braces if
they are short and clear. Single-line bodies that fit on the same line as their
condition do not need braces around them.

**Good:**
```cpp
if (!exists) return;
for (const auto& item : items) process(item);

// Wrapped even though they'd fit on one line.
if (condition) {
  do_something();
} else {
  do_something_else();
}
```

**Bad:**
```cpp
// Single-line body on same line does not need braces.
if (!exists) { return; }

if (condition)
  do_something(); // Body on new line requires braces.

// Compound conditions should be considered as a whole; wrap in braces.
if (first_condition) do_something();
else if (second_condition) do_other_thing();
else do_something_else();
```

## Auto
Avoid using `auto` when the type is not difficult to determine or specify.
`auto` is acceptable when the type is explicit (or nearly explicit) on the
right-hand side (such as `std::make_shared<x>()` or `get<x>()`), when
the exact type cannot be named (such as lambdas), or when it is overly verbose
and redundant (such as complex iterator types).

**Good:**
```cpp
auto entry = std::make_shared<callback_entry>();
auto& db = get<database>();
auto itr = buffer.begin();
const std::chrono::steady_clock::time_point now =
    std::chrono::steady_clock::now();
```

**Bad:**
```cpp
const auto now = std::chrono::steady_clock::now();
auto count = buffer.size();
```

## Parameter Validation
Validate function parameters and throw exceptions rather than silently accepting
or ignoring invalid inputs.

**Good:**
```cpp
if (!callback) {
  throw std::invalid_argument("Callback must not be empty.");
}
```

**Bad:**
```cpp
if (!callback) return {};
```

## Parameter Ordering
When a function or constructor accepts an `options` parameter, place it as the
last parameter. Only lambdas (callbacks) may be specified after `options`.

**Good:**
```cpp
void invoke_unary_rpc(
    const echo_request& request, const call_options& options = {});
void dispatch_request(
    const std::string& method,
    const call_options& options,
    std::function<void(status_code)> callback);
```

**Bad:**
```cpp
void invoke_unary_rpc(
    const call_options& options, const echo_request& request);
void dispatch_request(
    const call_options& options,
    const std::string& method,
    std::function<void(status_code)> callback);
```

## Function Decomposition
Keep functions and methods focused and concise. When a function grows long or
handles multiple distinct stages or branches, decompose each logical sub-task
into a smaller, well-named function (private member or anonymous
namespace helper).

## Bazel Target Visibility & Layout
Only add visibility rules to Bazel targets as needed. When adding a new target
that does not yet have any dependents, do not include a visibility rule. Only
use `//visibility:public` for truly general-purpose targets, like utilities in
`//woof/errors`.

Keep `BUILD` files organized: sort `cc_library` targets alphabetically (with
each `cc_test` directly next to the library it tests), placing high-level
packaging targets (such as `woof_node`) at the end when that reads more
naturally. Omit redundant target names in Bazel labels when the target name
matches its package directory (e.g. `//woof/flags` rather than
`//woof/flags:flags`). Commit `sh_test` scripts with executable (`0755`)
permissions directly rather than wrapping them in a `chmod` `genrule`.
