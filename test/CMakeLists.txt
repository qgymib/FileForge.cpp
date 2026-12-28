find_package(GTest CONFIG REQUIRED)

add_executable(FileForgeTests
    main.cpp
    smoke_test.cpp
    vfs_test.cpp
)
target_link_libraries(FileForgeTests PRIVATE GTest::gtest FileForgeCore)
# Parse sources as UTF-8 on MSVC.
target_compile_options(FileForgeTests PRIVATE
    $<$<CXX_COMPILER_ID:MSVC,Clang>:/utf-8>
)
set_target_properties(FileForgeTests PROPERTIES
    AUTOMOC OFF
    AUTORCC OFF
    AUTOUIC OFF
)

include(GoogleTest)
gtest_discover_tests(FileForgeTests)
