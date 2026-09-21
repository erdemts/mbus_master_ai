cmake_minimum_required(VERSION 3.20)
project(mbus_master VERSION 2.1.0 LANGUAGES C)

# ── Zephyr module ──────────────────────────────────────────────────────
if(CONFIG_MBUS_MASTER)
    zephyr_library_named(mbus_master)
    zephyr_library_sources(src/mbus_master.c src/mbus_master_int.c src/mbus_master_utils.c)
    # NT750 cekirdegi: ortak innoteknoloji/mbus-lib (submodule external/mbus-lib)
    zephyr_library_sources_ifdef(CONFIG_MBUS_MASTER_NT750
        external/mbus-lib/mbus/src/lwrb.c external/mbus-lib/mbus/src/mbus_aux.c
        external/mbus-lib/mbus/src/mbus_protocol.c src/nt750/nt750.c src/nt750/nt750_bcd_compat.c)
    zephyr_library_include_directories(include external/mbus-lib/mbus/include)
    return()
endif()

# ── Standalone build ───────────────────────────────────────────────────
add_library(mbus_master STATIC
    src/mbus_master.c
    src/mbus_master_int.c
    src/mbus_master_utils.c
)

target_include_directories(mbus_master
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)

set_target_properties(mbus_master PROPERTIES C_STANDARD 99)

# ── NT750 module (optional) ───────────────────────────────────────────
option(MBUS_MASTER_NT750 "Include NT750 MBUS converter module" OFF)
if(MBUS_MASTER_NT750)
    # Cekirdek (mbus_aux / mbus_protocol / lwrb) tek kaynaktan: innoteknoloji/mbus-lib submodule'u.
    # Tuketiciler yalniz include/mbus_master/*.h yonlendirme basliklarini gorur; -I degismez.
    set(MBUS_LIB_CORE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/external/mbus-lib/mbus)
    if(NOT EXISTS ${MBUS_LIB_CORE_DIR}/src/mbus_aux.c)
        message(FATAL_ERROR "mbus_master: NT750 cekirdegi yok: ${MBUS_LIB_CORE_DIR}\n"
            "  git submodule update --init external/mbus-lib  (ozel repo: innoteknoloji/mbus-lib okuma yetkisi gerekir)")
    endif()
    target_sources(mbus_master PRIVATE
        ${MBUS_LIB_CORE_DIR}/src/lwrb.c
        ${MBUS_LIB_CORE_DIR}/src/mbus_aux.c
        ${MBUS_LIB_CORE_DIR}/src/mbus_protocol.c
        src/nt750/nt750.c
        src/nt750/nt750_bcd_compat.c
    )
    target_include_directories(mbus_master PRIVATE ${MBUS_LIB_CORE_DIR}/include)
    target_compile_definitions(mbus_master PUBLIC MBUS_MASTER_CFG_NT750_ENABLED=1)
    message(STATUS "mbus_master: NT750 module enabled")
endif()

# ── Port selection ─────────────────────────────────────────────────────
set(MBUS_MASTER_PORT "none" CACHE STRING "Port: nuvoton, none")
if(MBUS_MASTER_PORT STREQUAL "nuvoton")
    target_sources(mbus_master PRIVATE port/nuvoton/mbus_master_port_nuvoton.c)
    message(STATUS "mbus_master: using Nuvoton UART port")
endif()

# ── Host regression tests (standalone builds only) ────────────────────────────────
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    include(CTest)
    if(BUILD_TESTING)
        add_subdirectory(test)
    endif()
endif()
