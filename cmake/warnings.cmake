# blfx_set_warnings(<target>): the project's warning flags on one of its own
# targets. MSVC is also true for clang-cl, which takes the MSVC-style flags.
function(blfx_set_warnings target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    if(BLFX_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE /WX)
    endif()
  else()
    target_compile_options(${target} PRIVATE
      -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wcast-align
      $<$<COMPILE_LANGUAGE:CXX>:-Wold-style-cast>)
    if(BLFX_WARNINGS_AS_ERRORS)
      target_compile_options(${target} PRIVATE -Werror)
    endif()
  endif()
endfunction()
