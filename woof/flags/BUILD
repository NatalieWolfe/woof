load("@rules_cc//cc:defs.bzl", "cc_library", "cc_test")

cc_library(
    name = "fixed_string",
    hdrs = ["fixed_string.h"],
)

cc_test(
    name = "fixed_string_test",
    size = "small",
    srcs = ["fixed_string_test.cc"],
    deps = [
        ":fixed_string",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "flag_registry",
    srcs = ["flag_registry.cc"],
    hdrs = ["flag_registry.h"],
    deps = [
        ":fixed_string",
    ],
)

cc_test(
    name = "flag_registry_test",
    size = "small",
    srcs = ["flag_registry_test.cc"],
    deps = [
        ":flag_registry",
        "@googletest//:gtest_main",
    ],
)

cc_library(
    name = "parser",
    srcs = ["parser.cc"],
    hdrs = ["parser.h"],
    implementation_deps = [
        "@abseil-cpp//absl/flags:parse",
        "@abseil-cpp//absl/flags:reflection",
    ],
    deps = [
        ":flag_registry",
    ],
)

cc_test(
    name = "parser_test",
    size = "small",
    srcs = ["parser_test.cc"],
    deps = [
        ":flag_registry",
        ":parser",
        "@googletest//:gtest_main",
    ],
)

cc_test(
    name = "absl_interop_test",
    size = "small",
    srcs = ["absl_interop_test.cc"],
    deps = [
        ":flag_registry",
        ":parser",
        "@abseil-cpp//absl/flags:flag",
        "@googletest//:gtest_main",
    ],
)
