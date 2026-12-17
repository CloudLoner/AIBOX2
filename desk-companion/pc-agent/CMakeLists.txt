cmake_minimum_required(VERSION 3.16)
project(aibox_agent LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(aibox-agent WIN32
    src/main.cpp
    src/serial_link.cpp
    src/sys_metrics.cpp
    src/weather_client.cpp
    src/http_server.cpp
    src/pet_importer.cpp
    src/meeting_watcher.cpp
    src/calendar_watcher.cpp
    src/vocab_manager.cpp
    src/ui_common.cpp
    src/settings_ui.cpp
    src/anim_picker.cpp
    src/tray_panel.cpp
    res/app.rc
)

target_include_directories(aibox-agent PRIVATE src)

if(MINGW)
    target_compile_options(aibox-agent PRIVATE -O2 -Wall -Wextra -fno-exceptions -fno-rtti)
    target_link_options(aibox-agent PRIVATE
        -static
        -static-libgcc
        -static-libstdc++
        -s
        -mwindows
    )
endif()

target_link_libraries(aibox-agent PRIVATE
    user32
    gdi32
    shell32
    setupapi
    advapi32
    iphlpapi
    winhttp
    wtsapi32
    ws2_32
    gdiplus
    ole32
    oleaut32
    oleacc
    uuid
    comdlg32
)

# 核心逻辑单元测试（疯狂工作检测 / 页面轮播 / 通知占屏仲裁），不依赖 Win32：
#   cmake --build build --target aibox-core-tests && build\aibox-core-tests.exe
add_executable(aibox-core-tests EXCLUDE_FROM_ALL tests/core_tests.cpp)
target_include_directories(aibox-core-tests PRIVATE src)

# 复制默认 config.ini 到构建产物目录
configure_file(${CMAKE_SOURCE_DIR}/config.ini ${CMAKE_BINARY_DIR}/config.ini COPYONLY)
