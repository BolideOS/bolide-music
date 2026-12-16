cmake_minimum_required(VERSION 3.16)

project(bolide-music-tests LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt5 COMPONENTS Core DBus Network Test REQUIRED)

enable_testing()

add_executable(tst_musiclibrary
    tst_musiclibrary.cpp
    ../src/musiclibrary.cpp
    ../src/musiclibrary.h)
target_include_directories(tst_musiclibrary PRIVATE ../src)
target_link_libraries(tst_musiclibrary PRIVATE Qt5::Core Qt5::Test)
add_test(NAME tst_musiclibrary COMMAND tst_musiclibrary)

add_executable(tst_audio
    tst_audio.cpp
    ../src/audiooutput.cpp
    ../src/audiooutput.h
    ../src/audiosession.cpp
    ../src/audiosession.h
    ../src/powerdaudiolease.cpp
    ../src/powerdaudiolease.h)
target_include_directories(tst_audio PRIVATE ../src)
target_link_libraries(tst_audio PRIVATE Qt5::Core Qt5::DBus Qt5::Test)
target_compile_definitions(tst_audio PRIVATE
    FAKE_PACTL=\"${CMAKE_CURRENT_SOURCE_DIR}/fake-pactl.sh\")
add_test(NAME tst_audio COMMAND tst_audio)

# The player and service on a fake decoder, which stands in for QtMultimedia
# (the host has none). Everything else in the headless side is real.
set(PLAYER_SOURCES
    ../src/audiooutput.cpp
    ../src/audiooutput.h
    ../src/audiosession.cpp
    ../src/audiosession.h
    ../src/musiclibrary.cpp
    ../src/musiclibrary.h
    ../src/musicplayer.cpp
    ../src/musicplayer.h
    ../src/musicservice.cpp
    ../src/musicservice.h
    ../src/playbackbackend.h
    ../src/powerdaudiolease.cpp
    ../src/powerdaudiolease.h
    ../src/uploadnetwork.h
    ../src/uploadpage.h
    ../src/uploadserver.cpp
    ../src/uploadserver.h
    ../src/uploadsession.cpp
    ../src/uploadsession.h
    faketransport.h
    fakebackend.h)

add_executable(tst_musicplayer tst_musicplayer.cpp ${PLAYER_SOURCES})
target_include_directories(tst_musicplayer PRIVATE ../src .)
target_link_libraries(tst_musicplayer PRIVATE Qt5::Core Qt5::DBus Qt5::Network Qt5::Test)
target_compile_definitions(tst_musicplayer PRIVATE
    FAKE_PACTL=\"${CMAKE_CURRENT_SOURCE_DIR}/fake-pactl.sh\")
add_test(NAME tst_musicplayer COMMAND tst_musicplayer)
set_tests_properties(tst_musicplayer PROPERTIES ENVIRONMENT
    "DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent")

# The upload server on real localhost sockets and a temporary directory, and
# the upload session and Wi-Fi bring-up on fakes for the radio and the lease.
add_executable(tst_upload
    tst_upload.cpp
    fakenetwork.h
    faketransport.h
    ../src/musiclibrary.cpp
    ../src/musiclibrary.h
    ../src/powerdaudiolease.cpp
    ../src/powerdaudiolease.h
    ../src/uploadnetwork.h
    ../src/uploadpage.h
    ../src/uploadserver.cpp
    ../src/uploadserver.h
    ../src/uploadsession.cpp
    ../src/uploadsession.h
    ../src/wifinetwork.cpp
    ../src/wifinetwork.h)
target_include_directories(tst_upload PRIVATE ../src .)
target_link_libraries(tst_upload PRIVATE Qt5::Core Qt5::DBus Qt5::Network Qt5::Test)
add_test(NAME tst_upload COMMAND tst_upload)
set_tests_properties(tst_upload PROPERTIES ENVIRONMENT
    "DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent")

# The QML on its real backends. The UiScale singleton is the unmodified one
# from bolide-ui; everything else under qml-stubs stands in for qml-asteroid,
# which the host does not have.
set(BOLIDE_UI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../meta-bolide/recipes-bolide/bolide-ui"
    CACHE PATH "bolide-ui recipe directory")
if(NOT EXISTS "${BOLIDE_UI_DIR}/files/UiScale.qml")
    message(FATAL_ERROR "UiScale.qml not found under ${BOLIDE_UI_DIR} (set BOLIDE_UI_DIR)")
endif()
file(COPY "${BOLIDE_UI_DIR}/files/qmldir" "${BOLIDE_UI_DIR}/files/UiScale.qml"
    DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/ui-qml/org/bolide/ui")

find_package(Qt5 COMPONENTS Gui Qml Quick REQUIRED)
add_executable(tst_ui
    tst_ui.cpp
    directtransport.h
    ../src/musicclient.cpp
    ../src/musicclient.h
    ../src/musictransport.cpp
    ../src/musictransport.h
    ${PLAYER_SOURCES})
target_include_directories(tst_ui PRIVATE ../src .)
target_link_libraries(tst_ui PRIVATE Qt5::Core Qt5::DBus Qt5::Gui Qt5::Network Qt5::Qml Qt5::Quick Qt5::Test)
target_compile_definitions(tst_ui PRIVATE
    FAKE_PACTL=\"${CMAKE_CURRENT_SOURCE_DIR}/fake-pactl.sh\"
    MAIN_QML=\"${CMAKE_CURRENT_SOURCE_DIR}/../src/main.qml\"
    STUB_QML_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/qml-stubs\"
    UI_QML_DIR=\"${CMAKE_CURRENT_BINARY_DIR}/ui-qml\"
    UI_MOCK_QML_DIR=\"${BOLIDE_UI_DIR}/tests/mock-qml\")
add_test(NAME tst_ui COMMAND tst_ui)
# Software rendering, and no system bus: the host's own BlueZ must not leak
# real paired speakers into the output list.
set_tests_properties(tst_ui PROPERTIES ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;DBUS_SYSTEM_BUS_ADDRESS=unix:path=/nonexistent")
