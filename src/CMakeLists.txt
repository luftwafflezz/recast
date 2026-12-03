# Engine: everything that talks to ffmpeg. No widgets, so it can be tested headless.
add_library(recastcore STATIC
    core/appsettings.cpp        core/appsettings.h
    core/codecs.cpp             core/codecs.h
    core/commands.cpp           core/commands.h
    core/convertsettings.cpp    core/convertsettings.h
    core/ffmpegrunner.cpp       core/ffmpegrunner.h
    core/framegrabber.cpp       core/framegrabber.h
    core/job.h
    core/jobqueue.cpp           core/jobqueue.h
    core/mediainfo.cpp          core/mediainfo.h
    core/outputnaming.cpp       core/outputnaming.h
    core/presets.cpp            core/presets.h
    core/prober.cpp             core/prober.h
    core/progressparser.cpp     core/progressparser.h
    core/subtitletext.cpp       core/subtitletext.h
    core/timefmt.cpp            core/timefmt.h
    core/toolchain.cpp          core/toolchain.h
)
target_include_directories(recastcore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(recastcore PUBLIC Qt6::Core Qt6::Gui)
target_compile_definitions(recastcore PUBLIC RECAST_VERSION="${PROJECT_VERSION}")

# Interface: widgets, pages and the main window.
add_library(recastui STATIC
    ui/appcontext.cpp               ui/appcontext.h
    ui/joblogdialog.cpp             ui/joblogdialog.h
    ui/jobspanel.cpp                ui/jobspanel.h
    ui/mainwindow.cpp               ui/mainwindow.h
    ui/preferencesdialog.cpp        ui/preferencesdialog.h
    ui/toolicons.cpp                ui/toolicons.h
    ui/toolpage.cpp                 ui/toolpage.h
    ui/uiutil.cpp                   ui/uiutil.h
    ui/pages/convertpage.cpp        ui/pages/convertpage.h
    ui/pages/extractaudiopage.cpp   ui/pages/extractaudiopage.h
    ui/pages/gifpage.cpp            ui/pages/gifpage.h
    ui/pages/mergepage.cpp          ui/pages/mergepage.h
    ui/pages/subtitlepage.cpp       ui/pages/subtitlepage.h
    ui/pages/trimpage.cpp           ui/pages/trimpage.h
    ui/widgets/cliprangewidget.cpp  ui/widgets/cliprangewidget.h
    ui/widgets/commandpreview.cpp   ui/widgets/commandpreview.h
    ui/widgets/filelistwidget.cpp   ui/widgets/filelistwidget.h
    ui/widgets/framepreview.cpp     ui/widgets/framepreview.h
    ui/widgets/outputpicker.cpp     ui/widgets/outputpicker.h
    ui/widgets/rangeslider.cpp      ui/widgets/rangeslider.h
    ui/widgets/sourcepicker.cpp     ui/widgets/sourcepicker.h
)
target_link_libraries(recastui PUBLIC recastcore Qt6::Widgets)

# The application itself.
# WIN32: no console window beside the GUI. Both keywords are ignored on Linux.
qt_add_executable(recast WIN32 MACOSX_BUNDLE main.cpp)
qt_add_resources(recast "appicon"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}/resources"
    FILES "${PROJECT_SOURCE_DIR}/resources/recast.svg")
target_link_libraries(recast PRIVATE recastui)
# Keep the program at the top of the build folder: build/recast
set_target_properties(recast PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    MACOSX_BUNDLE_BUNDLE_NAME "Recast"
    MACOSX_BUNDLE_GUI_IDENTIFIER "local.recast.Recast"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")

install(TARGETS recast
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
    install(FILES "${PROJECT_SOURCE_DIR}/resources/recast.desktop" DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES "${PROJECT_SOURCE_DIR}/resources/recast.svg" DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()
