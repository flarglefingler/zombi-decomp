# `ninja zombi_data` on Windows and Linux (SdlPlatform.cmake), once: resources/Data in the package becomes a link to the user's
# game Data folder, so the 21 GB folder is neither copied nor duplicated. SRC: the Data folder; DEST: resources/Data; STAMP:
# written when done. A symbolic link on Linux, a directory junction on Windows (a junction needs no privilege; a symbolic
# link there needs Developer Mode or an administrator). Ours, not the original's. Unverified: the Linux half is not run here.
file(REAL_PATH "${SRC}" SRC)  # a link to the folder: its target
if(NOT IS_DIRECTORY "${SRC}")
  message(FATAL_ERROR "zombi_data: no Data folder at ${SRC}\n"
                      "Configure with -DZD_DATA_SOURCE=<the game's Data folder> and build zombi_data again, "
                      "or put the Data folder next to the program, or pass --data <folder>.")
endif()

if(EXISTS "${DEST}")
  file(TOUCH "${STAMP}")
  return()
endif()

get_filename_component(resources "${DEST}" DIRECTORY)
file(MAKE_DIRECTORY "${resources}")
if(CMAKE_HOST_WIN32)
  file(TO_NATIVE_PATH "${DEST}" nativeDest)
  file(TO_NATIVE_PATH "${SRC}" nativeSource)
  execute_process(COMMAND cmd /c mklink /J "${nativeDest}" "${nativeSource}" RESULT_VARIABLE linked OUTPUT_QUIET)
  if(NOT linked EQUAL 0)
    message(FATAL_ERROR "zombi_data: could not make the junction ${nativeDest} -> ${nativeSource}")
  endif()
else()
  file(CREATE_LINK "${SRC}" "${DEST}" SYMBOLIC RESULT linked)
  if(NOT linked EQUAL 0)
    message(FATAL_ERROR "zombi_data: could not link ${DEST} to ${SRC}: ${linked}")
  endif()
endif()

file(TOUCH "${STAMP}")
message(STATUS "zombi_data: ${DEST} -> ${SRC}")
