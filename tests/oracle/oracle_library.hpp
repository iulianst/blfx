// The licensed library the differential test compares blfx with, loaded at
// run time from the path in the environment variable BLFX_ORACLE_LIBRARY
// (tests only, local only).
//
// Every function is resolved by its plain name and called through a pointer
// typed by blfx's own declarations (blfx/binlog_compat.h): no header of the
// other library is included, and nothing links to it. Before any call, the
// guard checks that no resolved function is blfx's own function of the same
// name and that each lies in the loaded file, so that the test cannot
// compare blfx with itself.
#ifndef BLFX_TESTS_ORACLE_ORACLE_LIBRARY_HPP
#define BLFX_TESTS_ORACLE_ORACLE_LIBRARY_HPP

#include <blfx/binlog_compat.h>

#include <cstdint>
#include <string>

namespace blfx::test::oracle {

// The C interface's functions, each as a pointer of blfx's declared type.
// X(member, function) for every function the test calls.
#define BLFX_ORACLE_FUNCTIONS(X)                                \
  X(create_file, BLCreateFile)                                  \
  X(create_file_w, BLCreateFileW)                               \
  X(create_file_ex, BLCreateFileEx)                             \
  X(create_file_ex_w, BLCreateFileExW)                          \
  X(create_file_ex2, BLCreateFileEx2)                           \
  X(create_file_ex2_w, BLCreateFileEx2W)                        \
  X(close_handle, BLCloseHandle)                                \
  X(set_application, BLSetApplication)                          \
  X(set_write_options, BLSetWriteOptions)                       \
  X(set_measurement_start_time, BLSetMeasurementStartTime)      \
  X(write_object, BLWriteObject)                                \
  X(flush_file_buffers, BLFlushFileBuffers)                     \
  X(set_comment_attribute_string, BLSetCommentAttributeString)  \
  X(peek_object, BLPeekObject)                                  \
  X(peek_timestamp, BLPeekTimestamp)                            \
  X(skip_object, BLSkipObject)                                  \
  X(read_object_secure, BLReadObjectSecure)                     \
  X(read_object, BLReadObject)                                  \
  X(free_object, BLFreeObject)                                  \
  X(seek_time, BLSeekTime)                                      \
  X(get_file_statistics, BLGetFileStatistics)                   \
  X(get_file_statistics_ex, BLGetFileStatisticsEx)              \
  X(get_num_comment_attributes, BLGetNumCommentAttributes)      \
  X(get_comment_attribute_name, BLGetCommentAttributeName)      \
  X(get_comment_attribute_string, BLGetCommentAttributeString)

// The functions only the library version writing 5090200 at header 0x08
// has (the version writing 5050600 resolves none of them by name). Resolved
// in a second phase, after the version probe has found 5090200; null in
// the base set's api and on the other version.
#define BLFX_ORACLE_FUNCTIONS_59(X)   X(set_measurement_start_time_2, BLSetMeasurementStartTime2)

// Functions both library versions have that blfx's C interface does not
// declare (docs/format-notes.md §22): their pointer types are spelled
// here from the argument and result kinds observed in the reference
// interface and described by the library manual, not from a declaration. Resolved with the base set; blfx_api() leaves them null, and
// the guard checks only that each lies in the loaded file.
// X(member, function, type).
extern "C" {
typedef std::int32_t(BLFX_CALLBACK_CALL* metadata_callback)(const char* data, std::uint32_t length,
                                                             std::uint8_t type, void* argument);
typedef std::int32_t(BLFX_CALL* write_metadata_function)(void* handle, const char* data, std::uint32_t length,
                                                         std::uint8_t type);
typedef std::int32_t(BLFX_CALL* enum_metadata_function)(void* handle, metadata_callback callback, void* argument);
}

#define BLFX_ORACLE_FUNCTIONS_REFERENCE_ONLY(X)    \
  X(write_metadata, BLWriteMetadata, write_metadata_function) \
  X(enum_metadata, BLEnumMetadata, enum_metadata_function)

struct api {
#define BLFX_ORACLE_MEMBER(member, function) decltype(&function) member = nullptr;
  BLFX_ORACLE_FUNCTIONS(BLFX_ORACLE_MEMBER)
  BLFX_ORACLE_FUNCTIONS_59(BLFX_ORACLE_MEMBER)
#undef BLFX_ORACLE_MEMBER
#define BLFX_ORACLE_TYPED_MEMBER(member, function, type) type member = nullptr;
  BLFX_ORACLE_FUNCTIONS_REFERENCE_ONLY(BLFX_ORACLE_TYPED_MEMBER)
#undef BLFX_ORACLE_TYPED_MEMBER
};

// blfx's own functions (linked statically into the test); the
// reference-only ones null.
api blfx_api();

// The loaded library. Loaded on the first call of library(), never at
// static initialisation, and kept loaded until the process ends (blocks a
// read of it handed out are left to the process's end, never freed after
// the library is gone).
class loaded_library {
public:
  // The library, or null with `problem` saying why (the variable unset or
  // empty, the file not loadable, a function missing, or the guard failed).
  static const loaded_library* get(std::string& problem);

  const api& functions() const noexcept { return functions_; }

  // The base set plus BLFX_ORACLE_FUNCTIONS_59, resolved once on the first
  // call (phase 2), each checked by the same guard; null with `problem`
  // saying why when one is missing or fails it. Call it only after the
  // version probe found 5090200.
  const api* functions_59(std::string& problem) const;

private:
  loaded_library() = default;
  static loaded_library* load(std::string& problem);
  std::string guard_problem() const;
  std::string guard_problem_59(const api& a) const;

  void* handle_ = nullptr;
  api functions_;
};

}  // namespace blfx::test::oracle

#endif
