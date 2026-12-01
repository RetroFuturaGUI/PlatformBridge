# Writes which sources a prebuilt PlatformBridge library in libs/ was built from: one "<SHA-256>  <path>" line a file, as
# sha256sum prints them, sorted by path. Run after the library is copied into libs/, with cmake -P:
#
#   cmake -DROOT=<PlatformBridge folder> -DSYSTEM=<Windows|Linux|...> -DOUTPUT=<stamp file> -P cmake/SourceStamp.cmake
#
# The sources are the shared headers (source/*.hpp) and the system's own implementation (source/Impl/<SYSTEM>/). Windows'
# line ends count as Unix', so a checkout on either system gives the same hashes. A build for another system on another
# computer (cross-compiling, which links the prebuilt library instead of compiling it) compares the sources it has with
# this list, and Roux's Setup tab tells which changed since the library was built.

file(GLOB headers RELATIVE "${ROOT}" "${ROOT}/source/*.hpp")
file(GLOB_RECURSE implementation RELATIVE "${ROOT}" "${ROOT}/source/Impl/${SYSTEM}/*.cpp" "${ROOT}/source/Impl/${SYSTEM}/*.hpp")
set(files ${headers} ${implementation})
list(SORT files)
set(lines "")

foreach(file IN LISTS files)
    file(READ "${ROOT}/${file}" content)
    string(REPLACE "\r\n" "\n" content "${content}")
    string(SHA256 hash "${content}")
    string(APPEND lines "${hash}  ${file}\n")
endforeach()

file(WRITE "${OUTPUT}" "${lines}")
