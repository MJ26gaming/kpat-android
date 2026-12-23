# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.22)
project(kpat_widgets_smoke LANGUAGES CXX)

find_package(Qt6 6.9 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup(REQUIRES 6.9)
qt_add_executable(kpat-widgets-smoke MANUAL_FINALIZATION main.cpp)
target_link_libraries(kpat-widgets-smoke PRIVATE Qt6::Widgets)
if (ANDROID)
    set_target_properties(kpat-widgets-smoke PROPERTIES
        QT_ANDROID_PACKAGE_NAME org.kde.kpat.widgetssmoke
        QT_ANDROID_APP_NAME "KPat Widgets Smoke Test"
        QT_ANDROID_COMPILE_SDK_VERSION 36
        QT_ANDROID_TARGET_SDK_VERSION 36
        QT_ANDROID_SDK_BUILD_TOOLS_REVISION 36.0.0
    )
endif()
qt_finalize_executable(kpat-widgets-smoke)
