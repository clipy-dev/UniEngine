add_library(UniEngine STATIC
    uni/core/log.cpp
    uni/input/input.cpp
    uni/render/renderer2d.cpp
    uni/engine.cpp
)

target_include_directories(UniEngine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(UniEngine PUBLIC cxx_std_20)

if(ANDROID)
    target_link_libraries(UniEngine PUBLIC android EGL GLESv3 log)
elseif(WIN32)
    target_sources(UniEngine PRIVATE uni/render/gl_loader_win.cpp)
    target_compile_definitions(UniEngine PUBLIC UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(UniEngine PUBLIC opengl32 gdi32 user32)
endif()

if(MSVC)
    target_compile_options(UniEngine PUBLIC /W4 /utf-8 /permissive-)
else()
    target_compile_options(UniEngine PUBLIC -Wall -Wextra)
endif()
