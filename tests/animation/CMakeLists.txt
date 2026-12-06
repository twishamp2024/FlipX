# Animation module tests.
#   tst_animation_logic  (GoogleTest): PageCurlEngine math, GestureController
#                        zones/rules, PageTextureCache.
#   tst_animationcontroller (Qt Test): the turn state machine on a manual clock.
#   tst_pagecurlitem     (Qt Test): the item in a real window, grabbed frames.
flipx_add_gtest(tst_animation_logic
    SOURCES tst_pagecurlengine.cpp tst_gesturecontroller.cpp tst_pagetexturecache.cpp
    LIBS flipx_animation)

flipx_add_qtest(tst_animationcontroller
    SOURCES tst_animationcontroller.cpp
    LIBS flipx_animation)

flipx_add_qtest(tst_pagecurlitem
    SOURCES tst_pagecurlitem.cpp
    LIBS flipx_animation Qt6::Quick)
# The item test renders through the platform's real graphics API (D3D on
# Windows); the offscreen platform cannot host a D3D/Vulkan swapchain there.
if(WIN32)
    set_tests_properties(tst_pagecurlitem PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
endif()
