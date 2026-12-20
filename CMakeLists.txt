# -----------------------------------------------------------------------------
# X-HiBer-Driver-SSD1683
#
# SSD1683 电子纸控制器驱动（C++17，可移植核心 + 可选 HAL1 BSP）。
# 默认产出 OBJECT 对象库，直接 target_link_libraries(app PRIVATE xhiber_ssd1683)。
# 需要静态归档时 -DXH_SSD1683_LIB_TYPE=STATIC。
#
# 依赖：X-HiBer-OS（XH_Status / XH_OS_v1_Delay）；存在 stm32cubemx 目标时
#       自动编入 HAL1 BSP（xh_ssd1683_bsp_hal.cpp）。
# -----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.20)

project(X-HiBer-Driver-SSD1683 VERSION 0.1.0 LANGUAGES CXX)

set(XH_SSD1683_LIB_TYPE "OBJECT" CACHE STRING "X-HiBer-Driver-SSD1683 library type: OBJECT or STATIC")
set_property(CACHE XH_SSD1683_LIB_TYPE PROPERTY STRINGS OBJECT STATIC)
option(XH_SSD1683_ENABLE_HAL1 "Compile STM32 HAL1 BSP when target stm32cubemx exists" ON)
option(XH_SSD1683_BUILD_TESTS "Build host unit tests (fake transport)" OFF)
set(XH_OS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../X-HiBer-OS" CACHE PATH "X-HiBer-OS source root")

if(NOT XH_SSD1683_LIB_TYPE MATCHES "^(OBJECT|STATIC)$")
    message(FATAL_ERROR "X-HiBer-Driver-SSD1683: XH_SSD1683_LIB_TYPE must be OBJECT or STATIC")
endif()

add_library(xhiber_ssd1683 ${XH_SSD1683_LIB_TYPE}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/xh_ssd1683.cpp
)
add_library(XH::ssd1683 ALIAS xhiber_ssd1683)

target_include_directories(xhiber_ssd1683 PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

set_target_properties(xhiber_ssd1683 PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    POSITION_INDEPENDENT_CODE OFF
)

target_compile_definitions(xhiber_ssd1683 PUBLIC
    XH_SSD1683_VERSION_STRING="${PROJECT_VERSION}"
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(xhiber_ssd1683 PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(TARGET xhiber_os)
    target_link_libraries(xhiber_ssd1683 PUBLIC xhiber_os)
elseif(EXISTS "${XH_OS_ROOT}/Interface/include/xh_def.h")
    target_include_directories(xhiber_ssd1683 PUBLIC "${XH_OS_ROOT}/Interface/include")
endif()

if(XH_SSD1683_ENABLE_HAL1 AND TARGET stm32cubemx)
    target_sources(xhiber_ssd1683 PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src/bsp/hal1/xh_ssd1683_bsp_hal.cpp
    )
    target_link_libraries(xhiber_ssd1683 PRIVATE stm32cubemx)
    message(STATUS "X-HiBer-Driver-SSD1683: HAL1 BSP enabled")
endif()

if(XH_SSD1683_BUILD_TESTS)
    if(CMAKE_CROSSCOMPILING)
        message(WARNING "X-HiBer-Driver-SSD1683: host tests skipped while cross-compiling")
    else()
        enable_testing()
        add_executable(test_ssd1683 ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_ssd1683.cpp)
        target_link_libraries(test_ssd1683 PRIVATE xhiber_ssd1683)
        set_target_properties(test_ssd1683 PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
        if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(test_ssd1683 PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME test_ssd1683 COMMAND test_ssd1683)
    endif()
endif()

message(STATUS "X-HiBer-Driver-SSD1683: type=${XH_SSD1683_LIB_TYPE}")
