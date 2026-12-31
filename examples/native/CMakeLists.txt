cmake_minimum_required(VERSION 3.25)
project(PulsarExample LANGUAGES CXX)

get_filename_component(package "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
find_library(native NAMES pulsar_native PATHS "${package}" NO_DEFAULT_PATH REQUIRED)
add_executable(example main.cpp)
target_compile_features(example PRIVATE cxx_std_11)
target_include_directories(example PRIVATE "${package}/include")
target_link_libraries(example PRIVATE "${native}")
if(WIN32)
  file(GLOB runtime "${package}/*.dll")
  add_custom_command(TARGET example POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${runtime} "$<TARGET_FILE_DIR:example>")
endif()

enable_testing()
add_test(NAME compile_song COMMAND example)
