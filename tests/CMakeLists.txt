# Unit tests for the transmit path. Enable with -DGQRX_BUILD_TESTS=ON and run
# them with `ctest --output-on-failure` from the build directory.

set(GQRX_SRC_DIR ${CMAKE_SOURCE_DIR}/src)

if(Qt6_FOUND)
    set(GQRX_TEST_QT_LIBS Qt6::Core Qt6::Network Qt6::Widgets)
    set(GQRX_TEST_CXX_STANDARD 17)
else()
    set(GQRX_TEST_QT_LIBS Qt5::Core Qt5::Network Qt5::Widgets)
    set(GQRX_TEST_CXX_STANDARD 14)
endif()

set(GQRX_TEST_GR_LIBS
    gnuradio::gnuradio-analog
    gnuradio::gnuradio-blocks
    gnuradio::gnuradio-filter
    Volk::volk
)

function(gqrx_add_test name)
    add_executable(${name} ${ARGN})
    target_include_directories(${name} PRIVATE ${GQRX_SRC_DIR} ${CMAKE_CURRENT_SOURCE_DIR})
    set_property(TARGET ${name} PROPERTY CXX_STANDARD ${GQRX_TEST_CXX_STANDARD})
    add_test(NAME ${name} COMMAND ${name})
endfunction()

# TX capability detection: pure C++, no Qt or GNU Radio needed.
gqrx_add_test(test_tx_capability
    test_tx_capability.cpp
    ${GQRX_SRC_DIR}/applications/gqrx/tx_device_support.cpp
)
if(SoapySDR_FOUND)
    target_link_libraries(test_tx_capability ${SoapySDR_LIBRARIES})
endif()

# Modulator DSP chain, run through a real GNU Radio flow graph.
gqrx_add_test(test_tx_modulator
    test_tx_modulator.cpp
    ${GQRX_SRC_DIR}/dsp/tx_modulator.cpp
    ${GQRX_SRC_DIR}/dsp/rx_filter.cpp
    ${GQRX_SRC_DIR}/dsp/resampler_xx.cpp
)
target_link_libraries(test_tx_modulator ${GQRX_TEST_GR_LIBS} ${GQRX_TEST_QT_LIBS})

# Hamlib rigctl TX/split protocol over a loopback TCP socket.
gqrx_add_test(test_remote_tx
    test_remote_tx.cpp
    ${GQRX_SRC_DIR}/applications/gqrx/remote_control.cpp
)
target_link_libraries(test_remote_tx ${GQRX_TEST_QT_LIBS})
