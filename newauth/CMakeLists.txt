include(FetchContent)
FetchContent_Declare(
  sqlite3
  URL "https://www.sqlite.org/2024/sqlite-amalgamation-3470200.zip"
  URL_HASH SHA256=aa73d8748095808471deaa8e6f34aa700e37f2f787f4425744f53fdd15a89c40
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(sqlite3)

# build sqlite3 as a static library
add_library(sqlite3_lib STATIC "${sqlite3_SOURCE_DIR}/sqlite3.c")
target_include_directories(sqlite3_lib PUBLIC "${sqlite3_SOURCE_DIR}")
target_compile_definitions(sqlite3_lib PRIVATE SQLITE_THREADSAFE=1)
if(MSVC)
  target_compile_options(sqlite3_lib PRIVATE /W0)
endif()
configure_compiler_target(sqlite3_lib)

set(NEWAUTH_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthCrypto.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthCrypto.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthHttp.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthHttp.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthInternal.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthJava.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthManager.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthElyby.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthSession.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthDb.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/newauthDb.h"
)
source_group("src" FILES ${NEWAUTH_SOURCES})

set(NEWAUTH_HEADERS
  "${CMAKE_CURRENT_SOURCE_DIR}/include/newauth.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/include/newauthManager.h"
)
source_group("include" FILES ${NEWAUTH_HEADERS})

add_library(newauth STATIC ${NEWAUTH_SOURCES} ${NEWAUTH_HEADERS})

target_include_directories(newauth
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(newauth PRIVATE
  _LIB
  $<$<CONFIG:Debug>:_DEBUG>
  _CRT_SECURE_NO_WARNINGS
)

configure_compiler_target(newauth)

target_link_libraries(newauth PRIVATE
  winhttp
  bcrypt
  sqlite3_lib
)
