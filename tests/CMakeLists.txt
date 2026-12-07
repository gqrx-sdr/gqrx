add_executable(test_tx_modulator
    test_tx_modulator.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_modulator.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/tx_device_support.cpp
)

target_include_directories(test_tx_modulator PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${GNURADIO_OSMOSDR_INCLUDE_DIRS}
)

target_link_libraries(test_tx_modulator
    gnuradio::gnuradio-runtime
    gnuradio::gnuradio-analog
    gnuradio::gnuradio-blocks
    gnuradio::gnuradio-filter
    gnuradio::gnuradio-fft
)

add_test(NAME test_tx_modulator COMMAND test_tx_modulator)

add_executable(test_remote_tx
    test_remote_tx.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/remote_control.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/remote_control.h
)

target_include_directories(test_remote_tx PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

if(Qt6_FOUND)
    target_link_libraries(test_remote_tx Qt6::Core Qt6::Network Qt6::Widgets)
else()
    target_link_libraries(test_remote_tx Qt5::Core Qt5::Network Qt5::Widgets)
endif()

add_test(NAME test_remote_tx COMMAND test_remote_tx)

add_executable(test_transmitter
    test_transmitter.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/transmitter.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_modulator.cpp
)

target_include_directories(test_transmitter PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${GNURADIO_OSMOSDR_INCLUDE_DIRS}
)

target_link_libraries(test_transmitter
    ${GNURADIO_OSMOSDR_LIBRARIES}
    gnuradio::gnuradio-runtime
    gnuradio::gnuradio-analog
    gnuradio::gnuradio-blocks
    gnuradio::gnuradio-filter
    gnuradio::gnuradio-fft
    gnuradio::gnuradio-audio
)

if(Qt6_FOUND)
    target_link_libraries(test_transmitter Qt6::Core)
else()
    target_link_libraries(test_transmitter Qt5::Core)
endif()

add_test(NAME test_transmitter COMMAND test_transmitter)
