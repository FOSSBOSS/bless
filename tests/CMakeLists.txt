find_package(${QT} COMPONENTS Test REQUIRED)

add_executable(tst_core tst_core.cpp)
target_link_libraries(tst_core PRIVATE blesscore ${QT}::Test)
target_compile_definitions(tst_core PRIVATE BLESS_SOURCE_DIR="${CMAKE_SOURCE_DIR}/..")
add_test(NAME core COMMAND tst_core)

add_executable(tst_gui tst_gui.cpp ../resources/bless.qrc)
target_link_libraries(tst_gui PRIVATE blessgui ${QT}::Test)
add_test(NAME gui COMMAND tst_gui)
