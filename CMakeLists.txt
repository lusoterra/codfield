cmake_minimum_required(VERSION 3.20)
project(godfield LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

find_package(PkgConfig REQUIRED)
find_package(Vulkan REQUIRED)

pkg_check_modules(SDL3 REQUIRED IMPORTED_TARGET sdl3)
pkg_check_modules(FREETYPE REQUIRED IMPORTED_TARGET freetype2)
pkg_check_modules(HARFBUZZ REQUIRED IMPORTED_TARGET harfbuzz)
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
pkg_check_modules(WEBP REQUIRED IMPORTED_TARGET libwebp)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
pkg_check_modules(CAIRO REQUIRED IMPORTED_TARGET cairo)
pkg_check_modules(RSVG REQUIRED IMPORTED_TARGET librsvg-2.0)
pkg_check_modules(MOZJS REQUIRED IMPORTED_TARGET mozjs-140)


add_executable(godfield
  src/util.cpp
  src/gfx/vk.cpp
  src/gfx/painter.cpp
  src/gfx/text.cpp
  src/gfx/image.cpp
  src/gfx/svg.cpp
  src/net/http.cpp
  src/net/client.cpp
  src/game/catalog.cpp
  src/game/modstream.cpp
  src/game/modruntime.cpp
  src/game/snapshot.cpp
  src/game/engine.cpp
  src/audio/audio.cpp
  src/app/app.cpp
  src/app/battle.cpp
  src/ui/theme.cpp
  src/ui/widgets.cpp
  src/ui/screens_home.cpp
  src/ui/screens_menu.cpp
  src/ui/screens_training.cpp
  src/ui/screens_battle.cpp
  src/ui/screens_settings.cpp
  src/ui/screens_bible.cpp
  src/ui/screens_replay.cpp
  src/ui/screens_lobby.cpp
  src/ui/modview.cpp
  src/platform.cpp
)

find_program(GLSLc glslc REQUIRED)
set(SHADER_DIR ${CMAKE_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_DIR})
add_custom_command(
  OUTPUT ${SHADER_DIR}/shaders.h
  COMMAND ${GLSLc} -fshader-stage=vert ${CMAKE_SOURCE_DIR}/src/gfx/shaders.vert -o ${SHADER_DIR}/shaders.vert.spv
  COMMAND ${GLSLc} -fshader-stage=frag ${CMAKE_SOURCE_DIR}/src/gfx/shaders.frag -o ${SHADER_DIR}/shaders.frag.spv
  COMMAND python3 ${CMAKE_SOURCE_DIR}/tools/spv_to_header.py ${SHADER_DIR}/shaders.h ${SHADER_DIR}/shaders.vert.spv ${SHADER_DIR}/shaders.frag.spv
  DEPENDS ${CMAKE_SOURCE_DIR}/src/gfx/shaders.vert ${CMAKE_SOURCE_DIR}/src/gfx/shaders.frag ${CMAKE_SOURCE_DIR}/tools/spv_to_header.py
  COMMENT "Compiling GLSL shaders to SPIR-V"
)
add_custom_target(shaders DEPENDS ${SHADER_DIR}/shaders.h)
add_dependencies(godfield shaders)
target_include_directories(godfield PRIVATE ${SHADER_DIR})


target_include_directories(godfield PRIVATE
  src third_party
  ${FREETYPE_INCLUDE_DIRS} ${HARFBUZZ_INCLUDE_DIRS} ${FONTCONFIG_INCLUDE_DIRS}
)

target_link_libraries(godfield PRIVATE
  Vulkan::Vulkan
  PkgConfig::SDL3
  PkgConfig::FREETYPE
  PkgConfig::HARFBUZZ
  PkgConfig::FONTCONFIG
  PkgConfig::WEBP
  PkgConfig::CURL
  PkgConfig::CAIRO
  PkgConfig::RSVG
  PkgConfig::MOZJS
  dl pthread
)

target_compile_options(godfield PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)

configure_file(${CMAKE_SOURCE_DIR}/src/config.h.in ${CMAKE_BINARY_DIR}/src/config.h)
target_include_directories(godfield PRIVATE ${CMAKE_BINARY_DIR}/src)

enable_testing()
add_subdirectory(tests)

install(TARGETS godfield RUNTIME DESTINATION bin)
install(DIRECTORY assets/ DESTINATION share/godfield/assets)
