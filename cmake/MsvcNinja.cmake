# Keep CMake's localized MSVC include prefix in the compiler's UTF-8 encoding.
# Some CMake versions store an OEM-decoded NBSP; Ninja then misses dependencies.
# This changes dependency parsing only, not host compiler or linker flags.
if(MSVC AND CMAKE_GENERATOR MATCHES "Ninja")
    string(ASCII 194 160 cyi_nbsp)
    string(ASCII 226 148 172 195 161 cyi_oem_nbsp)
    string(REPLACE "${cyi_oem_nbsp}" "${cyi_nbsp}" CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "${CMAKE_CXX_CL_SHOWINCLUDES_PREFIX}")
    string(REGEX REPLACE " +$" " " CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "${CMAKE_CXX_CL_SHOWINCLUDES_PREFIX}")
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CMAKE_CXX_CL_SHOWINCLUDES_PREFIX}")
endif()
