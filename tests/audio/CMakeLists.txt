# Audio synthesis (pure logic, no audio device needed).
flipx_add_gtest(tst_pageturnsound
    SOURCES tst_pageturnsound.cpp
    LIBS flipx_audio)

# Platform services: URL safety rules and small helpers.
flipx_add_gtest(tst_platformservices
    SOURCES tst_platformservices.cpp
    LIBS flipx_platform Qt6::Test)
