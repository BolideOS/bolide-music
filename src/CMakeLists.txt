find_package(Qt5 REQUIRED COMPONENTS Core DBus Qml Quick)

find_package(Qt5QuickCompiler)
if(Qt5QuickCompiler_FOUND)
	qtquick_compiler_add_resources(RESOURCES resources.qrc)
else()
	qt5_add_resources(RESOURCES resources.qrc)
endif()

set(CMAKE_AUTOMOC ON)

add_library(bolide-music
	main.cpp
	musiclibrary.cpp
	powerdaudiolease.cpp
	audiooutput.cpp
	audiosession.cpp
	${RESOURCES})
set_target_properties(bolide-music PROPERTIES PREFIX "")

target_link_libraries(bolide-music PUBLIC
	AsteroidApp
	Qt5::Core
	Qt5::DBus
	Qt5::Qml
	Qt5::Quick)

install(TARGETS bolide-music
	DESTINATION ${CMAKE_INSTALL_LIBDIR})
