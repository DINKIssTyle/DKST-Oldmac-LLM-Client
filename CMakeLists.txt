# Created by DINKIssTyle on 2026.
# Copyright (C) 2026 DINKI'ssTyle. All rights reserved.

cmake_minimum_required(VERSION 3.10)
project(DKST_LLM_Chat_for_Macintosh C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(HOST_TESTS "Build and run host unit tests on Linux/macOS" OFF)

set(CORE_SOURCES
    src/core/korean_codec.c
    src/core/base64.c
    src/core/json_lite.c
    src/core/http_parser.c
    src/core/llm_client.c
    src/core/sse_parser.c
)

if(HOST_TESTS)
    enable_testing()

    add_library(dkst_core STATIC ${CORE_SOURCES})
    target_include_directories(dkst_core PUBLIC src)
    target_compile_options(dkst_core PRIVATE -Wall -Wextra -Werror)

    add_executable(test_core tests/test_core.c)
    target_link_libraries(test_core PRIVATE dkst_core)
    target_compile_options(test_core PRIVATE -Wall -Wextra -Werror)

    add_test(NAME core_unit_tests COMMAND test_core)
else()
    # Classic Mac OS (Retro68 68k / PowerPC) build
    set(MAC_SOURCES
        ${CORE_SOURCES}
        src/net/net.c
        src/net/net_ot.c
        src/net/net_mactcp.c
        src/net/http_client.c
        src/mac/prefs.c
        src/mac/ui_image.c
        src/mac/ui_chat.c
        src/mac/ui_settings.c
        src/mac/main.c
        src/mac/resources.r
    )

    if(COMMAND add_application)
        add_application(DKST_LLM_Chat_for_Macintosh
            ${MAC_SOURCES}
            CREATOR "DKLM"
        )
        target_include_directories(DKST_LLM_Chat_for_Macintosh PRIVATE src)
        target_compile_definitions(DKST_LLM_Chat_for_Macintosh PRIVATE TYPE_BOOL=1)
        target_compile_options(DKST_LLM_Chat_for_Macintosh PRIVATE -include stdbool.h -Wall -Wextra -Wno-pointer-sign -ffunction-sections)

        if(CMAKE_SYSTEM_NAME STREQUAL "RetroPPC")
            target_link_libraries(DKST_LLM_Chat_for_Macintosh
                OpenTransportAppPPC
                OpenTptInetPPC
                OpenTransportLib
                OpenTptInternetLib
                OpenTransportUtilLib
                QuickTimeLib
                DragLib
            )
        endif()
    else()
        message(FATAL_ERROR
            "Retro68 CMake toolchain not detected. "
            "Pass -DCMAKE_TOOLCHAIN_FILE=<Retro68>/toolchain/cmake/retro68.toolchain.cmake "
            "(or retroppc.toolchain.cmake), or pass -DHOST_TESTS=ON for host unit tests."
        )
    endif()
endif()
