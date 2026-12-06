# FlipX tests: GoogleTest for pure logic, Qt Test for QObject/signal based code.
find_package(GTest CONFIG REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Test)
include(GoogleTest)

# Shared helpers (PDF fixture generator, temp-dir helpers).
qt_add_library(flipx_testsupport STATIC
    common/PdfFixtureBuilder.h common/PdfFixtureBuilder.cpp
    common/TestHelpers.h common/TestHelpers.cpp
)
target_include_directories(flipx_testsupport PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common)
target_link_libraries(flipx_testsupport PUBLIC flipx_core Qt6::Core Qt6::Gui)
flipx_configure_target(flipx_testsupport)

# flipx_add_gtest(<name> SOURCES ... LIBS ...)
function(flipx_add_gtest name)
    cmake_parse_arguments(T "" "" "SOURCES;LIBS" ${ARGN})
    qt_add_executable(${name} ${T_SOURCES} ${PROJECT_SOURCE_DIR}/tests/common/gtest_main.cpp)
    target_link_libraries(${name} PRIVATE GTest::gtest flipx_testsupport ${T_LIBS})
    flipx_configure_target(${name})
    flipx_deploy_pdfium(${name})
    set_target_properties(${name} PROPERTIES WIN32_EXECUTABLE OFF MACOSX_BUNDLE OFF)
    gtest_discover_tests(${name} DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 60
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endfunction()

# flipx_add_qtest(<name> SOURCES ... LIBS ...)
function(flipx_add_qtest name)
    cmake_parse_arguments(T "" "" "SOURCES;LIBS" ${ARGN})
    qt_add_executable(${name} ${T_SOURCES})
    target_link_libraries(${name} PRIVATE Qt6::Test flipx_testsupport ${T_LIBS})
    flipx_configure_target(${name})
    flipx_deploy_pdfium(${name})
    set_target_properties(${name} PROPERTIES WIN32_EXECUTABLE OFF MACOSX_BUNDLE OFF)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
endfunction()

add_subdirectory(pdf)
add_subdirectory(storage)
add_subdirectory(animation)
add_subdirectory(reader)
add_subdirectory(library)
add_subdirectory(audio)
