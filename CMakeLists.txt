cmake_minimum_required(VERSION 3.16)
project(LeBrownPool VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 99)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# ---------------------------------------------------------------- third_party
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/glfw EXCLUDE_FROM_ALL)

add_library(glad STATIC third_party/glad/src/glad.c)
target_include_directories(glad PUBLIC third_party/glad/include)

add_library(imgui STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/imgui_demo.cpp
    third_party/imgui/backends/imgui_impl_glfw.cpp
    third_party/imgui/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC third_party/imgui third_party/imgui/backends)
target_compile_definitions(imgui PUBLIC GLFW_INCLUDE_NONE)
target_link_libraries(imgui PUBLIC glfw)

add_subdirectory(third_party/enet EXCLUDE_FROM_ALL)

add_library(glm_headers INTERFACE)
target_include_directories(glm_headers INTERFACE third_party/glm)

add_library(stb_headers INTERFACE)
target_include_directories(stb_headers INTERFACE third_party/stb)

add_library(miniaudio_headers INTERFACE)
target_include_directories(miniaudio_headers INTERFACE third_party/miniaudio)

add_library(doctest_headers INTERFACE)
target_include_directories(doctest_headers INTERFACE third_party/doctest)

# ---------------------------------------------------------------- application
file(GLOB_RECURSE APP_SOURCES CONFIGURE_DEPENDS src/*.cpp)

add_executable(LeBrownPool ${APP_SOURCES})

# 桌面游戏不应附带控制台窗口：控制台使用系统代码页（中文系统为 GBK），
# 而日志是 UTF-8，直接在控制台显示会变成乱码。日志统一写入 lebrownpool.log。
if(WIN32)
    set_target_properties(LeBrownPool PROPERTIES WIN32_EXECUTABLE ON)
endif()

target_include_directories(LeBrownPool PRIVATE src third_party/enet/include)
target_compile_definitions(LeBrownPool PRIVATE GLFW_INCLUDE_NONE)
target_link_libraries(LeBrownPool PRIVATE
    glfw
    glad
    imgui
    enet
    glm_headers
    stb_headers
    miniaudio_headers
)

find_package(OpenGL REQUIRED)
target_link_libraries(LeBrownPool PRIVATE OpenGL::GL)

# ---------------------------------------------------------------- tests
# 规则单测不依赖 GLFW/OpenGL：只编译规则层与台型配置，便于快速回归。
enable_testing()
add_executable(pool_tests
    tests/test_rules.cpp
    tests/test_physics.cpp
    tests/test_physics_v2.cpp
    tests/test_physics_throw.cpp
    tests/test_physics_predictive.cpp
    tests/test_physics_perf.cpp
    tests/test_pocket_animator.cpp
    tests/test_physics3d_state.cpp
    tests/test_physics_table_hardness.cpp
    tests/test_physics_literature.cpp
    tests/test_conservation.cpp
    tests/test_ball3d_contact.cpp
    tests/test_physics_cushion_spin.cpp
    tests/test_physics_transfer.cpp
    tests/test_pocket_specs.cpp
    tests/test_pocket_regression.cpp
    src/game/rules/ModeRules.cpp
    src/game/TableConfig.cpp
    src/game/PocketAnimator.cpp
    src/physics/PhysicsWorld.cpp
)
target_include_directories(pool_tests PRIVATE src)
target_link_libraries(pool_tests PRIVATE glm_headers doctest_headers)
if(MINGW)
    target_compile_options(pool_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME pool_tests COMMAND pool_tests)

if(MINGW)
    target_compile_options(LeBrownPool PRIVATE -Wall -Wextra)
    # 静态链接 MinGW 运行时（libstdc++ / libgcc / winpthread），
    # 避免在未安装 MinGW 的机器上因缺少 DLL 无法启动。
    target_link_options(LeBrownPool PRIVATE -static -static-libgcc -static-libstdc++)
endif()

# 纹理资源随可执行文件一起部署到构建目录的 assets。
add_custom_command(TARGET LeBrownPool POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/assets
            $<TARGET_FILE_DIR:LeBrownPool>/assets
    COMMENT "Copying assets to runtime directory")

# ---------------------------------------------------------------- 安装 / 打包
# cmake --install build --prefix <目录> 会把可运行文件、资源与文档铺到目标目录。
install(TARGETS LeBrownPool RUNTIME DESTINATION .)
install(DIRECTORY ${CMAKE_SOURCE_DIR}/assets DESTINATION .)
install(FILES ${CMAKE_SOURCE_DIR}/PLAN.md DESTINATION .)

# NSIS 用于生成带卸载程序的 Windows 安装包；找不到时只保留上面的 install 规则。
find_program(MAKENSIS_EXECUTABLE NAMES makensis
    HINTS "$ENV{LOCALAPPDATA}/nsis-3.11/Bin"
          "$ENV{ProgramFiles}/NSIS"
          "$ENV{ProgramFiles\(x86\)}/NSIS")

if(MAKENSIS_EXECUTABLE)
    file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/stage" LP_STAGE_DIR)
    file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/dist" LP_DIST_DIR)
    add_custom_target(installer_package
        COMMAND ${CMAKE_COMMAND} -E remove_directory "${CMAKE_BINARY_DIR}/stage"
        COMMAND ${CMAKE_COMMAND} --install ${CMAKE_BINARY_DIR} --prefix "${CMAKE_BINARY_DIR}/stage"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/dist"
        COMMAND ${MAKENSIS_EXECUTABLE} /V2
                "-DSTAGE_DIR=${LP_STAGE_DIR}"
                "-DOUT_DIR=${LP_DIST_DIR}"
                "-DAPP_VERSION=${PROJECT_VERSION}"
                "${CMAKE_SOURCE_DIR}/installer/local_pool.nsi"
        COMMENT "生成安装包 LeBrownPool-Setup-${PROJECT_VERSION}.exe（含卸载程序）"
        VERBATIM)
endif()
