cmake_minimum_required(VERSION 3.20)
project(TradingApp)

set(CMAKE_CXX_STANDARD 17)

# Silence OpenGL deprecation warnings on macOS
add_compile_definitions(GL_SILENCE_DEPRECATION)

find_package(OpenGL REQUIRED)
find_package(glfw3 REQUIRED)

set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/lib/imgui)
set(IMPLOT_DIR ${CMAKE_SOURCE_DIR}/lib/implot)

set(IMGUI_SOURCES
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/imgui_demo.cpp
    ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)

set(IMPLOT_SOURCES
    ${IMPLOT_DIR}/implot.cpp
    ${IMPLOT_DIR}/implot_items.cpp
)

add_executable(TradingApp
    src/main.cpp
    ${IMGUI_SOURCES}
    ${IMPLOT_SOURCES}
)

target_include_directories(TradingApp PRIVATE
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends
    ${IMPLOT_DIR}
)

target_link_libraries(TradingApp
    OpenGL::GL
    glfw
)

# Apple Silicon support
if(APPLE)
    set_target_properties(TradingApp PROPERTIES
        MACOSX_BUNDLE FALSE
    )
    target_link_libraries(TradingApp "-framework Cocoa" "-framework IOKit" "-framework CoreVideo")
endif()
