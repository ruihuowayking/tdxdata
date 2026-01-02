cmake_minimum_required(VERSION 3.10)
project(tdxdata)

# 检测C++标准支持情况
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    # GCC: 检查是否支持C++17
    execute_process(
        COMMAND ${CMAKE_CXX_COMPILER} -dumpversion
        OUTPUT_VARIABLE GCC_VERSION
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(GCC_VERSION VERSION_GREATER_EQUAL "8.0")
        set(CMAKE_CXX_STANDARD 17)
    else()
        set(CMAKE_CXX_STANDARD 11)
    endif()
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    # Clang: 默认使用C++17
    set(CMAKE_CXX_STANDARD 17)
elseif(MSVC)
    # MSVC: 根据版本选择
    if(MSVC_VERSION GREATER_EQUAL 1914)
        set(CMAKE_CXX_STANDARD 17)
    else()
        set(CMAKE_CXX_STANDARD 11)
    endif()
else()
    # 其他编译器：默认C++11
    set(CMAKE_CXX_STANDARD 11)
endif()

set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 添加可执行文件
add_executable(tdxdata tdxdata.cpp)

# 链接filesystem库（Linux下GCC 8+需要）
if(UNIX AND NOT APPLE)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        execute_process(
            COMMAND ${CMAKE_CXX_COMPILER} -dumpversion
            OUTPUT_VARIABLE GCC_VERSION
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(GCC_VERSION VERSION_GREATER_EQUAL "8.0" AND GCC_VERSION VERSION_LESS "9.0")
            # GCC 8需要链接filesystem库
            target_link_libraries(tdxdata stdc++fs)
        endif()
    endif()
endif()

# 链接网络库
if(WIN32)
    # Windows: 链接ws2_32库（Winsock2）
    target_link_libraries(tdxdata ws2_32)
else()
    # Linux/Unix: 链接pthread库（某些系统可能需要）
    # socket库通常是系统库，不需要显式链接
    # 但为了兼容性，可以链接pthread
    find_package(Threads)
    if(Threads_FOUND)
        target_link_libraries(tdxdata Threads::Threads)
    endif()
endif()

# 编译选项
if(MSVC)
    add_compile_options(/W4)
else()
    add_compile_options(-Wall -Wextra -pedantic)
endif()

