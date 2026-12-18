cmake_minimum_required(VERSION 3.20)
project(WDC VERSION 1.0.1 LANGUAGES CXX C)

# Установка стандарта C++17
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the build type" FORCE)
endif()

# Определение архитектуры для библиотек WebView2
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(WDC_ARCH "x64")
else()
    set(WDC_ARCH "x86")
endif()

# Опции компилятора MSVC (Юникод, уровень предупреждений W4, исключения C++)
if(MSVC)
    add_compile_options(/W4 /utf-8 /permissive- /Zc:__cplusplus /await:strict /EHsc)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS)
endif()

# Путь к локально распакованному пакету Microsoft.Web.WebView2
set(WEBVIEW2_LOCAL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/packages/Microsoft.Web.WebView2")

if(EXISTS "${WEBVIEW2_LOCAL_DIR}/build/native/include/WebView2.h")
    message(STATUS "Используется локальный WebView2 SDK: ${WEBVIEW2_LOCAL_DIR}")
    set(WEBVIEW2_INCLUDE_DIR "${WEBVIEW2_LOCAL_DIR}/build/native/include")
    set(WEBVIEW2_LIB_DIR "${WEBVIEW2_LOCAL_DIR}/build/native/${WDC_ARCH}")
else()
    # Автоматическая загрузка через FetchContent, если локальный пакет отсутствует
    include(FetchContent)
    message(STATUS "Загрузка Microsoft.Web.WebView2 SDK через NuGet...")
    FetchContent_Declare(
        webview2_sdk
        URL "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.2903.40/microsoft.web.webview2.1.0.2903.40.nupkg"
        DOWNLOAD_NO_EXTRACT FALSE
    )
    FetchContent_MakeAvailable(webview2_sdk)
    set(WEBVIEW2_INCLUDE_DIR "${webview2_sdk_SOURCE_DIR}/build/native/include")
    set(WEBVIEW2_LIB_DIR "${webview2_sdk_SOURCE_DIR}/build/native/${WDC_ARCH}")
endif()

# Исходные файлы проекта
set(SOURCES
    src/main.cpp
    src/WebViewHost.h
    src/WebViewHost.cpp
    src/TaskbarHost.h
    src/TaskbarHost.cpp
    src/SystemVolumeManager.h
    src/SystemVolumeManager.cpp
    src/SystemMediaManager.h
    src/SystemMediaManager.cpp
    src/ConfigManager.h
    src/ConfigManager.cpp
    src/ShortcutScanner.h
    src/ShortcutScanner.cpp
    src/ProgramLauncher.h
    src/ProgramLauncher.cpp
    src/ShellContextMenu.h
    src/ShellContextMenu.cpp
    src/ExplorerWinterOverlay.h
    src/ExplorerWinterOverlay.cpp
    src/BluetoothManager.h
    src/BluetoothManager.cpp
    src/Logger.h
    src/resource.h
    src/app.rc
    src/app.manifest
)

# Создание GUI-исполняемого файла (без консоли)
add_executable(WDC WIN32 ${SOURCES})

# Каталоги заголовков
target_include_directories(WDC PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${WEBVIEW2_INCLUDE_DIR}
)

# Системные библиотеки Windows и статический/динамический WebView2Loader
target_link_directories(WDC PRIVATE ${WEBVIEW2_LIB_DIR})

# Предпочитаем WebView2LoaderStatic, чтобы не требовалось распространять отдельный WebView2Loader.dll
if(EXISTS "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib")
    target_link_libraries(WDC PRIVATE
        "${WEBVIEW2_LIB_DIR}/WebView2LoaderStatic.lib"
    )
else()
    target_link_libraries(WDC PRIVATE
        "${WEBVIEW2_LIB_DIR}/WebView2Loader.dll.lib"
    )
    # Копируем WebView2Loader.dll в каталог выходного бинарника
    add_custom_command(TARGET WDC POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${WEBVIEW2_LIB_DIR}/WebView2Loader.dll"
        "$<TARGET_FILE_DIR:WDC>/WebView2Loader.dll"
    )
endif()

target_link_libraries(WDC PRIVATE
    shlwapi
    gdiplus
    shell32
    ole32
    oleaut32
    user32
    advapi32
    version
    windowsapp
    comctl32
    dwmapi
    bthprops
    ws2_32
)

# Копирование папки web/ рядом с исполняемым файлом после успешной сборки
add_custom_command(TARGET WDC POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/web"
    "$<TARGET_FILE_DIR:WDC>/web"
    COMMENT "Копирование ресурсов веб-интерфейса (HTML/CSS/JS) в каталог вывода..."
)
