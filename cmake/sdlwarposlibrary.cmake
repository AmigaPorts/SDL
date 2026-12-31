# The two runtimes share a filename. Stage each with its own client.
set(_wos_src "${SDL2_SOURCE_DIR}/library/warpos")
set(_wos_ppc "${SDL2_BINARY_DIR}/warpos-ppc")
set(_wos_68k "${SDL2_BINARY_DIR}/warpos-68k")

if(SDL_WARPOS_LIBRARY)
  if(NOT TARGET SDL2-static)
    message(FATAL_ERROR "SDL_WARPOS_LIBRARY requires SDL_STATIC")
  endif()
  get_filename_component(_m68k_bin "${SDL_M68K_C_COMPILER}" DIRECTORY)
  find_program(SDL_M68K_OBJCOPY m68k-amigaos-objcopy HINTS "${_m68k_bin}" REQUIRED)
  foreach(_object startupwos end)
    execute_process(COMMAND "${CMAKE_C_COMPILER}" "-print-file-name=${_object}.o"
      OUTPUT_VARIABLE _wos_${_object} OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT EXISTS "${_wos_${_object}}")
      message(FATAL_ERROR "ppc-warpos-gcc cannot locate ${_object}.o")
    endif()
  endforeach()
  # WarpOS ld puts 'startup' first. Amiga gas emits it as DATA, so mark
  # it as executable before linking the PPC implementation behind it.
  set(_resident "${_wos_ppc}/resident.o")
  add_custom_command(OUTPUT "${_resident}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_wos_ppc}"
    COMMAND "${SDL_M68K_C_COMPILER}" -DSDL_MAJOR_REV=${SDL_MINOR_VERSION}
      "-DSDL_WOS_VERSION=\"${SDL_MINOR_VERSION}.${SDL_MICRO_VERSION}\""
      -c "${_wos_src}/resident.S" -o "${_resident}"
    COMMAND "${SDL_M68K_OBJCOPY}" --set-section-flags startup=contents,alloc,load,readonly,code "${_resident}"
    DEPENDS "${_wos_src}/resident.S" VERBATIM)
  set_source_files_properties("${_resident}" PROPERTIES EXTERNAL_OBJECT TRUE)
  # Makefile.wos omits the disabled HIDAPI stubs. The public table needs them.
  add_executable(SDL2-warpos-library "${_resident}" "${_wos_src}/library.c" src/hidapi/SDL_hidapi.c)
  target_include_directories(SDL2-warpos-library PRIVATE "${SDL2_SOURCE_DIR}/src/dynapi")
  target_compile_definitions(SDL2-warpos-library PRIVATE __AMIGAOS3__ USING_GENERATED_CONFIG_H)
  target_link_options(SDL2-warpos-library PRIVATE -nostdlib "${_wos_startupwos}")
  target_link_libraries(SDL2-warpos-library PRIVATE SDL2-static amigawos gccwos m glosswos cwos glosswos gccwos "${_wos_end}")
  set_target_properties(SDL2-warpos-library PROPERTIES OUTPUT_NAME sdl2.library SUFFIX ""
    RUNTIME_OUTPUT_DIRECTORY "${_wos_ppc}")
  if(NOT SDL2_DISABLE_INSTALL)
    install(TARGETS SDL2-warpos-library RUNTIME DESTINATION "${CMAKE_INSTALL_LIBDIR}/warpos-ppc")
    install(FILES "${_wos_src}/SDL_warpos.h" src/dynapi/SDL_dynapi_procs.h
      DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/SDL2")
  endif()
endif()

if(SDL_WARPOS_68K_LIBRARY)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  set(SDL_WARPOS_68K_LIBRARY_FILE "" CACHE FILEPATH "Optional OS3 sdl2.library to stage with the WarpOS bindings")
  set(_header "${_wos_68k}/SDL_warpos_68k.h")
  add_custom_command(OUTPUT "${_header}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_wos_68k}"
    COMMAND "${Python3_EXECUTABLE}" -B "${SDL2_SOURCE_DIR}/tools/genwarpos.py"
      "${SDL2_SOURCE_DIR}/library/sdl2_lib.sfd" "${_header}"
    DEPENDS tools/genwarpos.py tools/genabi.py library/sdl2_lib.sfd ${SDL2_SOURCE_DIR}/include/SDL_stdinc.h
    VERBATIM)
  add_custom_target(SDL2-warpos-68k-library ALL DEPENDS "${_header}")
  if(SDL_WARPOS_68K_LIBRARY_FILE)
    configure_file("${SDL_WARPOS_68K_LIBRARY_FILE}" "${_wos_68k}/sdl2.library" COPYONLY)
    if(NOT SDL2_DISABLE_INSTALL)
      install(FILES "${_wos_68k}/sdl2.library" DESTINATION "${CMAKE_INSTALL_LIBDIR}/warpos-68k")
    endif()
  endif()
  if(NOT SDL2_DISABLE_INSTALL)
    install(FILES "${_header}" DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/SDL2")
  endif()
endif()

if(SDL_TESTS)
  function(SDL_add_warpos_client target model source)
    add_executable(${target} "${source}")
    target_include_directories(${target} PRIVATE "${SDL2_SOURCE_DIR}/include")
    target_compile_definitions(${target} PRIVATE __AMIGAOS3__)
    target_link_libraries(${target} PRIVATE amigawos)
    set_target_properties(${target} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${SDL2_BINARY_DIR}/warpos-${model}")
    if(model STREQUAL "68k")
      add_dependencies(${target} SDL2-warpos-68k-library)
      target_compile_definitions(${target} PRIVATE SDL_WARPOS_BRIDGE)
      target_include_directories(${target} PRIVATE "${_wos_68k}")
    else()
      add_dependencies(${target} SDL2-warpos-library)
      target_include_directories(${target} PRIVATE "${_wos_src}" "${SDL2_SOURCE_DIR}/src/dynapi")
    endif()
  endfunction()
  if(SDL_WARPOS_LIBRARY)
    SDL_add_warpos_client(testwarpos-ppc ppc test/testamigalibrary.c)
  endif()
  if(SDL_WARPOS_68K_LIBRARY)
    SDL_add_warpos_client(testwarpos-68k 68k test/testamigalibrary.c)
    SDL_add_warpos_client(sdl2test-68k 68k test/sdl2test.c)
    configure_file(test/cuckoo.raw "${_wos_68k}/cuckoo.raw" COPYONLY)
    configure_file(test/sdl2test.cfg "${_wos_68k}/sdl2test.cfg" COPYONLY)
  endif()
endif()
