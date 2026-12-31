# The resident and client glue have different ABIs. Compile both from the
# branch's SDL headers, keeping the library base in r13 only in the resident.
cmake_minimum_required(VERSION 3.18...4.0)
set(SDL_MORPHOS_SDK "" CACHE PATH "Root of the MorphOS cross SDK")
find_program(SDL_MORPHOS_CC ppc-morphos-gcc HINTS "${SDL_MORPHOS_SDK}/bin" REQUIRED)
get_filename_component(_bin "${SDL_MORPHOS_CC}" DIRECTORY)
get_filename_component(_sdk "${_bin}" DIRECTORY)
set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR powerpc)
set(CMAKE_SYSROOT "${_sdk}")
set(CMAKE_C_COMPILER "${SDL_MORPHOS_CC}")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
enable_language(C)
find_package(Perl REQUIRED)
execute_process(COMMAND "${PERL_EXECUTABLE}" -MTie::IxHash -e 1 RESULT_VARIABLE _ixhash ERROR_QUIET)
if(NOT _ixhash EQUAL 0)
  message(FATAL_ERROR "MorphOS cvinclude.pl needs Perl Tie::IxHash. Install the module or set PERL5LIB.")
endif()
find_program(SDL_MORPHOS_CVINCLUDE cvinclude.pl HINTS "${_bin}" REQUIRED)
find_program(SDL_MORPHOS_STRIP ppc-morphos-strip HINTS "${_bin}" REQUIRED)

set(_mos "${CMAKE_CURRENT_SOURCE_DIR}/src/core/morphos")
set(_env "${_mos}/devenv")
set(_glue "${CMAKE_CURRENT_BINARY_DIR}/libSDL2.a")
string(TIMESTAMP _date "%d.%m.%Y")
add_compile_options(-noixemul -mcpu=750 -mtune=7450 -fno-strict-aliasing -Wno-pointer-sign
  "SHELL:-idirafter \"${_sdk}/includestd\"" "SHELL:-idirafter \"${_sdk}/include\"")
add_link_options(-noixemul "-L${_sdk}/ppc-morphos/lib")
include_directories(include)
if(CMAKE_C_COMPILER_VERSION MATCHES "^15[.]")
  # Save the library base before switching data segments in __saveds functions.
  add_compile_options(-fno-shrink-wrap)
endif()

set(_sources src/thread/generic/SDL_syscond.c src/thread/generic/SDL_systls.c)
foreach(_dir . atomic audio audio/ahi cpuinfo events file filesystem/morphos
    joystick joystick/morphos power power/morphos render render/software
    render/opengl render/morphos stdlib thread thread/morphos timer timer/morphos
    video video/dummy video/morphos video/yuv2rgb misc misc/morphos locale
    locale/morphos haptic haptic/dummy)
  file(GLOB _files CONFIGURE_DEPENDS "src/${_dir}/*.c")
  list(APPEND _sources ${_files})
endforeach()
add_library(SDL2-morphos-core STATIC ${_sources})
add_executable(SDL2-morphos-library src/core/morphos/SDL_cpu.c
  src/core/morphos/SDL_library.c src/core/morphos/SDL_misc.c
  src/core/morphos/SDL_startup.c src/core/morphos/SDL_stubs.c)
foreach(_target SDL2-morphos-core SDL2-morphos-library)
  target_compile_definitions(${_target} PRIVATE AROS_ALMOST_COMPATIBLE "__AMIGADATE__=\"${_date}\"")
endforeach()
# Exec calls the library manager before the per-process data segment exists.
# Match Makefile.mos here. Optimizing LIB_Init breaks constructor sorting.
set_source_files_properties(src/core/morphos/SDL_library.c PROPERTIES COMPILE_OPTIONS -O0)
list(APPEND _sources src/core/morphos/SDL_cpu.c src/core/morphos/SDL_misc.c
  src/core/morphos/SDL_startup.c src/core/morphos/SDL_stubs.c)
