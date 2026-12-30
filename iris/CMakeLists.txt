# The cameras of the image generator Iris as C++: iris.FreeView, iris.AttachView, iris.GimbalView and their sensors.
# Also what it answers about its terrain, ig_interface.RequestManager, and about airports, ig_interface.AirportManager, and the time that it is told,
# ig_interface.CelestialSphere. Its single buildings are iris.BuildingManager, its lights are in iris.IrisControl.
add_sen_package(
  TARGET iris
  DESCRIPTION "Cameras and terrain of Iris"
  BASE_PATH ${CMAKE_CURRENT_LIST_DIR}/stl
  STL_FILES
    stl/iris/common.stl stl/iris/view.stl stl/iris/gimbal.stl stl/iris/sensors/sensor.stl stl/iris/sensors/eo.stl stl/iris/sensors/ir.stl
    stl/iris/feedback.stl stl/iris/streaming.stl stl/iris/iris.stl stl/iris/buildings.stl
    stl/ig_interface/basic_types.stl stl/ig_interface/terrain_requests.stl stl/ig_interface/line_of_sight_requests.stl
    stl/ig_interface/request_manager.stl stl/ig_interface/airports.stl stl/ig_interface/celestial_sphere.stl
  NO_SCHEMA
  PUBLIC_SYMBOLS
)
