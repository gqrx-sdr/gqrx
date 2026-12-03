#######################################################################################################################
# Add the source files to SRCS_LIST
add_source_files(SRCS_LIST
	gqrx/gqrx.h
	gqrx/main.cpp
	gqrx/mainwindow.cpp
	gqrx/mainwindow.h
	gqrx/receiver.cpp
	gqrx/receiver.h
	gqrx/tx_device_descriptor.cpp
	gqrx/tx_device_descriptor.h
	gqrx/tx_sink_session.cpp
	gqrx/tx_sink_session.h
	gqrx/tx_audio_capture.cpp
	gqrx/tx_audio_capture.h
	gqrx/tx_graph_session.cpp
	gqrx/tx_graph_session.h
	gqrx/tx_runtime.cpp
	gqrx/tx_runtime.h
	gqrx/tx_worker.cpp
	gqrx/tx_worker.h
	gqrx/tx_receiver_session.cpp
	gqrx/remote_control_settings.cpp
	gqrx/remote_control_settings.h
	gqrx/remote_control.cpp
	gqrx/remote_control.h
	gqrx/recentconfig.cpp
	gqrx/recentconfig.h
	gqrx/file_resources.cpp
)

#######################################################################################################################
# Add the UI files to UI_SRCS_LIST
add_source_files(UI_SRCS_LIST
	gqrx/mainwindow.ui
	gqrx/remote_control_settings.ui
)
