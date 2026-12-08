cmake_minimum_required(VERSION 3.16)
project(WubiIME CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
  add_compile_options(/utf-8 /W4 /permissive-)
  # TSF DLL 会被各种程序加载，静态链接运行库避免依赖 VC++ 运行库
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
  add_compile_options(-Wall -Wextra -finput-charset=UTF-8 -fexec-charset=UTF-8)
endif()

# ---- 输入引擎（与平台无关）----
add_library(wubi_engine STATIC
  engine/src/mapped_file.cpp
  engine/src/dict.cpp
  engine/src/pinyin.cpp
  engine/src/encoder.cpp
  engine/src/engine.cpp
)
target_include_directories(wubi_engine PUBLIC engine/include PRIVATE engine/src)

# ---- 词典编译：python3 data/compile_dict.py ----
find_package(Python3 COMPONENTS Interpreter)
set(DICT_OUT ${CMAKE_BINARY_DIR}/data)
if(Python3_FOUND)
  add_custom_command(
    OUTPUT ${DICT_OUT}/wubi86.bin ${DICT_OUT}/pinyin.bin
    COMMAND ${CMAKE_COMMAND} -E make_directory ${DICT_OUT}
    COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/data/compile_dict.py wubi
            ${CMAKE_SOURCE_DIR}/data/src/wubi86_jidian.dict.yaml ${DICT_OUT}/wubi86.bin
    COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/data/compile_dict.py pinyin
            ${CMAKE_SOURCE_DIR}/data/src/pinyin_simp.dict.yaml ${DICT_OUT}/pinyin.bin
    DEPENDS data/compile_dict.py data/src/wubi86_jidian.dict.yaml data/src/pinyin_simp.dict.yaml
    COMMENT "Compiling dictionaries")
  add_custom_target(dicts ALL DEPENDS ${DICT_OUT}/wubi86.bin ${DICT_OUT}/pinyin.bin)
endif()

# ---- 命令行测试工具 ----
add_executable(wubi_cli tools/wubi_cli.cpp)
target_link_libraries(wubi_cli PRIVATE wubi_engine)

# ---- 单元测试 ----
enable_testing()
add_executable(engine_tests tests/engine_tests.cpp)
target_link_libraries(engine_tests PRIVATE wubi_engine)
add_test(NAME engine_tests COMMAND engine_tests ${DICT_OUT})
