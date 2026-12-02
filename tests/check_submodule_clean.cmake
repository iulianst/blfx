# Fails unless `git status --porcelain` in SUBMODULE_DIR succeeds and prints
# nothing: building the vendored zlib must never modify the submodule.
execute_process(
  # Line endings and file modes are normalised, so a checkout seen through
  # another platform's git (WSL reading a Windows CRLF tree) is not "modified".
  COMMAND ${GIT_EXECUTABLE} -c core.autocrlf=input -c core.filemode=false
          -C ${SUBMODULE_DIR} status --porcelain
  RESULT_VARIABLE rc
  OUTPUT_VARIABLE out
  ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "git status failed in ${SUBMODULE_DIR} (exit ${rc}):\n${err}")
endif()
if(NOT out STREQUAL "")
  message(FATAL_ERROR "the submodule ${SUBMODULE_DIR} was modified:\n${out}")
endif()
message(STATUS "${SUBMODULE_DIR} is clean")
