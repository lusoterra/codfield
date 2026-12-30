# Headless regression tests (no window/GPU/network needed).
add_executable(replay_test
  replay_test.cpp
  ../src/util.cpp
  ../src/platform.cpp
  ../src/game/snapshot.cpp
  ../src/game/catalog.cpp
  ../src/game/modstream.cpp
)
target_include_directories(replay_test PRIVATE
  ../src ../third_party
  ${CMAKE_BINARY_DIR}/src
)
target_compile_options(replay_test PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers)
add_test(NAME replay COMMAND replay_test ${CMAKE_CURRENT_SOURCE_DIR}/replays)
