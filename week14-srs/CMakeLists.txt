cmake_minimum_required(VERSION 3.16)
project(week14_srs CXX)

set(CMAKE_CXX_STANDARD 17)

find_package(OpenGL REQUIRED)
find_package(glfw3 REQUIRED)

add_executable(stand main.cpp)
target_link_libraries(stand glfw OpenGL::GL)

file(COPY assets DESTINATION ${CMAKE_BINARY_DIR})
