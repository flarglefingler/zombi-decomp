# `ninja zombi_data` (zombi_app.cmake), once: the user's game Data folder cloned into
# ZOMBI.app/Contents/Resources/Data (docs/engine.md, The game data). APFS clones (cp -c) share the
# source's blocks, so the 21 GB folder takes no extra space and copies in moments; a copy that
# would really duplicate it (another volume, where cp falls back to copying) is refused. The clone
# goes to Data.partial first and is renamed when complete, so an interrupted run never leaves a
# half Data behind. SRC: the Data folder; DEST: Contents/Resources/Data; STAMP: written when done.
file(REAL_PATH "${SRC}" SRC)  # a symbolic link to the folder: its target
if(NOT IS_DIRECTORY "${SRC}")
  message(FATAL_ERROR "zombi_data: no Data folder at ${SRC}\n"
                      "Configure with -DZD_DATA_SOURCE=<the game's Data folder> and build zombi_data again.")
endif()

if(IS_DIRECTORY "${DEST}")
  # Complete (only a finished clone is renamed to Data): the stamp was removed, by a clean
  file(TOUCH "${STAMP}")
  return()
endif()

get_filename_component(resources "${DEST}" DIRECTORY)
file(MAKE_DIRECTORY "${resources}")

# The same APFS volume, or cp -c would copy every byte
execute_process(COMMAND stat -f %d "${SRC}" OUTPUT_VARIABLE sourceVolume OUTPUT_STRIP_TRAILING_WHITESPACE)
execute_process(COMMAND stat -f %d "${resources}" OUTPUT_VARIABLE appVolume OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT sourceVolume STREQUAL appVolume)
  message(FATAL_ERROR "zombi_data: ${SRC} is on another volume than ${resources}; a clone needs both on the same "
                      "APFS volume (a copy would duplicate 21 GB). Put the Data folder next to ZOMBI.app instead.")
endif()

set(partial "${DEST}.partial")
file(REMOVE_RECURSE "${partial}")
message(STATUS "Cloning ${SRC} into ${DEST}")
execute_process(COMMAND cp -c -R "${SRC}" "${partial}" COMMAND_ERROR_IS_FATAL ANY)
file(RENAME "${partial}" "${DEST}")
file(TOUCH "${STAMP}")
