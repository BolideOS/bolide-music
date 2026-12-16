find_package(Qt5 REQUIRED COMPONENTS Core DBus Network Qml Quick Multimedia)

find_package(Qt5QuickCompiler)
if(Qt5QuickCompiler_FOUND)
	qtquick_compiler_add_resources(RESOURCES resources.qrc)
else()
	qt5_add_resources(RESOURCES resources.qrc)
endif()

set(CMAKE_AUTOMOC ON)

# Everything that is not tied to the window or to QtMultimedia: the audio path,
# the playback state machine, the D-Bus service object and the app-side client.
add_library(bolide-music-core STATIC
	audiooutput.cpp
	audiosession.cpp
	musicclient.cpp
	musiclibrary.cpp
	musicplayer.cpp
	musicservice.cpp
	musictransport.cpp
	playbackbackend.h
	powerdaudiolease.cpp
	uploadnetwork.h
	uploadpage.h
	uploadserver.cpp
	uploadsession.cpp
	wifinetwork.cpp)
set_target_properties(bolide-music-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(bolide-music-core PUBLIC
	Qt5::Core
	Qt5::DBus
	Qt5::Network)

# The window (loaded by invoker): the library list and a remote control for the
# service. The shell closes this window when the display turns off.
add_library(bolide-music
	main.cpp
	${RESOURCES})
set_target_properties(bolide-music PROPERTIES PREFIX "")
target_link_libraries(bolide-music PUBLIC
	AsteroidApp
	bolide-music-core
	Qt5::Core
	Qt5::DBus
	Qt5::Qml
	Qt5::Quick)

# The headless half: owns the decoder and the audio lease, so playback goes on
# with the window closed and the display off.
add_executable(bolide-music-service
	service_main.cpp
	qtmediabackend.cpp)
target_link_libraries(bolide-music-service PRIVATE
	bolide-music-core
	Qt5::Multimedia)

install(TARGETS bolide-music
	DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(TARGETS bolide-music-service
	RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
