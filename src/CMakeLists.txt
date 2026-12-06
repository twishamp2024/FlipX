# Application modules. Each module is a static library with `src/` as its
# public include root, so headers are included as "module/Header.h".
add_subdirectory(core)
add_subdirectory(pdf)
add_subdirectory(storage)
add_subdirectory(animation)
add_subdirectory(reader)
add_subdirectory(library)
add_subdirectory(platform)
add_subdirectory(audio)
