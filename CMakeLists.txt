cmake_minimum_required(VERSION 3.16)
project(hwpimg CXX)

# The engine uses only the C++17 standard library: no third-party or OS libraries.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)

if(MSVC)
  add_compile_options(/W4 /utf-8 /permissive-)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

option(HWPIMG_EMBED_FONTS "Compile the fonts in fonts/ into the library" ON)

# Build-time tool that turns fonts/*.ttf into a C++ source file (raw DEFLATE data).
add_executable(fontembed tools/fontembed/main.cpp
  engine/src/hwpimg/io/Deflate.cpp engine/src/hwpimg/io/Checksum.cpp engine/src/hwpimg/io/FileUtil.cpp)
target_include_directories(fontembed PRIVATE engine/src)

set(HWPIMG_FONT_FILES)
if(HWPIMG_EMBED_FONTS)
  set(HWPIMG_FONT_FILES
    ${CMAKE_SOURCE_DIR}/fonts/NanumMyeongjo-Regular.ttf
    ${CMAKE_SOURCE_DIR}/fonts/NanumMyeongjo-Bold.ttf
    ${CMAKE_SOURCE_DIR}/fonts/NanumGothic-Regular.ttf
    ${CMAKE_SOURCE_DIR}/fonts/NanumGothic-Bold.ttf
    ${CMAKE_SOURCE_DIR}/fonts/NotoSerifKR-Fallback.ttf)
  # Open-source look-alikes of fonts that cannot be shipped (tools/fonts/make_substitutes.py).
  file(GLOB HWPIMG_SUBSTITUTE_FONTS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/fonts/substitute/*.ttf)
  list(APPEND HWPIMG_FONT_FILES ${HWPIMG_SUBSTITUTE_FONTS})
endif()
set(HWPIMG_FONT_SOURCE ${CMAKE_BINARY_DIR}/generated/EmbeddedFontData.cpp)
add_custom_command(
  OUTPUT ${HWPIMG_FONT_SOURCE}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/generated
  COMMAND fontembed ${HWPIMG_FONT_SOURCE} ${HWPIMG_FONT_FILES}
  DEPENDS fontembed ${HWPIMG_FONT_FILES}
  COMMENT "Embedding fonts"
  VERBATIM)

file(GLOB_RECURSE HWPIMG_ENGINE_SOURCES CONFIGURE_DEPENDS engine/src/hwpimg/*.cpp)
add_library(hwpimg_engine STATIC ${HWPIMG_ENGINE_SOURCES} ${HWPIMG_FONT_SOURCE})
target_include_directories(hwpimg_engine PUBLIC engine/src)
set_target_properties(hwpimg_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
# std::thread (DocumentExporter) needs the platform's thread library on Linux.
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(hwpimg_engine PUBLIC Threads::Threads)

# C API shared library (hwpimg.dll on Windows).
add_library(hwpimg SHARED native/hwpimg_capi.cpp)
target_include_directories(hwpimg PUBLIC native/include)
target_compile_definitions(hwpimg PRIVATE HWPIMG_BUILDING_DLL)
target_link_libraries(hwpimg PRIVATE hwpimg_engine)

add_executable(hwpdump tools/hwpdump/main.cpp)
target_link_libraries(hwpdump PRIVATE hwpimg_engine)

add_executable(imgtest tools/imgtest/main.cpp)
target_link_libraries(imgtest PRIVATE hwpimg_engine)

add_executable(hwprender tools/hwprender/main.cpp)
target_link_libraries(hwprender PRIVATE hwpimg_engine)

add_executable(fonttest tools/fonttest/main.cpp)
target_link_libraries(fonttest PRIVATE hwpimg_engine)

enable_testing()
add_executable(hwpimg_tests tests/test_main.cpp)
target_link_libraries(hwpimg_tests PRIVATE hwpimg_engine)
add_test(NAME hwpimg_tests COMMAND hwpimg_tests ${CMAKE_SOURCE_DIR}/samples)
