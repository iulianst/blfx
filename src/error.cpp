// blfx's error category, error codes and exception.
#include <blfx/error.hpp>

#include <memory>
#include <string>
#include <utility>

namespace blfx {

namespace {

class category final : public std::error_category {
public:
  const char* name() const noexcept override { return "blfx"; }

  std::string message(int value) const override {
    switch (static_cast<errc>(value)) {
      case errc::not_blf: return "not a BLF file";
      case errc::bad_header: return "bad file header";
      case errc::io_error: return "I/O error";
      case errc::truncated: return "data ends early";
      case errc::corrupt_container: return "corrupt log container";
      case errc::unsupported_compression: return "unsupported compression method";
      case errc::corrupt_object: return "corrupt object";
      case errc::too_large: return "too large";
      case errc::invalid_object: return "invalid object";
      case errc::invalid_argument: return "invalid argument";
      case errc::invalid_state: return "invalid state";
      case errc::not_supported: return "not supported";
      case errc::end_of_file: return "end of file";
    }
    return "unknown blfx error";
  }
};

// The text std::runtime_error carries: the category's text for the code,
// followed by the error's own message when it has one.
std::string what_text(const error& e) {
  std::string text = error_category().message(static_cast<int>(e.code));
  if (!e.message.empty()) {
    text += ": ";
    text += e.message;
  }
  return text;
}

}  // namespace

exception::exception(error e)
    : std::runtime_error(what_text(e)), err_(std::make_shared<const error>(std::move(e))) {}

const error& exception::err() const noexcept { return *err_; }

const std::error_category& error_category() noexcept {
  static const category instance;
  return instance;
}

std::error_code make_error_code(errc code) noexcept {
  return {static_cast<int>(code), error_category()};
}

}  // namespace blfx
