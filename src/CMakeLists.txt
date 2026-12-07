add_subdirectory(core)
add_subdirectory(app)
add_subdirectory(ui)

# WIN32 is ignored off Windows; MACOSX_BUNDLE is ignored on Windows. Both are harmless together.
qt_add_executable(giga-strata WIN32 MACOSX_BUNDLE main.cpp)
target_compile_definitions(giga-strata PRIVATE GIGA_STRATA_VERSION="${PROJECT_VERSION}")
giga_strata_warnings(giga-strata)
target_link_libraries(giga-strata PRIVATE giga_app giga_appplugin giga_ui giga_uiplugin giga_core
                                          Qt6::Widgets Qt6::Quick Qt6::QuickControls2)

if(APPLE)
    # MACOSX_BUNDLE_ICON_FILE only names the icon; copy the .icns into Contents/Resources.
    set_source_files_properties(${CMAKE_SOURCE_DIR}/assets/app-icon.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(giga-strata PRIVATE ${CMAKE_SOURCE_DIR}/assets/app-icon.icns)
    # The MLX engine's launcher (docs/08 section 4); build-mlx-runtime.sh supplies the runtime.
    set_source_files_properties(${CMAKE_SOURCE_DIR}/packaging/mlx/giga_mlx_serve.py
                                PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(giga-strata PRIVATE ${CMAKE_SOURCE_DIR}/packaging/mlx/giga_mlx_serve.py)
    set_target_properties(giga-strata PROPERTIES
        OUTPUT_NAME "Giga Strata"                        # -> build/<cfg>/bin/Giga Strata.app
        MACOSX_BUNDLE_BUNDLE_NAME "Giga Strata"
        # Must match the executable file name (OUTPUT_NAME) or macdeployqt and LaunchServices,
        # which read CFBundleExecutable, cannot find the binary inside the bundle.
        MACOSX_BUNDLE_EXECUTABLE_NAME "Giga Strata"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.chriscoletech.giga-strata"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_ICON_FILE "app-icon.icns"
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/packaging/Info.plist.in")
endif()
