set(GQRX_SRC_DIR ${CMAKE_SOURCE_DIR}/src)

if(Qt6_FOUND)
    set(GQRX_TEST_CXX_STANDARD 17)
else()
    set(GQRX_TEST_CXX_STANDARD 14)
endif()

add_executable(test_iq_bridge
    test_iq_bridge.cpp
    ${GQRX_SRC_DIR}/dsp/iq_bridge.cpp
)
target_include_directories(test_iq_bridge PRIVATE ${GQRX_SRC_DIR})
target_link_libraries(test_iq_bridge gnuradio::gnuradio-blocks)
set_property(TARGET test_iq_bridge PROPERTY CXX_STANDARD ${GQRX_TEST_CXX_STANDARD})

add_test(NAME test_iq_bridge COMMAND test_iq_bridge)
