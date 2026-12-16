cmake_minimum_required(VERSION 3.6.0)

project(bolide-music
	VERSION 0.1.0
	DESCRIPTION "Local music player with quota-limited library and Bluetooth output for BolideOS / AsteroidOS")

find_package(AsteroidApp REQUIRED)

set(CMAKE_MODULE_PATH ${ASTEROID_MODULE_PATH})

include(FeatureSummary)
include(GNUInstallDirs)
include(AsteroidCMakeSettings)
include(AsteroidTranslations)

add_subdirectory(src)

configure_file(${CMAKE_CURRENT_SOURCE_DIR}/bolide-music.in
	${CMAKE_BINARY_DIR}/bolide-music
	@ONLY)

install(PROGRAMS ${CMAKE_BINARY_DIR}/bolide-music
	DESTINATION ${CMAKE_INSTALL_BINDIR})

# bolide-music-push runs on the computer the songs are copied from.
install(PROGRAMS ${CMAKE_CURRENT_SOURCE_DIR}/tools/bolide-music-push
	DESTINATION ${CMAKE_INSTALL_DATADIR}/bolide-music/tools)

build_translations(i18n)
generate_desktop(${CMAKE_SOURCE_DIR} bolide-music)

feature_summary(WHAT ALL FATAL_ON_MISSING_REQUIRED_PACKAGES)
