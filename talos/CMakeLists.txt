add_sen_package(
  TARGET talos
  DESCRIPTION "Smart aircraft flown by JSBSim"
  STL_FILES stl/talos/types.stl stl/talos/talos.stl stl/talos/cameras.stl stl/talos/videos.stl
  SOURCES 
    src/airports.cpp src/camera_manager.cpp src/command_post.cpp src/contacts.cpp src/convert.cpp src/effects.cpp src/entity.cpp src/environment.cpp src/federation.cpp src/fleet_manager.cpp src/height_file.cpp src/height_manager.cpp src/iris_ground.cpp src/netn_tools.cpp
    src/playback.cpp src/recordings.cpp src/smart_aircraft.cpp src/tasking.cpp src/transfers.cpp src/video_frames.cpp src/video_manager.cpp src/video_server.cpp src/web_folder.cpp
    sen_replayer/replayed_object.cpp sen_replayer/replayed_object_proxy.cpp
  DEPS rpr_fom iris
  PRIVATE_DEPS sen::util sen::kernel sen::db flight
  SCHEMA_PATH ${CMAKE_CURRENT_BINARY_DIR}
)
if(WIN32)
  target_link_libraries(talos PRIVATE ws2_32)
endif()
