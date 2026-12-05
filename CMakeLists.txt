
cmake_minimum_required(VERSION 3.20)

project(DeltaRescue
    VERSION 1.0
    LANGUAGES C CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(OpenGL REQUIRED)
find_package(glfw3 CONFIG REQUIRED)

add_executable(DeltaRescue
    src/main.cpp
    src/audio.cpp
    third_party/src/gl.c
)

target_include_directories(DeltaRescue PRIVATE
    include
    third_party/include
)

target_link_libraries(DeltaRescue PRIVATE
    glfw
    OpenGL::GL
)

# Windows built-in sound player (MCI) used by src/audio.cpp
if(WIN32)
    target_link_libraries(DeltaRescue PRIVATE winmm)
endif()

# Put the sound next to the executable too
add_custom_command(TARGET DeltaRescue POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/assets $<TARGET_FILE_DIR:DeltaRescue>/assets
)

if(MSVC)
    target_compile_options(DeltaRescue PRIVATE /W4)
else()
    target_compile_options(DeltaRescue PRIVATE -Wall -Wextra -pedantic)
endif()
