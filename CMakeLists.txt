cmake_minimum_required(VERSION 3.16)
project(LiminalBackrooms LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (MSVC)
    add_compile_options(/utf-8 /EHsc /W3)
endif()

add_executable(backrooms
    src/main.cpp
    src/Scene.cpp
    src/Hud.cpp
    src/TextureGen.cpp
    third_party/glad/src/glad.c
)

target_include_directories(backrooms PRIVATE
    src
    third_party/glfw/include
    third_party/glad/include
    third_party/glm
)

if (WIN32)
    target_link_directories(backrooms PRIVATE third_party/glfw/lib)
    target_link_libraries(backrooms PRIVATE glfw3 opengl32 gdi32 user32 shell32)
else()
    find_package(glfw3 REQUIRED)
    target_link_libraries(backrooms PRIVATE glfw OpenGL::GL)
endif()

# 让可执行文件直接落在 build/ 下，方便相对路径找 shaders/
set_target_properties(backrooms PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY          ${CMAKE_BINARY_DIR}
    RUNTIME_OUTPUT_DIRECTORY_DEBUG    ${CMAKE_BINARY_DIR}
    RUNTIME_OUTPUT_DIRECTORY_RELEASE  ${CMAKE_BINARY_DIR}
)
