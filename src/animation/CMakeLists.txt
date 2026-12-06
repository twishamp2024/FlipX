qt_add_library(flipx_animation STATIC
    TurnTypes.h
    PageCurlEngine.h PageCurlEngine.cpp
    AnimationController.h AnimationController.cpp
    GestureController.h GestureController.cpp
    PageTextureCache.h PageTextureCache.cpp
    PageImageSource.h
    PageCurlItem.h PageCurlItem.cpp
    PageCurlMaterials.h PageCurlMaterials.cpp
)
target_include_directories(flipx_animation PUBLIC ${PROJECT_SOURCE_DIR}/src)
target_link_libraries(flipx_animation PUBLIC flipx_core Qt6::Core Qt6::Gui Qt6::Quick)
flipx_configure_target(flipx_animation)

# GPU shaders, compiled by qsb into every shading language the Qt RHI can use
# (SPIR-V for Vulkan, HLSL for Direct3D, MSL for Metal, GLSL for OpenGL).
# Resource paths: :/flipx/shaders/<name>.qsb
qt_add_shaders(flipx_animation "flipx_shaders"
    PREFIX "/flipx"
    BASE "${PROJECT_SOURCE_DIR}"
    FILES
        "${PROJECT_SOURCE_DIR}/shaders/pagecurl.vert"
        "${PROJECT_SOURCE_DIR}/shaders/pagecurl.frag"
        "${PROJECT_SOURCE_DIR}/shaders/shadow.vert"
        "${PROJECT_SOURCE_DIR}/shaders/shadow.frag"
)
