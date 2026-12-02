# crskit_c: shared library with the C API of crskit (capi/include/crskit_c.h), for consumers that cannot use the C++ ABI
# (P/Invoke from .NET). Self-contained: it compiles the crskit sources and the SQLite amalgamation and exports only the
# crskit_* functions.

# The crskit version comes from pyproject.toml, the file that the release procedure updates.
file(STRINGS "${PROJECT_SOURCE_DIR}/pyproject.toml" CRSKIT_C_VERSION_LINE REGEX "^version = \"[^\"]+\"")
string(REGEX REPLACE "^version = \"([^\"]+)\"$" "\\1" CRSKIT_C_LIBRARY_VERSION "${CRSKIT_C_VERSION_LINE}")
if(NOT CRSKIT_C_LIBRARY_VERSION)
    message(FATAL_ERROR "crskit_c: no version line found in pyproject.toml")
endif()

find_package(Threads REQUIRED)

file(GLOB CRSKIT_C_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")

add_library(crskit_c SHARED
    ${CRSKIT_C_SOURCES}
    ${CRSKIT_SOURCES}
    "${PROJECT_SOURCE_DIR}/external/sqlite/sqlite3.c")

target_include_directories(crskit_c PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
if(MSVC)
    # Not SYSTEM: MSVC searches /external:I after the include paths of MSBuild, where the vcpkg integration may add an
    # installed copy of the crskit headers.
    target_include_directories(crskit_c PRIVATE "${PROJECT_SOURCE_DIR}/crskit" "${PROJECT_SOURCE_DIR}/external/sqlite")
else()
    # SYSTEM: the stricter warnings of the C API sources (below) do not apply to the crskit and SQLite headers they include.
    target_include_directories(crskit_c SYSTEM PRIVATE "${PROJECT_SOURCE_DIR}/crskit" "${PROJECT_SOURCE_DIR}/external/sqlite")
endif()

# CRSKIT_STATIC: the crskit classes get no export attribute (CrsKitExport.h); only CRSKIT_C_API exports.
target_compile_definitions(crskit_c PRIVATE
    CRSKIT_C_BUILDING
    CRSKIT_STATIC
    SQLITE_THREADSAFE=1
    _CRT_SECURE_NO_WARNINGS
    "CRSKIT_C_LIBRARY_VERSION=\"${CRSKIT_C_LIBRARY_VERSION}\"")

target_link_libraries(crskit_c PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

set_target_properties(crskit_c PROPERTIES
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    # Static C runtime: the DLL does not need vcruntime140.dll on the machine of the user.
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # libstdc++ and libgcc linked in and hidden, only crskit_* exported (crskit_c.map) and every symbol resolved at link time.
    target_link_options(crskit_c PRIVATE -static-libstdc++ -static-libgcc -Wl,--exclude-libs,ALL -Wl,-z,defs
        "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/crskit_c.map")
    set_property(TARGET crskit_c APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/crskit_c.map")
    target_link_libraries(crskit_c PRIVATE m)
endif()

# Stricter warnings for the C API sources only (the crskit sources keep the flags of the project).
if(MSVC)
    set_source_files_properties(${CRSKIT_C_SOURCES} PROPERTIES COMPILE_OPTIONS "/W4")
else()
    set_source_files_properties(${CRSKIT_C_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra")
endif()

# ---------------------------------------------------------------------------
# Tests (GoogleTest). They call crskit_c through capi/include/crskit_c.h; TestAgainstCppApi.cpp also links the crskit C++
# library, as the reference for comparing C API results; on Windows those comparisons allow tolerances, except the
# geodesic problems, and on Linux they require equal values.
# ---------------------------------------------------------------------------
if(DIGI21_BUILD_TESTS)
    file(GLOB CRSKIT_C_TEST_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.c")

    add_executable(crskit_c_tests
        ${CRSKIT_C_TEST_SOURCES}
        "${PROJECT_SOURCE_DIR}/external/sqlite/sqlite3.c")

    target_include_directories(crskit_c_tests PRIVATE "${PROJECT_SOURCE_DIR}/external/sqlite")
    target_compile_definitions(crskit_c_tests PRIVATE _CRT_SECURE_NO_WARNINGS)
    set_target_properties(crskit_c_tests PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)

    get_target_property(CRSKIT_C_GTEST_LIBRARY_TYPE GTest::gtest TYPE)
    if(CRSKIT_C_GTEST_LIBRARY_TYPE STREQUAL "SHARED_LIBRARY")
        target_compile_definitions(crskit_c_tests PRIVATE GTEST_LINKED_AS_SHARED_LIBRARY=1)
    endif()

    # CMAKE_DL_LIBS: the SQLite amalgamation calls dlopen, which glibc before 2.34 provides in libdl.
    target_link_libraries(crskit_c_tests PRIVATE crskit_c crskit GTest::gtest Threads::Threads ${CMAKE_DL_LIBS})

    if(WIN32)
        add_custom_command(TARGET crskit_c_tests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy -t "$<TARGET_FILE_DIR:crskit_c_tests>"
                    "$<TARGET_RUNTIME_DLLS:crskit_c_tests>"
            COMMAND_EXPAND_LISTS)
    endif()

    add_test(NAME crskit_c COMMAND crskit_c_tests)
    set_tests_properties(crskit_c PROPERTIES
        ENVIRONMENT "DIGI21_EPSG_SQLITE=${DIGI21_EPSG_SQLITE}")
endif()
