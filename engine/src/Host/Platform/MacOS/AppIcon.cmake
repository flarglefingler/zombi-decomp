# Run at build time (zombi_app.cmake), when the icon changes: ZOMBI.icns from the user's
# 1024x1024 PNG, with every size macOS asks for (16, 32, 128, 256 and 512 points, each at 1x and
# 2x) scaled by sips and packed by iconutil. SRC: the PNG; OUT: the .icns; WORK: a folder in the
# build directory for the iconset.
set(iconset ${WORK}/ZOMBI.iconset)
file(REMOVE_RECURSE ${iconset})
file(MAKE_DIRECTORY ${iconset})

foreach(points 16 32 128 256 512)
  math(EXPR pixels2x "${points} * 2")
  set(name icon_${points}x${points})
  execute_process(COMMAND sips -z ${points} ${points} ${SRC} --out ${iconset}/${name}.png
                  OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
  execute_process(COMMAND sips -z ${pixels2x} ${pixels2x} ${SRC} --out ${iconset}/${name}@2x.png
                  OUTPUT_QUIET COMMAND_ERROR_IS_FATAL ANY)
endforeach()

execute_process(COMMAND iconutil -c icns ${iconset} -o ${OUT} COMMAND_ERROR_IS_FATAL ANY)
