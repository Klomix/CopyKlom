cmake_minimum_required(VERSION 3.16)

project(CopyKlom VERSION 0.1 LANGUAGES CXX)   # ← ИЗМЕНЕНО

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)

set(PROJECT_SOURCES
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    infowindow/infowindow.cpp
    infowindow/infowindow.h
    infowindow/infowindow.ui
)

if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
    qt_add_executable(CopyKlom    # ← ИЗМЕНЕНО
        MANUAL_FINALIZATION
        ${PROJECT_SOURCES}
    )
else()
    if(ANDROID)
        add_library(CopyKlom SHARED    # ← ИЗМЕНЕНО
            ${PROJECT_SOURCES}
        )
    else()
        add_executable(CopyKlom    # ← ИЗМЕНЕНО
            ${PROJECT_SOURCES}
        )
    endif()
endif()

target_link_libraries(CopyKlom PRIVATE Qt${QT_VERSION_MAJOR}::Widgets)    # ← ИЗМЕНЕНО

if(${QT_VERSION} VERSION_LESS 6.1.0)
  set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.example.CopyKlom)    # ← ИЗМЕНЕНО
endif()
set_target_properties(CopyKlom PROPERTIES    # ← ИЗМЕНЕНО
    ${BUNDLE_ID_OPTION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)

include(GNUInstallDirs)
install(TARGETS CopyKlom    # ← ИЗМЕНЕНО
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(QT_VERSION_MAJOR EQUAL 6)
    qt_finalize_executable(CopyKlom)    # ← ИЗМЕНЕНО
endif()