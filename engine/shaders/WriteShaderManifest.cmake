# Writes shaders/shaders.manifest (the shader manifest of wave 8d, docs/after-finishing/wave8-logging-parity.md 3.4): what
# the build made, so the renderer's start-up check (src/Host/Render/ShaderManifest.h) can say that the libraries it loads
# are the ones this build made. Run as a script (`cmake -P`) by the custom command of engine/shaders/Shaders.cmake, after
# every library is built. The format is the one ShaderManifest.cpp reads, one record to a line, fields separated by blanks:
#
#   ZOMBI shader manifest 1
#   tool <name> <version words>              each tool of the chain, as it reported itself at configure time
#   library <name> <library sha256> <hlsl sha256>     the installed library's bytes, and the library's HLSL source's
#   header <path under shaders/> <sha256>             every .hlsli the sources include (one line each, in path order)
#   entry <library> <function> <stage> <flags|-> <sha256>   an entry point, and the generated source it was compiled from
#
# The hash the start-up check compares is the library's (the only file the app ships); the source's, the headers' and the
# generated source's are what a build says it made them from (a bug report, a diff between two builds).
#
# Arguments (-D): TABLE (the file of rows "<library>|<function:stage[:flag...]>,..." Shaders.cmake writes from
# ZD_SHADER_LIBRARY_TABLE), SHADER_DIR (engine/shaders), WORK (the build's per-entry files: <WORK>/<library>/<function>
# <GENERATED_EXTENSION>), GENERATED_EXTENSION, LIBRARY_DIR (where the libraries are installed, <LIBRARY_DIR>/<library>
# <LIBRARY_EXTENSION>), LIBRARY_EXTENSION, TOOLS (the tool lines joined with `|`), OUT.
foreach(variable TABLE SHADER_DIR WORK GENERATED_EXTENSION LIBRARY_DIR LIBRARY_EXTENSION OUT)
  if(NOT DEFINED ${variable})
    message(FATAL_ERROR "WriteShaderManifest.cmake: -D${variable}= is missing")
  endif()
endforeach()

set(text "ZOMBI shader manifest 1\n")
string(REPLACE "|" ";" tools "${TOOLS}")
foreach(tool ${tools})
  string(APPEND text "tool ${tool}\n")
endforeach()

file(READ ${TABLE} table)
string(REPLACE "\n" ";" rows "${table}")
set(libraryLines)
set(entryLines)
foreach(row ${rows})
  if(row STREQUAL "")
    continue()
  endif()
  string(FIND "${row}" "|" bar)
  string(SUBSTRING "${row}" 0 ${bar} name)
  math(EXPR after "${bar} + 1")
  string(SUBSTRING "${row}" ${after} -1 entries)

  file(SHA256 ${LIBRARY_DIR}/${name}${LIBRARY_EXTENSION} libraryHash)
  file(SHA256 ${SHADER_DIR}/${name}.hlsl sourceHash)
  list(APPEND libraryLines "library ${name} ${libraryHash} ${sourceHash}")

  string(REPLACE "," ";" entryList "${entries}")
  foreach(entry ${entryList})
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 function)
    list(GET parts 1 stage)
    list(LENGTH parts partCount)
    set(flags "-")
    if(partCount GREATER 2)
      list(SUBLIST parts 2 -1 flagList)
      list(JOIN flagList "," flags)
    endif()
    file(SHA256 ${WORK}/${name}/${function}${GENERATED_EXTENSION} generatedHash)
    list(APPEND entryLines "entry ${name} ${function} ${stage} ${flags} ${generatedHash}")
  endforeach()
endforeach()

file(GLOB_RECURSE headers RELATIVE ${SHADER_DIR} ${SHADER_DIR}/*.hlsli)
list(SORT headers)
set(headerLines)
foreach(header ${headers})
  file(SHA256 ${SHADER_DIR}/${header} headerHash)
  list(APPEND headerLines "header ${header} ${headerHash}")
endforeach()

foreach(line ${libraryLines} ${headerLines} ${entryLines})
  string(APPEND text "${line}\n")
endforeach()
file(WRITE ${OUT} "${text}")
