# libFuzzer targets (Clang only, with the address sanitizer; the root
# CMakeLists.txt refuses any other compiler, a BLFX_SANITIZE without
# address and a shared blfx): the read targets fuzz_reader, fuzz_decode,
# fuzz_zlib_container and fuzz_cabi, and the write targets fuzz_writer and
# fuzz_cabi_write, which write their input as objects and read the file
# back from memory. Each target is a plain LLVMFuzzerTestOneInput
# function linked with -fsanitize=fuzzer and the BLFX_SANITIZE sanitizers;
# blfx itself is built with -fsanitize=fuzzer-no-link for coverage.
#
# The seed corpus is made at build time by make_corpus into
# ${CMAKE_CURRENT_BINARY_DIR}/corpus/generated/<target>/: files written
# with blfx's own writer (every object type, every compression level), some
# with a closing tail, comment attributes and a seek index appended by make_corpus
# itself. Only corpus/generated is replaced when make_corpus changes; any
# other directory under corpus/ is left alone. No seed comes from anywhere
# else, and nothing here is part of the source tree.
#
# Run, for example (new inputs go to the first directory, a crash input to
# the artifact prefix; keep both outside the source tree):
#   fuzz_reader -max_total_time=60 -rss_limit_mb=2048 -artifact_prefix=<artifact dir>/
#       <work dir> corpus/generated/fuzz_reader

function(blfx_add_fuzzer name)
  add_executable(${name} ${ARGN})
  target_link_libraries(${name} PRIVATE blfx::blfx)
  target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR})
  blfx_set_warnings(${name})
  blfx_enable_sanitizers(${name})
  target_compile_options(${name} PRIVATE -fsanitize=fuzzer)
  target_link_options(${name} PRIVATE -fsanitize=fuzzer)
  if(BLFX_WITH_C_ABI)
    target_compile_definitions(${name} PRIVATE BLFX_FUZZ_C_ABI=1)
  else()
    target_compile_definitions(${name} PRIVATE BLFX_FUZZ_C_ABI=0)
  endif()
endfunction()

blfx_add_fuzzer(fuzz_reader fuzz_reader.cpp)
blfx_add_fuzzer(fuzz_decode fuzz_decode.cpp)
blfx_add_fuzzer(fuzz_zlib_container fuzz_zlib_container.cpp)
blfx_add_fuzzer(fuzz_writer fuzz_writer.cpp)
if(BLFX_WITH_C_ABI)
  blfx_add_fuzzer(fuzz_cabi fuzz_cabi.cpp)
  blfx_add_fuzzer(fuzz_cabi_write fuzz_cabi_write.cpp)
else()
  message(STATUS "fuzz_cabi and fuzz_cabi_write not built: BLFX_WITH_C_ABI is OFF")
endif()

# The seed corpus generator: an ordinary program (no libFuzzer main).
add_executable(make_corpus make_corpus.cpp)
target_link_libraries(make_corpus PRIVATE blfx::blfx)
target_include_directories(make_corpus PRIVATE ${PROJECT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR})
blfx_set_warnings(make_corpus)
blfx_enable_sanitizers(make_corpus)
if(BLFX_WITH_C_ABI)
  target_compile_definitions(make_corpus PRIVATE BLFX_FUZZ_C_ABI=1)
else()
  target_compile_definitions(make_corpus PRIVATE BLFX_FUZZ_C_ABI=0)
endif()

set(_blfx_corpus_dir ${CMAKE_CURRENT_BINARY_DIR}/corpus/generated)
set(_blfx_corpus_stamp ${_blfx_corpus_dir}/.made)
add_custom_command(
  OUTPUT ${_blfx_corpus_stamp}
  COMMAND ${CMAKE_COMMAND} -E rm -rf ${_blfx_corpus_dir}
  COMMAND make_corpus ${_blfx_corpus_dir}
  COMMAND ${CMAKE_COMMAND} -E touch ${_blfx_corpus_stamp}
  DEPENDS make_corpus
  COMMENT "Writing the fuzz seed corpus"
  VERBATIM)
add_custom_target(blfx_fuzz_corpus ALL DEPENDS ${_blfx_corpus_stamp})
