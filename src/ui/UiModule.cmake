# The Lyric user interface: a QML module ("Lyric.UI") compiled into the `lyric`
# executable.
#
# This is include()d from src/CMakeLists.txt, NOT add_subdirectory()'d: Qt's
# qt_add_qml_module() must run in the same directory scope as the executable it
# extends, otherwise the build has a dependency cycle (a known limitation of
# Qt 6.4 - 6.5).
#
# Keep the engine libraries Qt-free: this folder is the only place that knows
# about QML. Screens talk to the engine through small QObject adapters (added
# alongside the screens that need them).

set(LYRIC_UI_DIR "${CMAKE_CURRENT_LIST_DIR}")

# Paths are relative to src/ui. Add every new .qml file here.
set(LYRIC_UI_QML
    Main.qml
    Theme.qml
    Icons.qml
    Format.qml
    App.qml
    Icon.qml
    TransportButton.qml
    SeekBar.qml
    VolumeSlider.qml
    LyricsView.qml
    NowPlayingCard.qml
    InfoPanel.qml
    QueuePanel.qml
    Panel.qml
    SidePanel.qml
    Chip.qml
    NavItem.qml
    PlaylistRow.qml
    Sidebar.qml
    SearchField.qml
    Avatar.qml
    TopBar.qml
    EmptyState.qml
    Cover.qml
    PillButton.qml
    TrackRow.qml
    CompactTrackRow.qml
    MediaCard.qml
    YtRow.qml
    DownloadRow.qml
    DownloadDialog.qml
    ArtistBubble.qml
    WideCard.qml
    ContextMenu.qml
    NamePrompt.qml
    Toast.qml
    FolderPicker.qml
    DetailView.qml
    PageFrame.qml
    pages/DiscoverPage.qml
    pages/DownloadsPage.qml
    pages/HomePage.qml
    pages/LibraryPage.qml
    pages/PlaylistsPage.qml
    pages/SettingsPage.qml
    pages/NowPlayingPage.qml
    IdleCanvas.qml
    LoopingVisual.qml
    MiniPlayer.qml
    ToggleSwitch.qml
    SegmentedControl.qml
    EqSlider.qml
    SoundSliderRow.qml
    SoundMeter.qml
    BassCurveView.qml
    SoundOutputSection.qml
    SoundLevelSection.qml
    SoundBassSection.qml
    SoundDiagnosticsSection.qml
    SoundPanel.qml
    VideoQueuePanel.qml
    VideoShelf.qml
    ForYouView.qml
    SettingsSection.qml
    SettingsRow.qml
    ProfileDialog.qml
    PicturePicker.qml
    Slider01.qml
    VideoPage.qml
    VideoOverlay.qml
    VideoMenu.qml
    SeriesPanel.qml
    EpisodeRow.qml
    ContinueCard.qml
    DiscoverCard.qml
    ModeButton.qml
    QueueRow.qml
    ShimmerClock.qml
    ShimmerBlock.qml
    FeedSkeleton.qml
    VideoGrid.qml
    SkeletonRows.qml
    VideoCard.qml
    ShelfHeader.qml
    QuickPicksGrid.qml
    ArtistRow.qml
    ShelfRow.qml
    SearchDropdown.qml
)
# The artwork blur needs QtQuick.Effects (MultiEffect), which exists from Qt 6.5; on older Qt the file is left out
# and the QML falls back to the plain glow (see GlassController::blurAvailable).
if(Qt6_VERSION VERSION_GREATER_EQUAL 6.5)
    list(APPEND LYRIC_UI_QML ArtworkBlur.qml)
endif()
set(LYRIC_UI_RESOURCES
    fonts/Inter-Light.ttf
    fonts/Inter-Regular.ttf
    fonts/Inter-Medium.ttf
    fonts/Inter-SemiBold.ttf
    fonts/Inter-LICENSE.txt
)

# Make the files appear in the module under their short names
# (Lyric/UI/Main.qml rather than Lyric/UI/ui/Main.qml).
set(_qml_files "")
foreach(_f IN LISTS LYRIC_UI_QML LYRIC_UI_RESOURCES)
    set_source_files_properties("${LYRIC_UI_DIR}/${_f}" PROPERTIES QT_RESOURCE_ALIAS "${_f}")
endforeach()
foreach(_f IN LISTS LYRIC_UI_QML)
    list(APPEND _qml_files "${LYRIC_UI_DIR}/${_f}")
endforeach()
set(_resources "")
foreach(_f IN LISTS LYRIC_UI_RESOURCES)
    list(APPEND _resources "${LYRIC_UI_DIR}/${_f}")
endforeach()
# The application icon (also used as the window icon): assets/icon/lyric-256.png -> qrc:/qt/qml/Lyric/UI/lyric-icon.png
set(_app_icon "${LYRIC_UI_DIR}/../../assets/icon/lyric-256.png")
set_source_files_properties("${_app_icon}" PROPERTIES QT_RESOURCE_ALIAS "lyric-icon.png")
list(APPEND _resources "${_app_icon}")

# Theme and Icons are singletons: one shared instance, used as `Theme.accent`.
set_source_files_properties("${LYRIC_UI_DIR}/Theme.qml" "${LYRIC_UI_DIR}/Icons.qml" "${LYRIC_UI_DIR}/Format.qml" "${LYRIC_UI_DIR}/App.qml" "${LYRIC_UI_DIR}/ShimmerClock.qml"
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE
)

