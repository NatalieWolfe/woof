# Woof — Agent Repository Guide

`woof` is a C++23 coroutine gRPC server framework built with Bazel `9.4.0`
(`.bazelversion`), Bzlmod (`MODULE.bazel`), and BoringSSL (`.bazelrc`).

Before editing code, scripts, `BUILD` files, or Markdown docs, follow
`STYLE_GUIDE.md` (symlinked at `.gemini/styleguide.md`) and `.clang-format`
for C++23 naming, Doxygen comments, includes, Bazel conventions, and 80-column
line wrapping.

## Build, Test & Format

- **Full test suite**: `bazel test //...` (CI runs
  `bazel test --config=ci //...` with `--compilation_mode=opt`).
- **Foundation smoke test**: `bazel test //:foundation_smoke_test`.
- **Formatting** (`.github/workflows/ci.yml`):
  `find . -name "*.cc" -o -name "*.h" |
  xargs -r clang-format-20 --dry-run --Werror`
  (or `clang-format --dry-run --Werror` locally).

## Architectural Conventions

- **gRPC header isolation**: Public headers under `woof/`, user handler code,
  and generated `*.woof.h` headers must never transitively `#include`
  `<grpcpp/...>`, `<grpc/...>`, or `*.grpc.pb.h`. Keep gRPC includes inside
  `.cc` files and private `implementation_deps`.
- **Alwayslink registrations**: `cc_library` targets that statically register
  `woof::config`, `woof::handler`, or `woof::context_registry` instances must
  set `alwayslink = True`.
- **DAMP `BUILD` files**: List `srcs`, `hdrs`, and `deps` explicitly on each
  target; avoid `COMMON_DEPS` variables or list comprehensions in `BUILD`
  files.

## Repository Layout

- **`woof/`**: Core C++23 runtime subsystems:
  - `woof/errors/`: Canonical `woof::status_code`, `woof::status_error`, and
    internal gRPC status mapping.
  - `woof/flags/`: `fixed_string`, `flag_registry`, CLI parser with Abseil
    pass-through interop, and `scoped_flag_override`.
  - `woof/co/`: `scheduler`, `inline_scheduler`, `event_engine_scheduler`,
    lazy `woof::future`, `sync_wait`, `when_all`, `sleep_for`, and `yield`.
  - `woof/context/`: `dependencies`, `server_context`, `request_context`,
    `context_registry`, and DAG `context_container`.
  - `woof/service/`: `config`, `cancellation`, `rpc_metadata`, `call_options`,
    `handler`, `credentials_provider`, `rpc_observer`, `grpc_bridge`, and
    `server`.
  - `woof/testing/`: In-process `woof::testing::test_server` harness.
- **`service/`**: Bazel Starlark rules (`defs.bzl`: `woof_manifest`,
  `woof_node_type`, `woof_grpc`, `woof_node`, `woof_server`,
  `woof_service_client`), `proto/manifest.proto`, `protoc/` (`protoc-gen-woof`
  plugin generating `.woof.h`/`.woof.cc`), and `tests/`.
- **`examples/echo/`**: End-to-end echo service example (`proto/`, `service/`,
  `server/`, `client/`, and `echo_integration_test`).
- **Foundation & CI**: `.github/workflows/ci.yml`, `.gemini/styleguide.md`,
  `STYLE_GUIDE.md`, `.clang-format`, `AGENTS.md`, `BUILD`.
