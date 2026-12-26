find_package(GTest CONFIG REQUIRED)

add_executable(FileForgeTests
    main.cpp
    smoke_test.cpp
)
target_link_libraries(FileForgeTests PRIVATE GTest::gtest)
set_target_properties(FileForgeTests PROPERTIES
    AUTOMOC OFF
    AUTORCC OFF
    AUTOUIC OFF
)

include(GoogleTest)
gtest_discover_tests(FileForgeTests)