# The Qt <-> engine adapters. Everything in here may use Qt; the engine
# libraries it links against may not.
target_sources(lyric PRIVATE
    "${LYRIC_UI_DIR}/PlayerController.hpp"
    "${LYRIC_UI_DIR}/PlayerController.cpp"
    "${LYRIC_UI_DIR}/QueueModel.hpp"
    "${LYRIC_UI_DIR}/QueueModel.cpp"
    "${LYRIC_UI_DIR}/LyricsModel.hpp"
    "${LYRIC_UI_DIR}/LyricsModel.cpp"
    "${LYRIC_UI_DIR}/CoverImageProvider.hpp"
    "${LYRIC_UI_DIR}/CoverImageProvider.cpp"
    "${LYRIC_UI_DIR}/RecordListModel.hpp"
    "${LYRIC_UI_DIR}/RecordListModel.cpp"
    "${LYRIC_UI_DIR}/LibraryController.hpp"
    "${LYRIC_UI_DIR}/LibraryController.cpp"
    "${LYRIC_UI_DIR}/SoundController.hpp"
    "${LYRIC_UI_DIR}/SoundController.cpp"
    "${LYRIC_UI_DIR}/SettingsController.hpp"
    "${LYRIC_UI_DIR}/SettingsController.cpp"
    "${LYRIC_UI_DIR}/SpectrumItem.hpp"
    "${LYRIC_UI_DIR}/SpectrumItem.cpp"
    "${LYRIC_UI_DIR}/InputIdleTracker.hpp"
    "${LYRIC_UI_DIR}/InputIdleTracker.cpp"
    "${LYRIC_UI_DIR}/VideoController.hpp"
    "${LYRIC_UI_DIR}/VideoController.cpp"
    "${LYRIC_UI_DIR}/VideoSurface.hpp"
    "${LYRIC_UI_DIR}/VideoSurface.cpp"
    "${LYRIC_UI_DIR}/SeriesController.hpp"
    "${LYRIC_UI_DIR}/SeriesController.cpp"
    "${LYRIC_UI_DIR}/GlassPolicy.hpp"
    "${LYRIC_UI_DIR}/GlassController.hpp"
    "${LYRIC_UI_DIR}/GlassController.cpp"
    "${LYRIC_UI_DIR}/PluginController.hpp"
    "${LYRIC_UI_DIR}/PluginController.cpp"
    "${LYRIC_UI_DIR}/OsMediaBackend.hpp"
    "${LYRIC_UI_DIR}/OsMediaBackend.cpp"
    "${LYRIC_UI_DIR}/OsMediaIntegration.hpp"
    "${LYRIC_UI_DIR}/OsMediaIntegration.cpp"
    "${LYRIC_UI_DIR}/YtDlp.hpp"
    "${LYRIC_UI_DIR}/YtDlp.cpp"
    "${LYRIC_UI_DIR}/YtWorker.hpp"
    "${LYRIC_UI_DIR}/YtWorker.cpp"
    "${LYRIC_UI_DIR}/YouTubeDiscover.cpp"
    "${LYRIC_UI_DIR}/YtWorkerScript.hpp"
    "${LYRIC_UI_DIR}/YtResolver.hpp"
    "${LYRIC_UI_DIR}/YtResolver.cpp"
    "${LYRIC_UI_DIR}/YtFeed.hpp"
    "${LYRIC_UI_DIR}/YtFeed.cpp"
    "${LYRIC_UI_DIR}/YouTubeController.hpp"
    "${LYRIC_UI_DIR}/YouTubeController.cpp"
    "${LYRIC_UI_DIR}/PulseController.cpp"
)
# The YouTube feed and the yt-dlp / thumbnail downloads use Qt's network classes.
find_package(Qt6 REQUIRED COMPONENTS Network)
target_link_libraries(lyric PRIVATE Qt6::Network)
target_include_directories(lyric PRIVATE "${LYRIC_UI_DIR}")

qt_add_qml_module(lyric
    URI Lyric.UI
    VERSION 1.0
    # Explicit so the resource path is the same on every Qt 6 version:
    # qrc:/qt/qml/Lyric/UI/Main.qml
    RESOURCE_PREFIX /qt/qml
    QML_FILES ${_qml_files}
    RESOURCES ${_resources}
)

# ---- Module 6: operating-system media controls --------------------------------
# Windows: media keys through hot keys on a hidden window (WinMediaKeys.cpp).
# Linux:   MPRIS v2 over D-Bus (needs Qt6::DBus; skipped quietly when Qt has none).
if(WIN32)
    target_sources(lyric PRIVATE "${LYRIC_UI_DIR}/WinMediaKeys.cpp")

    # The System Media Transport Controls (lock-screen card, volume-flyout tile) need the
    # WinRT headers. This only REPORTS whether this toolchain has them (see ADR 0007).
    include(CheckCXXSourceCompiles)
    check_cxx_source_compiles("
        #include <windows.h>
        #include <windows.media.h>
        int main() { ABI::Windows::Media::ISystemMediaTransportControls* p = nullptr; (void)p; return 0; }"
        LYRIC_TOOLCHAIN_HAS_SMTC_HEADERS)
    if(LYRIC_TOOLCHAIN_HAS_SMTC_HEADERS)
        message(STATUS "WinRT SMTC headers found: lock-screen / flyout integration is possible (not enabled yet)")
    else()
        message(STATUS "WinRT SMTC headers not found: using media keys only")
    endif()
elseif(UNIX AND NOT APPLE AND TARGET Qt6::DBus)
    target_sources(lyric PRIVATE
        "${LYRIC_UI_DIR}/MprisBackend.hpp"
        "${LYRIC_UI_DIR}/MprisBackend.cpp")
    target_link_libraries(lyric PRIVATE Qt6::DBus)
    target_compile_definitions(lyric PRIVATE LYRIC_HAVE_DBUS=1)
endif()