set_source_files_properties(${_sources} PROPERTIES COMPILE_OPTIONS -mresident32
  COMPILE_DEFINITIONS BUILD_SDL2_LIBRARY)
set_property(SOURCE src/video/SDL_blit_N.c src/render/morphos/SDL_render_overlay_altivec.c
  src/core/morphos/SDL_cpu.c APPEND PROPERTY COMPILE_OPTIONS -fvec -maltivec -faltivec -mabi=altivec)
target_link_libraries(SDL2-morphos-library PRIVATE SDL2-morphos-core m)
target_link_options(SDL2-morphos-library PRIVATE -nostartfiles -mresident32)
set_target_properties(SDL2-morphos-library PROPERTIES OUTPUT_NAME sdl2.library SUFFIX "")
add_custom_command(TARGET SDL2-morphos-library POST_BUILD
  COMMAND "${SDL_MORPHOS_STRIP}" --remove-section=.comment "$<TARGET_FILE:SDL2-morphos-library>" VERBATIM)

add_library(SDL2-morphos-startup OBJECT "${_env}/sdl-startup.c")
target_include_directories(SDL2-morphos-startup PRIVATE "${_mos}/sdk")
target_compile_definitions(SDL2-morphos-startup PRIVATE _LARGEFILE64_SOURCE)
add_custom_command(OUTPUT "${_glue}"
  COMMAND "${CMAKE_COMMAND}" -E rm -f "${_glue}"
  COMMAND "${CMAKE_COMMAND}" -E env "PATH=${_bin}:$ENV{PATH}" "${PERL_EXECUTABLE}"
    "${SDL_MORPHOS_CVINCLUDE}" "--fd=${_mos}/sdk/fd/sdl2_lib.fd"
    "--clib=${_mos}/sdk/clib/sdl2_protos.h" "--gluelib=${_glue}"
  COMMAND "${CMAKE_AR}" rcs "${_glue}" $<TARGET_OBJECTS:SDL2-morphos-startup>
  DEPENDS SDL2-morphos-startup $<TARGET_OBJECTS:SDL2-morphos-startup>
    "${_mos}/sdk/fd/sdl2_lib.fd" "${_mos}/sdk/clib/sdl2_protos.h" VERBATIM)
add_custom_target(SDL2-morphos-sdk ALL DEPENDS "${_glue}")
add_dependencies(SDL2-morphos-library SDL2-morphos-sdk)
install(TARGETS SDL2-morphos-library RUNTIME DESTINATION lib)
install(FILES "${_glue}" DESTINATION lib)
install(DIRECTORY include/ DESTINATION include/SDL2 FILES_MATCHING PATTERN "*.h")
install(DIRECTORY "${_mos}/sdk/" DESTINATION include)
install(FILES LICENSE.txt DESTINATION share/licenses/SDL2)

set(bin_prefix_relpath "..")
set(exec_prefix "\${prefix}")
set(libdir "\${exec_prefix}/lib")
set(includedir "\${prefix}/include")
set(ENABLE_STATIC_FALSE "#")
set(ENABLE_SHARED_TRUE "#")
set(SDL_CFLAGS "-noixemul")
set(SDL_LIBS "-noixemul -lSDL2 -lGL -lm")
configure_file(sdl2-config.in sdl2-config @ONLY)
install(PROGRAMS "${CMAKE_CURRENT_BINARY_DIR}/sdl2-config" DESTINATION bin)

option(SDL_TESTS "Build MorphOS library test clients" OFF)
if(SDL_TESTS)
  file(GLOB _support CONFIGURE_DEPENDS src/test/*.c)
  add_library(SDL2_test STATIC ${_support})
  foreach(_client testver testlocale testresample testsem testautomation)
    file(GLOB _test CONFIGURE_DEPENDS "test/${_client}*.c")
    add_executable(${_client} ${_test})
    add_dependencies(${_client} SDL2-morphos-library)
    target_link_libraries(${_client} PRIVATE SDL2_test "${_glue}" GL m)
  endforeach()
endif()
