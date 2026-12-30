# Ships and ground vehicles, their crews and the traffic at sea. Like the flight library it knows nothing about sen.
add_library(surface STATIC
  src/ais.cpp
  src/coast.cpp
  src/ground.cpp
  src/model.cpp
  src/sea.cpp
  src/traffic.cpp
  src/unit.cpp
  src/vehicle.cpp
  src/vessel.cpp
  src/watch.cpp
)
target_include_directories(surface PUBLIC include)
target_link_libraries(surface PUBLIC flight PRIVATE libJSBSim) # JSBSim reads the model files
target_compile_features(surface PUBLIC cxx_std_17)
set_target_properties(surface PROPERTIES POSITION_INDEPENDENT_CODE ON)
