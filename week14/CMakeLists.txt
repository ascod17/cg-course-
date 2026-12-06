cmake_minimum_required(VERSION 3.10)
project(week14 CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenGL REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GLFW REQUIRED glfw3)

add_executable(week14 main.cpp)
target_include_directories(week14 PRIVATE ${CMAKE_SOURCE_DIR} ${GLFW_INCLUDE_DIRS})
target_link_libraries(week14 PRIVATE ${GLFW_LIBRARIES} OpenGL::GL)

# Қай бумадан іске қосса да assets/ мен screenshots/ табылады
target_compile_definitions(week14 PRIVATE
    ASSET_DIR="${CMAKE_SOURCE_DIR}/assets"
    SHOT_DIR="${CMAKE_SOURCE_DIR}/screenshots")
