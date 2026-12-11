cmake_minimum_required(VERSION 3.22)
project(UniEngine VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 要建置哪一個遊戲（games/<UNI_GAME>）
set(UNI_GAME "sample" CACHE STRING "Game folder under games/ to build")

include(cmake/UniEngine.cmake)

add_subdirectory(engine)
add_subdirectory(games/${UNI_GAME})
