cmake_minimum_required(VERSION 3.16)
project(wave_synth LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(glfw3 CONFIG REQUIRED)
find_package(OpenGL REQUIRED)

set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/imgui" CACHE PATH "Dear ImGui source directory")

add_executable(synth
    main.cpp
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_glfw.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp"
)
target_include_directories(synth PRIVATE "${IMGUI_DIR}")
target_link_libraries(synth PRIVATE glfw OpenGL::GL)

if(WIN32)
    target_link_libraries(synth PRIVATE ole32 uuid winmm)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(synth PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
endif()
