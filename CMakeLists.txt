cmake_minimum_required(VERSION 3.16)

project(Translator VERSION 0.1 LANGUAGES CXX)

option(TRANSLATOR_BUILD_GUI "Build Qt GUI application target" ON)

if(TRANSLATOR_BUILD_GUI)
    set(CMAKE_AUTOUIC ON)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(TRANSLATOR_BUILD_GUI)
    find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
    find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)
endif()

set(PROJECT_SOURCES
        main.cpp
        mainwindow.cpp
        mainwindow.h
        mainwindow.ui
)

enable_testing()

if(TRANSLATOR_BUILD_GUI)
    if(${QT_VERSION_MAJOR} GREATER_EQUAL 6)
        qt_add_executable(Translator
            MANUAL_FINALIZATION
            ${PROJECT_SOURCES}
            Translator.hpp
            Translator.cpp
            AppLogic.hpp
            AppLogic.cpp
        )
    else()
        if(ANDROID)
            add_library(Translator SHARED
                ${PROJECT_SOURCES}
            )
        else()
            add_executable(Translator
                ${PROJECT_SOURCES}
            )
        endif()
    endif()

    target_link_libraries(Translator PRIVATE Qt${QT_VERSION_MAJOR}::Widgets)
endif()

add_executable(translator_tests
    translator_tests.cpp
    Translator.cpp
    Translator.hpp
    AppLogic.cpp
    AppLogic.hpp
)
target_compile_features(translator_tests PRIVATE cxx_std_17)
add_test(NAME translator_tests COMMAND translator_tests)

add_executable(translator_cli
    tools/translator_cli.cpp
    Translator.cpp
    Translator.hpp
    AppLogic.cpp
    AppLogic.hpp
)
target_compile_features(translator_cli PRIVATE cxx_std_17)
target_include_directories(translator_cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# Если будешь собирать под iOS/macOS, можно задать фиксированный идентификатор бандла вручную.
if(TRANSLATOR_BUILD_GUI)
    if(${QT_VERSION} VERSION_LESS 6.1.0)
      set(BUNDLE_ID_OPTION MACOSX_BUNDLE_GUI_IDENTIFIER com.example.Translator)
    endif()
    set_target_properties(Translator PROPERTIES
        ${BUNDLE_ID_OPTION}
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
        MACOSX_BUNDLE TRUE
        WIN32_EXECUTABLE TRUE
    )
endif()

include(GNUInstallDirs)
if(TRANSLATOR_BUILD_GUI)
    install(TARGETS Translator
        BUNDLE DESTINATION .
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )

    if(QT_VERSION_MAJOR EQUAL 6)
        qt_finalize_executable(Translator)
    endif()
endif()
