# The functions of the binlog-compatible C interface, by name: the one list
# the module-definition file of a 32-bit Windows blfx DLL and the
# source-compatibility test are made from (docs/format-notes.md section 20).
set(BLFX_CABI_FUNCTIONS
  BLCreateFile
  BLCreateFileW
  BLCreateFileEx
  BLCreateFileExW
  BLCreateFileEx2
  BLCreateFileEx2W
  BLCloseHandle
  BLSetApplication
  BLSetWriteOptions
  BLSetMeasurementStartTime
  BLWriteObject
  BLFlushFileBuffers
  BLSetCommentAttributeString
  BLPeekObject
  BLPeekTimestamp
  BLSkipObject
  BLReadObjectSecure
  BLReadObject
  BLFreeObject
  BLSeekTime
  BLGetFileStatistics
  BLGetFileStatisticsEx
  BLGetNumCommentAttributes
  BLGetCommentAttributeName
  BLGetCommentAttributeString)

# blfx_write_cabi_def(<file>): a module-definition file exporting each
# function under its plain name. MSVC exports an extern "C" __stdcall
# function as _Name@N on 32-bit Windows when it is marked dllexport; listed
# here instead (with BLFX_C_API empty), it is exported as Name only.
function(blfx_write_cabi_def file)
  set(content "EXPORTS\n")
  foreach(name IN LISTS BLFX_CABI_FUNCTIONS)
    string(APPEND content "  ${name}\n")
  endforeach()
  file(CONFIGURE OUTPUT "${file}" CONTENT "${content}" @ONLY)
endfunction()

# blfx_write_cabi_function_list(<file>): the same list as a C++ include, one
# BLFX_CABI_FUNCTION(Name) line each, for the source-compatibility test.
function(blfx_write_cabi_function_list file)
  set(content "")
  foreach(name IN LISTS BLFX_CABI_FUNCTIONS)
    string(APPEND content "BLFX_CABI_FUNCTION(${name})\n")
  endforeach()
  file(CONFIGURE OUTPUT "${file}" CONTENT "${content}" @ONLY)
endfunction()
