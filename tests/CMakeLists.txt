# Each test is a small program of its own, run by ctest
find_package(Qt6 REQUIRED COMPONENTS Test)

function(add_explorer_test name)
    add_executable(${name} ${name}.cpp ${ARGN})
    target_include_directories(${name} PRIVATE
        ${CMAKE_SOURCE_DIR}/src/data
        ${CMAKE_SOURCE_DIR}/src/model
        ${CMAKE_SOURCE_DIR}/src/ui
        ${CMAKE_SOURCE_DIR}/src
    )
    target_link_libraries(${name} PRIVATE Qt6::Test Qt6::Core KF6::KIOCore)
    add_test(NAME ${name} COMMAND ${name})
    # The same language everywhere, and no window on screen
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "LC_ALL=C.UTF-8;QT_QPA_PLATFORM=offscreen")
endfunction()

add_explorer_test(test_filenames ../src/model/FileNames.cpp)
add_explorer_test(test_searchquery ../src/model/SearchQuery.cpp)
add_explorer_test(test_typedaddress
    ../src/model/TypedAddress.cpp ../src/model/SearchQuery.cpp)
