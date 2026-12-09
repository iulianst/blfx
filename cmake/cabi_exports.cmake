# The functions of the binlog-compatible C interface, by name: the one list
# the source-compatibility test is made from, and with BLFX_EXT_FUNCTIONS
# below the module-definition file of a 32-bit Windows blfx DLL
# (docs/format-notes.md section 20).
set(BLFX_CABI_FUNCTIONS
  BLCreateFile
  BLCreateFileW
  BLCreateFileEx
  BLCreateFileExW
  BLCreateFileEx2
  BLCreateFileEx2W
  BLCreateFileEx3W
  BLCloseHandle
  BLSetApplication
  BLSetWriteOptions
  BLSetMeasurementStartTime
  BLSetMeasurementStartTime2
  BLWriteObject
  BLFlushFileBuffers
  BLSetCommentAttributeString
  BLWriteMetadata
  BLPeekObject
  BLPeekTimestamp
  BLSkipObject
  BLReadObjectSecure
  BLReadObject
  BLFreeObject
  BLSeekTime
  BLEnumMetadata
  BLGetFileStatistics
  BLGetFileStatisticsEx
  BLGetNumCommentAttributes
  BLGetCommentAttributeName
  BLGetCommentAttributeString)

# blfx's own C functions (blfx/blfx_ext.h), kept apart from the list above,
# which names exactly binlog_compat.h's functions. Exported the same way.
set(BLFX_EXT_FUNCTIONS
  blfx_set_sync_on_close)

# blfx_write_cabi_def(<file>): a module-definition file exporting each
# function of both lists under its plain name. MSVC exports an extern "C" __stdcall
# function as _Name@N on 32-bit Windows when it is marked dllexport; listed
# here instead (with BLFX_C_API empty), it is exported as Name only.
function(blfx_write_cabi_def file)
  set(content "EXPORTS\n")
  foreach(name IN LISTS BLFX_CABI_FUNCTIONS BLFX_EXT_FUNCTIONS)
    string(APPEND content "  ${name}\n")
  endforeach()
  file(CONFIGURE OUTPUT "${file}" CONTENT "${content}" @ONLY)
endfunction()

# blfx_write_ext_function_list(<file>): BLFX_EXT_FUNCTIONS as a C++ include,
# one BLFX_EXT_FUNCTION(Name) line each, for the export-name test.
function(blfx_write_ext_function_list file)
  set(content "")
  foreach(name IN LISTS BLFX_EXT_FUNCTIONS)
    string(APPEND content "BLFX_EXT_FUNCTION(${name})\n")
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
