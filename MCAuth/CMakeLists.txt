set(MCAUTH_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/src/MCAuthCrypto.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/MCAuthCrypto.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/MCAuthHttp.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/MCAuthHttp.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/MCAuthInternal.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/MCAuthJava.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/MCAuthManager.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/MCAuthElyby.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/MCAuthSession.cpp"
)
source_group("src" FILES ${MCAUTH_SOURCES})

set(MCAUTH_HEADERS
  "${CMAKE_CURRENT_SOURCE_DIR}/include/MCAuth.h"
  "${CMAKE_CURRENT_SOURCE_DIR}/include/MCAuthManager.h"
)
source_group("include" FILES ${MCAUTH_HEADERS})

add_library(MCAuth STATIC ${MCAUTH_SOURCES} ${MCAUTH_HEADERS})

target_include_directories(MCAuth
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(MCAuth PRIVATE
  _LIB
  $<$<CONFIG:Debug>:_DEBUG>
  _CRT_SECURE_NO_WARNINGS
)

configure_compiler_target(MCAuth)

target_link_libraries(MCAuth PRIVATE
  winhttp
  bcrypt
)
