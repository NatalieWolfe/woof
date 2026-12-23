#include <cstdint>
#include <memory>
#include <string>

#include "google/protobuf/compiler/code_generator.h"
#include "google/protobuf/compiler/plugin.h"
#include "google/protobuf/descriptor.h"
#include "google/protobuf/descriptor.pb.h"
#include "google/protobuf/io/printer.h"
#include "google/protobuf/io/zero_copy_stream.h"

#include "service/protoc/cc_generator.h"
#include "service/protoc/header_generator.h"
#include "service/protoc/naming.h"

namespace woof::protoc {
namespace {

// Writes content verbatim to a protoc-managed output file.
bool _write_generated_file(
    google::protobuf::compiler::GeneratorContext* context,
    const std::string& filename,
    const std::string& content,
    std::string* error) {
  std::unique_ptr<google::protobuf::io::ZeroCopyOutputStream> stream(
      context->Open(filename));
  if (!stream) {
    *error = "Failed to open output file: " + filename;
    return false;
  }
  google::protobuf::io::Printer printer(stream.get(), '$');
  printer.PrintRaw(content);
  if (printer.failed()) {
    *error = "Failed while writing output file: " + filename;
    return false;
  }
  return true;
}

class _woof_code_generator final :
    public google::protobuf::compiler::CodeGenerator {
public:
  std::uint64_t GetSupportedFeatures() const override {
    return FEATURE_PROTO3_OPTIONAL | FEATURE_SUPPORTS_EDITIONS;
  }

  google::protobuf::Edition GetMinimumEdition() const override {
    return google::protobuf::Edition::EDITION_PROTO2;
  }

  google::protobuf::Edition GetMaximumEdition() const override {
    return google::protobuf::Edition::EDITION_2024;
  }

  bool Generate(
      const google::protobuf::FileDescriptor* file,
      const std::string& /*parameter*/,
      google::protobuf::compiler::GeneratorContext* generator_context,
      std::string* error) const override {
    std::string header_content;
    if (!generate_header(file, &header_content, error)) { return false; }

    std::string cc_content;
    if (!generate_cc(file, &cc_content, error)) { return false; }

    const std::string base = strip_proto_extension(file->name());
    if (!_write_generated_file(
            generator_context, base + ".woof.h", header_content, error)) {
      return false;
    }
    return _write_generated_file(
        generator_context, base + ".woof.cc", cc_content, error);
  }
};

} // namespace
} // namespace woof::protoc

int main(int argc, char* argv[]) {
  woof::protoc::_woof_code_generator generator;
  return google::protobuf::compiler::PluginMain(argc, argv, &generator);
}
