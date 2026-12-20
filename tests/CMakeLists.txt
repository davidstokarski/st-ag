# Whole-plugin tests.  StAgPluginTests [--list] [--only a,b] [--snapshot <dir> [--shot text]]  (see Harness.h)
# Links the plugin's shared-code library, so it exercises the real processor. Every tests/*.cpp is compiled in.
juce_add_console_app(StAgPluginTests PRODUCT_NAME "StAgPluginTests")
file(GLOB STAG_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/*.cpp" "${CMAKE_CURRENT_LIST_DIR}/*.h")
target_sources(StAgPluginTests PRIVATE ${STAG_TEST_SOURCES})
target_compile_features(StAgPluginTests PRIVATE cxx_std_20)
target_link_libraries(StAgPluginTests PRIVATE STAG)
target_include_directories(StAgPluginTests PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../Source")
target_include_directories(StAgPluginTests PRIVATE $<TARGET_PROPERTY:STAG,INCLUDE_DIRECTORIES>)
# the plug-in's definitions, except the one the console app sets itself
target_compile_definitions(StAgPluginTests PRIVATE
    $<FILTER:$<TARGET_PROPERTY:STAG,COMPILE_DEFINITIONS>,EXCLUDE,^JUCE_STANDALONE_APPLICATION>
    $<FILTER:$<TARGET_PROPERTY:STAG,INTERFACE_COMPILE_DEFINITIONS>,EXCLUDE,^JUCE_STANDALONE_APPLICATION>)
if(APPLE)
    target_link_libraries(StAgPluginTests PRIVATE "-framework AudioToolbox")
endif()
