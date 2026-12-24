cmake_minimum_required(VERSION 3.18)
project(HindEngine LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(HIND_BUILD_TESTS "Build unit tests" ON)

add_subdirectory(engine)

if(HIND_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

option(HIND_BUILD_TOOLS "Build host tools" ON)
if(HIND_BUILD_TOOLS)
    add_executable(hind_ashen_builder tools/ashen_builder.cpp)
    target_link_libraries(hind_ashen_builder PRIVATE hind_engine)
endif()
