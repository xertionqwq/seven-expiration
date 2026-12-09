cmake_minimum_required(VERSION 3.21)

project(day01_qt VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 自动对包含 Q_OBJECT 宏的头文件运行 moc，生成信号槽所需的元对象代码
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets)

add_executable(day01_qt
    main.cpp
    TaskRecord.h
    Worker.h
    Worker.cpp
    TaskTableModel.h
    TaskTableModel.cpp
    MainWindow.h
    MainWindow.cpp
)

target_link_libraries(day01_qt PRIVATE Qt6::Widgets)

if(MSVC)
    target_compile_options(day01_qt PRIVATE /W4 /utf-8)
else()
    target_compile_options(day01_qt PRIVATE -Wall -Wextra)
endif()

# Windows 下复制运行期所需的 Qt DLL（跳过 VC 运行库检查警告，不污染全局 PATH）
if(WIN32)
    get_target_property(_qt6_qmake_exe Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt6_bin_dir "${_qt6_qmake_exe}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt6_bin_dir}")
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET day01_qt POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                    --no-translations
                    --no-opengl-sw
                    --no-system-d3d-compiler
                    --no-compiler-runtime
                    "$<TARGET_FILE:day01_qt>"
            COMMENT "Deploying Qt6 runtime DLLs for day01_qt..."
        )
    endif()
endif()
