cmake_minimum_required(VERSION 3.24)

project(MinecraftConsoles LANGUAGES C CXX RC ASM_MASM)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

function(configure_msvc_system_includes)
  if(NOT MSVC)
    return()
  endif()

  get_filename_component(_msvc_bin_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
  get_filename_component(_msvc_root "${_msvc_bin_dir}/../../.." ABSOLUTE)
  set(_msvc_include_dir "${_msvc_root}/include")

  set(_sdk_root "C:/Program Files (x86)/Windows Kits/10/Include")
  set(_sdk_lib_root "C:/Program Files (x86)/Windows Kits/10/Lib")
  set(_sdk_include_dirs)
  set(_sdk_lib_dirs)
  if(EXISTS "${_sdk_root}")
    file(GLOB _sdk_versions LIST_DIRECTORIES true "${_sdk_root}/*")
    if(_sdk_versions)
      list(SORT _sdk_versions COMPARE NATURAL ORDER DESCENDING)
      list(GET _sdk_versions 0 _sdk_version_dir)
      foreach(_sdk_subdir ucrt shared um winrt cppwinrt)
        if(EXISTS "${_sdk_version_dir}/${_sdk_subdir}")
          list(APPEND _sdk_include_dirs "${_sdk_version_dir}/${_sdk_subdir}")
        endif()
      endforeach()
    endif()
  endif()

  if(EXISTS "${_sdk_lib_root}")
    file(GLOB _sdk_lib_versions LIST_DIRECTORIES true "${_sdk_lib_root}/*")
    if(_sdk_lib_versions)
      list(SORT _sdk_lib_versions COMPARE NATURAL ORDER DESCENDING)
      list(GET _sdk_lib_versions 0 _sdk_lib_version_dir)
      foreach(_sdk_lib_subdir ucrt um)
        if(EXISTS "${_sdk_lib_version_dir}/${_sdk_lib_subdir}/x64")
          list(APPEND _sdk_lib_dirs "${_sdk_lib_version_dir}/${_sdk_lib_subdir}/x64")
        endif()
      endforeach()
    endif()
  endif()

  set(_system_include_dirs)
  if(EXISTS "${_msvc_include_dir}")
    list(APPEND _system_include_dirs "${_msvc_include_dir}")
  endif()
  list(APPEND _system_include_dirs ${_sdk_include_dirs})

  set(_system_lib_dirs)
  if(EXISTS "${_msvc_root}/lib/x64")
    list(APPEND _system_lib_dirs "${_msvc_root}/lib/x64")
  endif()
  list(APPEND _system_lib_dirs ${_sdk_lib_dirs})

  if(_system_include_dirs)
    list(REMOVE_DUPLICATES _system_include_dirs)
    include_directories(${_system_include_dirs})
  endif()

  if(_system_lib_dirs)
    list(REMOVE_DUPLICATES _system_lib_dirs)
    link_directories(${_system_lib_dirs})
  endif()
endfunction()

if(NOT WIN32)
  message(FATAL_ERROR "This CMake build currently supports Windows only.")
endif()

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Use a 64-bit generator/toolchain (x64).")
endif()

configure_msvc_system_includes()

set(CMAKE_CONFIGURATION_TYPES
  "Debug"
  "Release"
  CACHE STRING "" FORCE
)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

function(configure_compiler_target target)
  # MSVC and compatible compilers (like Clang-cl)
  if (MSVC)
    target_compile_options(${target} PRIVATE
      $<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:C,CXX>>:/W3>
      $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:/W0>
      $<$<COMPILE_LANGUAGE:C,CXX>:/MP>
      $<$<COMPILE_LANGUAGE:C,CXX>:/FS>
      $<$<COMPILE_LANGUAGE:C,CXX>:/GS>
      $<$<COMPILE_LANGUAGE:CXX>:/EHsc>
      $<$<COMPILE_LANGUAGE:CXX>:/GR>
      $<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:C,CXX>>:/Od>
      $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:/O2 /Oi /GT /GF>
    )
  endif()

  # MSVC
  if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    target_compile_options(${target} PRIVATE
      $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:/GL>
    )
    target_link_options(${target} PRIVATE
      $<$<CONFIG:Release>:/LTCG:incremental>
    )
  endif()

  # Clang
  if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(${target} PRIVATE
      $<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:C,CXX>>:-O0 -Wall>
      $<$<AND:$<CONFIG:Release>,$<COMPILE_LANGUAGE:C,CXX>>:-O2 -w -flto>
    )
    target_link_options(${target} PRIVATE
      $<$<CONFIG:Release>:-flto>
    )
  endif()
endfunction()


# ---
# Configuration
# ---
set(MINECRAFT_SHARED_DEFINES
  _LARGE_WORLDS
  _DEBUG_MENUS_ENABLED
  $<$<CONFIG:Debug>:_DEBUG>
  _CRT_NON_CONFORMING_SWPRINTFS
  _CRT_SECURE_NO_WARNINGS
)

# Add platform-specific defines
list(APPEND MINECRAFT_SHARED_DEFINES ${PLATFORM_DEFINES})

# ---
# Sources
# ---
add_subdirectory(Minecraft.World)
add_subdirectory(newauth)
add_subdirectory(Minecraft.Client)
if(PLATFORM_NAME STREQUAL "Windows64") # Server is only supported on Windows for now
  add_subdirectory(Minecraft.Server)
endif()

# ---
# Build versioning
# ---
set(BUILDVER_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateBuildVer.cmake")
set(BUILDVER_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/Common/BuildVer.h")

add_custom_target(GenerateBuildVer
  COMMAND ${CMAKE_COMMAND}
    "-DOUTPUT_FILE=${BUILDVER_OUTPUT}"
    -P "${BUILDVER_SCRIPT}"
  COMMENT "Generating BuildVer.h..."
  VERBATIM
)

add_dependencies(Minecraft.World GenerateBuildVer)
add_dependencies(Minecraft.Client GenerateBuildVer)
if(PLATFORM_NAME STREQUAL "Windows64")
  add_dependencies(Minecraft.Server GenerateBuildVer)
endif()

# ---
# Project organisation
# ---
# Set the startup project for Visual Studio
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT Minecraft.Client)

# Setup folders for Visual Studio, just hides the build targets under a sub folder
set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(TARGET GenerateBuildVer PROPERTY FOLDER "Build")
