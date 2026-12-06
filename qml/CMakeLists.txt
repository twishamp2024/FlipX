# The FlipX QML module (URI "FlipX"), built as a static library + static
# plugin and linked into the executable (main.cpp: Q_IMPORT_QML_PLUGIN).
#
# Backend types (Settings, Reader, Library, ... and PageCurlItem) live in the
# module "FlipX.Backend", which the application registers at runtime with
# qmlRegisterSingletonInstance()/qmlRegisterType(). qmlcachegen therefore
# cannot see them at build time; files that use them are still compiled to
# byte code, only the ahead-of-time C++ generation is skipped for those
# bindings.

set(flipx_qml_singletons
    themes/Theme.qml
    components/UiState.qml
)
set_source_files_properties(${flipx_qml_singletons} PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

set(flipx_qml_files
    Main.qml
    ${flipx_qml_singletons}

    screens/LibraryScreen.qml
    screens/ReaderScreen.qml
    screens/SettingsScreen.qml

    # basic controls
    components/Icon.qml
    components/FocusRing.qml
    components/FlxToolTip.qml
    components/FlxButton.qml
    components/IconButton.qml
    components/FlxTextField.qml
    components/FlxSearchField.qml
    components/FlxSwitch.qml
    components/FlxSlider.qml
    components/SegmentedControl.qml
    components/FlxMenu.qml
    components/FlxMenuItem.qml
    components/FlxMenuSeparator.qml
    components/LoadingIndicator.qml
    components/ProgressRing.qml
    components/ThinProgressBar.qml
    components/FloatingPanel.qml
    components/FlxScrollBar.qml

    # feedback, dialogs
    components/Banner.qml
    components/ToastHost.qml
    components/EmptyState.qml
    components/FlxDialog.qml
    components/ConfirmDialog.qml
    components/FlxMessageDialog.qml
    components/PasswordDialog.qml
    components/ExternalLinkDialog.qml

    # library
    components/BookCover.qml
    components/BookCard.qml
    components/BookListRow.qml
    components/ContinueReadingCard.qml
    components/DropOverlay.qml

    # reader
    components/BookView.qml
    components/ContinuousView.qml
    components/PageOverlay.qml
    components/SideChevron.qml
    components/ReaderToolbar.qml
    components/ReaderBottomBar.qml
    components/PageNumberField.qml
    components/PageScrubber.qml
    components/ReaderSidePanel.qml
    components/OutlinePane.qml
    components/ThumbnailPane.qml
    components/BookmarkPane.qml
    components/SearchPanel.qml

    # settings
    components/SettingsGroup.qml
    components/SettingRow.qml
    components/ThemeCard.qml
    components/ColorSwatch.qml
    components/ShortcutField.qml
)

qt_add_library(flipx_ui STATIC)
qt_add_qml_module(flipx_ui
    URI FlipX
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    # Must end in the URI so qmllint and qmlls can resolve the module.
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/FlipX"
    QML_FILES ${flipx_qml_files}
)
target_link_libraries(flipx_ui PRIVATE Qt6::Quick Qt6::QuickControls2)
