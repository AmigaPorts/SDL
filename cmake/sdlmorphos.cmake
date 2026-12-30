# Build the native MorphOS port in a separate tree. Its headers, glue and
# resident library must all come from the same revision.
cmake_minimum_required(VERSION 3.18...4.0)
include(ExternalProject)
find_package(Perl REQUIRED)
execute_process(COMMAND "${PERL_EXECUTABLE}" -MTie::IxHash -e 1 RESULT_VARIABLE _ixhash ERROR_QUIET)
if(NOT _ixhash EQUAL 0)
  message(FATAL_ERROR "MorphOS cvinclude.pl needs Perl Tie::IxHash. Install the module or set PERL5LIB.")
endif()
find_program(SDL_MORPHOS_MAKE NAMES gmake make REQUIRED)
find_program(SDL_MORPHOS_PATCH patch REQUIRED)
set(SDL_MORPHOS_SDK "" CACHE PATH "Root of the MorphOS cross SDK")
find_program(SDL_MORPHOS_CC ppc-morphos-gcc HINTS "${SDL_MORPHOS_SDK}/bin" REQUIRED)
get_filename_component(_bin "${SDL_MORPHOS_CC}" DIRECTORY)
get_filename_component(_sdk "${_bin}" DIRECTORY)
find_program(SDL_MORPHOS_CVINCLUDE cvinclude.pl HINTS "${_bin}" REQUIRED)
set(SDL_MORPHOS_ARCHIVE
  "https://codeload.github.com/BeWorld2018/SDL/tar.gz/97154aae2cd21c40b6458c6d0e1d2419ecd49300"
  CACHE STRING "Pinned MorphOS port archive URL or local archive")

set(_src "${CMAKE_CURRENT_BINARY_DIR}/morphos-src")
set(_dev "${_src}/src/core/morphos/devenv")
set(_cc "ppc-morphos-gcc --sysroot=\"${_sdk}\" -noixemul -idirafter \"${_sdk}/includestd\" -idirafter \"${_sdk}/include\" -L\"${_sdk}/ppc-morphos/lib\"")
execute_process(COMMAND "${SDL_MORPHOS_CC}" -dumpversion OUTPUT_VARIABLE _gcc OUTPUT_STRIP_TRAILING_WHITESPACE)
if(_gcc MATCHES "^15($|\\.)")
  # GCC 15 can move the r13 save past the library-base switch in SDL_rwops.
  string(APPEND _cc " -fno-shrink-wrap")
endif()
set(_make ${CMAKE_COMMAND} -E env "PATH=${_bin}:$ENV{PATH}" "${SDL_MORPHOS_MAKE}")

ExternalProject_Add(SDL2-morphos-library
  URL "${SDL_MORPHOS_ARCHIVE}"
  URL_HASH SHA256=c62e73b85f77aee40b2b14052a6f984a3f7d541669bfb17d1148ea7469a7dccb
  SOURCE_DIR "${_src}"
  BUILD_IN_SOURCE TRUE
  PATCH_COMMAND "${SDL_MORPHOS_PATCH}" -p1 -i "${CMAKE_CURRENT_LIST_DIR}/morphos-cpu.patch"
  CONFIGURE_COMMAND ""
  BUILD_COMMAND ${_make} -f Makefile.mos "CC=${_cc}" sdl2.library
    COMMAND ${_make} -C "${_dev}" "CC=${_cc}" "CVI=\"${PERL_EXECUTABLE}\" \"${SDL_MORPHOS_CVINCLUDE}\"" lib/libSDL2.a
    COMMAND ${CMAKE_COMMAND} -E copy_if_different sdl2.library "${CMAKE_CURRENT_BINARY_DIR}/sdl2.library"
  BUILD_BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/sdl2.library" "${_dev}/lib/libSDL2.a"
  INSTALL_COMMAND "")

install(FILES "${CMAKE_CURRENT_BINARY_DIR}/sdl2.library" "${_dev}/lib/libSDL2.a" DESTINATION lib)
install(DIRECTORY "${_src}/include/" DESTINATION include/SDL2 FILES_MATCHING PATTERN "*.h")
install(DIRECTORY "${_src}/src/core/morphos/sdk/" DESTINATION include)
install(FILES "${_src}/LICENSE.txt" DESTINATION share/licenses/SDL2)
