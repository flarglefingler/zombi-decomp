# The same checkout must identify itself identically on every platform. Include
# uncommitted source edits, but ignore checkout location, line endings and binaries.
file(GLOB_RECURSE sources RELATIVE "${SRC}" "${SRC}/*.h" "${SRC}/*.cpp" "${SRC}/*.mm" "${SRC}/*.inl")
list(SORT sources)
set(manifest "")
foreach(path IN LISTS sources)
  file(READ "${SRC}/${path}" contents)
  string(REPLACE "\r\n" "\n" contents "${contents}")
  string(SHA256 digest "${contents}")
  string(APPEND manifest "${path}:${digest}\n")
endforeach()
string(SHA256 fingerprint "${manifest}")
string(SUBSTRING "${fingerprint}" 0 16 id)
file(CONFIGURE OUTPUT "${OUT}" CONTENT "#pragma once\n#define ZD_COOP_BUILD_ID 0x@id@ULL\n" @ONLY)
