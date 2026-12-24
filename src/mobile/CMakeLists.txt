# SPDX-License-Identifier: GPL-2.0-or-later
find_package(Qt6 6.9 REQUIRED COMPONENTS Widgets Concurrent)
qt_standard_project_setup(REQUIRES 6.9)

find_package(Threads REQUIRED)
add_library(kpat_games STATIC ../patsolve/spidersearch.cpp spidergame.cpp spidersolver.cpp klondikegame.cpp freecellgame.cpp)
set_target_properties(kpat_games PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_features(kpat_games PUBLIC cxx_std_17)
target_include_directories(kpat_games PRIVATE ..)
target_link_libraries(kpat_games PUBLIC Qt6::Core PRIVATE Threads::Threads)

add_library(kpat_mobile_widgets STATIC cardpainting.cpp cardstage.cpp frameclock.cpp spiderboard.cpp spiderwidget.cpp tableauwidget.cpp)
set_target_properties(kpat_mobile_widgets PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(kpat_mobile_widgets PUBLIC kpat_games Qt6::Widgets PRIVATE Qt6::Concurrent)
if (ANDROID)
    # Display frame callbacks
    target_link_libraries(kpat_mobile_widgets PRIVATE android)
endif()

qt_add_executable(kpat-mobile MANUAL_FINALIZATION main.cpp)
target_link_libraries(kpat-mobile PRIVATE kpat_mobile_widgets)
if (ANDROID)
    set_target_properties(kpat-mobile PROPERTIES
        QT_ANDROID_PACKAGE_NAME org.kde.kpat.mobile
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
        QT_ANDROID_APP_NAME "KPat Mobile"
        QT_ANDROID_VERSION_CODE 2
        QT_ANDROID_VERSION_NAME "1.1-debug"
        QT_ANDROID_COMPILE_SDK_VERSION 36
        QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_SDK_BUILD_TOOLS_REVISION 36.0.0
    )
endif()
qt_finalize_executable(kpat-mobile)

if (NOT ANDROID AND BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    add_executable(mobile-klondike-test ../../autotests/mobile_klondike.cpp)
    target_include_directories(mobile-klondike-test PRIVATE .)
    target_link_libraries(mobile-klondike-test PRIVATE kpat_games Qt6::Test)
    add_test(NAME kpat-mobile-klondike COMMAND mobile-klondike-test)

    add_executable(mobile-freecell-test ../../autotests/mobile_freecell.cpp)
    target_include_directories(mobile-freecell-test PRIVATE .)
    target_link_libraries(mobile-freecell-test PRIVATE kpat_games Qt6::Test)
    add_test(NAME kpat-mobile-freecell COMMAND mobile-freecell-test)

    add_executable(spider-search-test ../../autotests/spidersearch.cpp)
    target_include_directories(spider-search-test PRIVATE ..)
    target_link_libraries(spider-search-test PRIVATE kpat_games Qt6::Test Threads::Threads)
    add_test(NAME kpat-spider-search COMMAND spider-search-test)

    add_executable(mobile-spider-test ../../autotests/mobile_spider.cpp)
    target_include_directories(mobile-spider-test PRIVATE .)
    target_link_libraries(mobile-spider-test PRIVATE kpat_games Qt6::Test)
    add_test(NAME kpat-mobile-spider COMMAND mobile-spider-test)

    add_executable(mobile-interface-test ../../autotests/mobile_interface.cpp)
    target_include_directories(mobile-interface-test PRIVATE .)
    target_link_libraries(mobile-interface-test PRIVATE kpat_mobile_widgets Qt6::Test)
    add_test(NAME kpat-mobile-interface COMMAND mobile-interface-test)
    set_tests_properties(kpat-mobile-interface PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(mobile-shuffle-test ../../autotests/shuffle_test.cpp)
    target_include_directories(mobile-shuffle-test PRIVATE ..)
    target_link_libraries(mobile-shuffle-test PRIVATE Qt6::Test)
    add_test(NAME kpat-mobile-shuffle COMMAND mobile-shuffle-test)
endif()
