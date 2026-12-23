cmake_minimum_required(VERSION 3.16)
project(WubiIME C CXX)
set(WUBI_VERSION "0.6.4")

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
  engine/src/user_dict.cpp
  engine/src/special.cpp
  engine/src/s2t.cpp
)
target_include_directories(wubi_engine PUBLIC engine/include PRIVATE engine/src)

# ---- zlib 的 puff（解 gzip，在线词库用；zlib 许可）----
add_library(puff STATIC third_party/puff/puff.c)
target_include_directories(puff PUBLIC third_party/puff)
if(MSVC)
  target_compile_options(puff PRIVATE /W0)
else()
  target_compile_options(puff PRIVATE -w)
endif()

# ---- 词典编译：python3 data/compile_dict.py ----
find_package(Python3 COMPONENTS Interpreter)
set(DICT_OUT ${CMAKE_BINARY_DIR}/data)
if(Python3_FOUND)
  add_custom_command(
    OUTPUT ${DICT_OUT}/wubi86.bin ${DICT_OUT}/pinyin.bin ${DICT_OUT}/s2t.bin
    COMMAND ${CMAKE_COMMAND} -E make_directory ${DICT_OUT}
    COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/data/compile_dict.py wubi
            ${CMAKE_SOURCE_DIR}/data/src/wubi86_jidian.dict.yaml ${DICT_OUT}/wubi86.bin
    COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/data/compile_dict.py pinyin
            ${CMAKE_SOURCE_DIR}/data/src/pinyin_simp.dict.yaml ${DICT_OUT}/pinyin.bin
    COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/data/compile_s2t.py
            ${CMAKE_SOURCE_DIR}/data/src/STCharacters.txt ${CMAKE_SOURCE_DIR}/data/src/STPhrases.txt ${DICT_OUT}/s2t.bin
    DEPENDS data/compile_dict.py data/compile_s2t.py data/src/wubi86_jidian.dict.yaml data/src/pinyin_simp.dict.yaml
            data/src/STCharacters.txt data/src/STPhrases.txt
    COMMENT "Compiling dictionaries")
  add_custom_target(dicts ALL DEPENDS ${DICT_OUT}/wubi86.bin ${DICT_OUT}/pinyin.bin ${DICT_OUT}/s2t.bin)
endif()

# ---- 命令行测试工具 ----
add_executable(wubi_cli tools/wubi_cli.cpp)
target_link_libraries(wubi_cli PRIVATE wubi_engine)

# ---- 单元测试 ----
enable_testing()
add_executable(engine_tests tests/engine_tests.cpp)
target_link_libraries(engine_tests PRIVATE wubi_engine puff)
add_test(NAME engine_tests COMMAND engine_tests ${DICT_OUT})

# ---- TSF 前端（仅 Windows）----
if(WIN32)
  enable_language(RC)
  add_library(wubi_tsf SHARED
    tsf/globals.cpp
    tsf/settings.cpp
    tsf/candidate_window.cpp
    tsf/status_window.cpp
    tsf/ui_element.cpp
    tsf/search_provider.cpp
    tsf/display_attribute.cpp
    tsf/langbar.cpp
    tsf/text_service.cpp
    tsf/register.cpp
    tsf/dllmain.cpp
    tsf/wubi_tsf.def
    tsf/wubi_tsf.rc
  )
  target_compile_definitions(wubi_tsf PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(wubi_tsf PRIVATE wubi_engine ole32 oleaut32 uuid user32 gdi32 advapi32 shell32 d2d1 dwrite)
  set_target_properties(wubi_tsf PROPERTIES PREFIX "")
  # 候选窗渲染预览（调试用）
  add_executable(tsf_preview tools/tsf_preview.cpp tsf/globals.cpp tsf/settings.cpp tsf/candidate_window.cpp)
  target_include_directories(tsf_preview PRIVATE tsf)
  target_compile_definitions(tsf_preview PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(tsf_preview PRIVATE wubi_engine ole32 user32 gdi32 advapi32 shell32 d2d1 dwrite)
  if(MINGW)
    target_link_options(tsf_preview PRIVATE -municode)
  endif()
  # 设置程序
  add_executable(wubi_settings WIN32 tools/wubi_settings.cpp tsf/settings.cpp tools/wubi_settings.rc)
  target_include_directories(wubi_settings PRIVATE tsf)
  target_compile_definitions(wubi_settings PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(wubi_settings PRIVATE wubi_engine comctl32 comdlg32 shell32 ole32 user32 gdi32 advapi32 d2d1 dwrite dwmapi)
  target_compile_definitions(wubi_settings PRIVATE WUBI_VERSION_STR="${WUBI_VERSION}")
  if(MINGW)
    target_link_options(wubi_settings PRIVATE -municode -static -static-libgcc -static-libstdc++)
  endif()
  if(MSVC)
    target_link_options(wubi_settings PRIVATE /MANIFEST:NO)  # 用 wubi_settings.rc 里的清单
  endif()
  # 在线更新程序
  add_executable(wubi_update WIN32 tools/wubi_update.cpp tsf/settings.cpp tools/wubi_update.rc)
  target_include_directories(wubi_update PRIVATE tsf tools)
  target_compile_definitions(wubi_update PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN WUBI_VERSION_STR="${WUBI_VERSION}")
  target_link_libraries(wubi_update PRIVATE wubi_engine puff winhttp bcrypt comctl32 shell32 ole32 user32 advapi32)
  if(MINGW)
    target_link_options(wubi_update PRIVATE -municode -static -static-libgcc -static-libstdc++)
  endif()
  if(MSVC)
    target_link_options(wubi_update PRIVATE /MANIFEST:NO)
  endif()
  if(MINGW)
    target_link_options(wubi_tsf PRIVATE -static -static-libgcc -static-libstdc++ -Wl,--enable-stdcall-fixup)
  endif()
endif()
