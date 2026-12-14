cmake_minimum_required(VERSION 3.16)
project(AETHER_16 LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(aether_core
    src/cpu.cpp
    src/memory.cpp
    src/aex_loader.cpp
    src/assembler.cpp
)
target_include_directories(aether_core PUBLIC include)
target_compile_options(aether_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(aether_cli
    app/cli_main.cpp
)

target_link_libraries(aether_cli PRIVATE aether_core)

option(AETHER_BUILD_QML "Build cross-platform Qt6/QML Aether playground" ON)

if(AETHER_BUILD_QML)
    find_package(Qt6 6.2 REQUIRED COMPONENTS Quick QuickControls2 Widgets)
    set(CMAKE_AUTOMOC ON)

    qt_add_executable(aether_playground
        app/gui/QML/main.cpp
        app/gui/emulator_bridge.hpp
        app/gui/emulator_bridge.cpp
    )

    set_source_files_properties(app/gui/QML/Main.qml
        PROPERTIES QT_RESOURCE_ALIAS Main.qml
    )

    qt_add_qml_module(aether_playground
        URI AetherPlayground
        VERSION 1.0
        QML_FILES
            app/gui/QML/Main.qml
    )

    target_include_directories(aether_playground PRIVATE
        include
        app/gui
    )

    target_link_libraries(aether_playground PRIVATE
        aether_core
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::Widgets
    )

    install(TARGETS aether_playground
        RUNTIME DESTINATION bin
    )

    if(BUILD_TESTING)
        add_executable(aether_bridge_file_tests
            tests/bridge_file_workflow.cpp
            app/gui/emulator_bridge.hpp
            app/gui/emulator_bridge.cpp
        )
        target_include_directories(aether_bridge_file_tests PRIVATE
            include
            app/gui
        )
        target_link_libraries(aether_bridge_file_tests PRIVATE
            aether_core
            Qt6::Widgets
        )
        add_test(NAME aether_bridge_file_workflow COMMAND aether_bridge_file_tests)
        set_tests_properties(aether_bridge_file_workflow PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            TIMEOUT 10
        )
    endif()
endif()