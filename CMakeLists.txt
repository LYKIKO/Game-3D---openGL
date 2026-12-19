cmake_minimum_required(VERSION 3.20)
project(Remy3DGame LANGUAGES C CXX)

set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(OpenGL REQUIRED)
find_package(glfw3 CONFIG REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(assimp CONFIG REQUIRED)
find_package(Freetype REQUIRED)

# Find glad, or fetch/build it if not installed in MSYS2
find_package(glad CONFIG QUIET)
if(NOT glad_FOUND)
    if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/glad/src/glad.c")
        add_library(glad STATIC "${CMAKE_SOURCE_DIR}/third_party/glad/src/glad.c")
        target_include_directories(glad PUBLIC "${CMAKE_SOURCE_DIR}/third_party/glad/include")
    else()
        include(FetchContent)
        FetchContent_Declare(
            glad_repo
            GIT_REPOSITORY https://github.com/Dav1dde/glad.git
            GIT_TAG v0.1.36
        )
        FetchContent_MakeAvailable(glad_repo)
    endif()
endif()

# Dear ImGui sources (downloaded automatically by Build.bat)
set(IMGUI_DIR "${CMAKE_SOURCE_DIR}/third_party/imgui")
if(NOT EXISTS "${IMGUI_DIR}/imgui.h")
    message(FATAL_ERROR "Dear ImGui not found in ${IMGUI_DIR}. Run Build.bat to download it automatically.")
endif()

set(IMGUI_SOURCES
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_glfw.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp"
)

option(ENABLE_NVIDIA_DLSS "Enable NVIDIA DLSS SDK if installed" OFF)

file(GLOB_RECURSE SOURCES "src/*.cpp")

add_executable(${PROJECT_NAME} main.cpp ${SOURCES} ${IMGUI_SOURCES})

# Prevent GLFW from including legacy GL/gl.h before glad.h
target_compile_definitions(${PROJECT_NAME} PRIVATE GLFW_INCLUDE_NONE)

target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${CMAKE_SOURCE_DIR}/third_party/stb"
    ${FREETYPE_INCLUDE_DIRS}
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    OpenGL::GL
    glfw
    $<IF:$<TARGET_EXISTS:glad::glad>,glad::glad,glad>
    glm::glm
    assimp::assimp
    ${FREETYPE_LIBRARIES}
)

if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE winmm)
endif()

if(ENABLE_NVIDIA_DLSS AND DEFINED ENV{NGX_SDK_ROOT})
    target_compile_definitions(${PROJECT_NAME} PRIVATE HAS_NVIDIA_DLSS=1)
    target_include_directories(${PROJECT_NAME} PRIVATE "$ENV{NGX_SDK_ROOT}/include")
endif()

if(EXISTS "${CMAKE_SOURCE_DIR}/shaders")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/shaders" "$<TARGET_FILE_DIR:${PROJECT_NAME}>/shaders"
    )
endif()

if(EXISTS "${CMAKE_SOURCE_DIR}/model")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/model" "$<TARGET_FILE_DIR:${PROJECT_NAME}>/model"
    )
endif()