add_executable(gqrx_tx_audio_epoch_test
    tx_audio_epoch_test.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_audio_epoch.cpp
)
target_include_directories(gqrx_tx_audio_epoch_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(gqrx_tx_audio_epoch_test PRIVATE
    gnuradio::gnuradio-blocks
)
if(Qt6_FOUND)
    set_property(TARGET gqrx_tx_audio_epoch_test PROPERTY CXX_STANDARD 17)
else()
    set_property(TARGET gqrx_tx_audio_epoch_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_tx_audio_epoch_test COMMAND gqrx_tx_audio_epoch_test)

add_executable(gqrx_tx_foundation_test
    tx_foundation_test.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/tx_device_descriptor.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/tx_sink_session.cpp
)
target_include_directories(gqrx_tx_foundation_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${GNURADIO_OSMOSDR_INCLUDE_DIRS}
)
target_link_libraries(gqrx_tx_foundation_test PRIVATE
    ${GNURADIO_OSMOSDR_LIBRARIES}
    gnuradio::gnuradio-blocks
)
if(Qt6_FOUND)
    set_property(TARGET gqrx_tx_foundation_test PROPERTY CXX_STANDARD 17)
else()
    set_property(TARGET gqrx_tx_foundation_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_tx_foundation_test COMMAND gqrx_tx_foundation_test)

add_executable(gqrx_tx_dsp_reference_test tx_dsp_reference_test.cpp)
target_include_directories(gqrx_tx_dsp_reference_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

if(Qt6_FOUND)
    set_property(TARGET gqrx_tx_dsp_reference_test PROPERTY CXX_STANDARD 17)
else()
    set_property(TARGET gqrx_tx_dsp_reference_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_tx_dsp_reference_test COMMAND gqrx_tx_dsp_reference_test)

add_executable(gqrx_tx_settings_test tx_settings_test.cpp)
target_include_directories(gqrx_tx_settings_test PRIVATE ${CMAKE_SOURCE_DIR}/src/applications/gqrx)

if(Qt6_FOUND)
    set_property(TARGET gqrx_tx_settings_test PROPERTY CXX_STANDARD 17)
else()
    set_property(TARGET gqrx_tx_settings_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_tx_settings_test COMMAND gqrx_tx_settings_test)

add_executable(gqrx_tx_modulator_test
    tx_modulator_test.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_modulator.cpp
)
target_include_directories(gqrx_tx_modulator_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(gqrx_tx_modulator_test PRIVATE
    gnuradio::gnuradio-blocks
)
if(Qt6_FOUND)
    set_property(TARGET gqrx_tx_modulator_test PROPERTY CXX_STANDARD 17)
else()
    set_property(TARGET gqrx_tx_modulator_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_tx_modulator_test COMMAND gqrx_tx_modulator_test)

add_executable(gqrx_tx_baseband_test
    tx_baseband_test.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_baseband.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_modulator.cpp
)
target_include_directories(gqrx_tx_baseband_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(gqrx_tx_baseband_test PRIVATE
    gnuradio::gnuradio-blocks
    gnuradio::gnuradio-filter
)
if(Qt6_FOUND)
    set_property(TARGET gqrx_tx_baseband_test PROPERTY CXX_STANDARD 17)
else()
    set_property(TARGET gqrx_tx_baseband_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_tx_baseband_test COMMAND gqrx_tx_baseband_test)


add_executable(gqrx_tx_graph_session_test
    tx_graph_session_test.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/tx_graph_session.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_audio_epoch.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_baseband.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_modulator.cpp
)
target_include_directories(gqrx_tx_graph_session_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(gqrx_tx_graph_session_test PRIVATE
    gnuradio::gnuradio-blocks
    gnuradio::gnuradio-filter
)
if(Qt6_FOUND)
    set_property(TARGET gqrx_tx_graph_session_test PROPERTY CXX_STANDARD 17)
else()
    set_property(TARGET gqrx_tx_graph_session_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_tx_graph_session_test COMMAND gqrx_tx_graph_session_test)


add_executable(gqrx_tx_runtime_test
    tx_runtime_test.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/tx_device_descriptor.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/tx_sink_session.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/tx_graph_session.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/tx_runtime.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_audio_epoch.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_baseband.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_modulator.cpp
)
target_include_directories(gqrx_tx_runtime_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${GNURADIO_OSMOSDR_INCLUDE_DIRS}
)
target_link_libraries(gqrx_tx_runtime_test PRIVATE
    ${GNURADIO_OSMOSDR_LIBRARIES}
    gnuradio::gnuradio-blocks
    gnuradio::gnuradio-filter
)
if(Qt6_FOUND)
    set_property(TARGET gqrx_tx_runtime_test PROPERTY CXX_STANDARD 17)
else()
    set_property(TARGET gqrx_tx_runtime_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_tx_runtime_test COMMAND gqrx_tx_runtime_test)


add_executable(gqrx_tx_audio_capture_test
    tx_audio_capture_test.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/tx_audio_capture.cpp
    ${CMAKE_SOURCE_DIR}/src/dsp/tx_audio_epoch.cpp
)
target_include_directories(gqrx_tx_audio_capture_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
target_link_libraries(gqrx_tx_audio_capture_test PRIVATE
    gnuradio::gnuradio-audio
    gnuradio::gnuradio-blocks
)
if(Qt6_FOUND)
    set_property(TARGET gqrx_tx_audio_capture_test PROPERTY CXX_STANDARD 17)
else()
    set_property(TARGET gqrx_tx_audio_capture_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_tx_audio_capture_test COMMAND gqrx_tx_audio_capture_test)


add_executable(gqrx_remote_ptt_test
    remote_ptt_test.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/remote_control.cpp
    ${CMAKE_SOURCE_DIR}/src/applications/gqrx/remote_control.h
)
target_include_directories(gqrx_remote_ptt_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
if(Qt6_FOUND)
    target_link_libraries(gqrx_remote_ptt_test PRIVATE
        Qt6::Core
        Qt6::Network
        Qt6::Widgets
    )
    set_property(TARGET gqrx_remote_ptt_test PROPERTY CXX_STANDARD 17)
else()
    target_link_libraries(gqrx_remote_ptt_test PRIVATE
        Qt5::Core
        Qt5::Network
        Qt5::Widgets
    )
    set_property(TARGET gqrx_remote_ptt_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_remote_ptt_test COMMAND gqrx_remote_ptt_test)


add_executable(gqrx_docktxctl_test
    docktxctl_test.cpp
    ${CMAKE_SOURCE_DIR}/src/qtgui/docktxctl.cpp
    ${CMAKE_SOURCE_DIR}/src/qtgui/docktxctl.h
)
target_include_directories(gqrx_docktxctl_test PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)
if(Qt6_FOUND)
    target_link_libraries(gqrx_docktxctl_test PRIVATE
        Qt6::Core
        Qt6::Widgets
    )
    set_property(TARGET gqrx_docktxctl_test PROPERTY CXX_STANDARD 17)
else()
    target_link_libraries(gqrx_docktxctl_test PRIVATE
        Qt5::Core
        Qt5::Widgets
    )
    set_property(TARGET gqrx_docktxctl_test PROPERTY CXX_STANDARD 14)
endif()

add_test(NAME gqrx_docktxctl_test COMMAND gqrx_docktxctl_test)
set_tests_properties(gqrx_docktxctl_test PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
