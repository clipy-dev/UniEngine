# uni_add_game(<name> SOURCES a.cpp b.cpp ...)
#
# 同一份遊戲原始碼：
#   Windows -> <name>.exe（WIN32 子系統，引擎提供 WinMain）
#   Android -> libmain.so（NativeActivity，引擎提供 android_main）
# 平台入口檔直接編進遊戲目標，避免靜態庫連結順序造成入口符號遺失。

set(UNI_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/../engine")

function(uni_add_game name)
    cmake_parse_arguments(G "" "ASSETS" "SOURCES" ${ARGN})
    if(NOT G_ASSETS)
        set(G_ASSETS "${CMAKE_CURRENT_SOURCE_DIR}/assets")
    endif()

    if(ANDROID)
        set(GLUE_DIR "${ANDROID_NDK}/sources/android/native_app_glue")
        add_library(${name} SHARED
            ${G_SOURCES}
            "${UNI_ENGINE_DIR}/uni/platform/android/android_platform.cpp"
            "${GLUE_DIR}/android_native_app_glue.c")
        target_include_directories(${name} PRIVATE "${GLUE_DIR}")
        set_target_properties(${name} PROPERTIES OUTPUT_NAME main)
        # 讓 NativeActivity 入口不被連結器丟掉
        target_link_options(${name} PRIVATE "-uANativeActivity_onCreate")
    elseif(WIN32)
        add_executable(${name} WIN32
            ${G_SOURCES}
            "${UNI_ENGINE_DIR}/uni/platform/win/win_platform.cpp")
        if(MINGW)
            # 單一 exe，不依賴 libstdc++/libgcc DLL
            target_link_options(${name} PRIVATE -static -static-libgcc -static-libstdc++)
        endif()
        if(EXISTS "${G_ASSETS}")
            add_custom_command(TARGET ${name} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${G_ASSETS}" "$<TARGET_FILE_DIR:${name}>/assets")
        endif()
    else()
        message(FATAL_ERROR "UniEngine only targets Windows (.exe) and Android (.apk)")
    endif()

    target_link_libraries(${name} PRIVATE UniEngine)
endfunction()
