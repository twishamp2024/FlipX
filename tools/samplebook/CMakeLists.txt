# flipx_samplebook — host tool that writes an illustrated sample PDF
# (A5, 16 pages) for screenshots, manual testing and demos:
#   flipx_samplebook <output.pdf>
# Generated, not committed: the repository ships no binary documents.
qt_add_executable(flipx_samplebook main.cpp)
target_link_libraries(flipx_samplebook PRIVATE Qt6::Core Qt6::Gui)
set_target_properties(flipx_samplebook PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF)
flipx_configure_target(flipx_samplebook)
