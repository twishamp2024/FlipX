# Shared compiler configuration for every FlipX target.

# flipx_configure_target(<target>)
#   Applies warning levels and common definitions to a FlipX-owned target.
#   Third-party code is never passed through this function.
function(flipx_configure_target target)
    target_compile_features(${target} PUBLIC cxx_std_20)
    target_compile_definitions(${target} PRIVATE
        QT_NO_FOREACH
        QT_DISABLE_DEPRECATED_UP_TO=0x060500)

    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
        if(FLIPX_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            -Wall -Wextra -Wpedantic -Wshadow=local -Wnon-virtual-dtor
            -Woverloaded-virtual -Wcast-qual -Wformat=2)
        if(FLIPX_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()

    if(MINGW)
        # Large, mostly-template translation units (moc, Qt headers) can exceed
        # the default COFF section limit with GCC.
        target_compile_options(${target} PRIVATE -Wa,-mbig-obj)
    endif()
endfunction()
