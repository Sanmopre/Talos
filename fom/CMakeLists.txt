# The RPR FOM 2.0 classes as C++: rpr.Aircraft and what it is made of. Also from the NETN FOM the weather (netn.Weather and its layers) and AIS, the reports of ships.
add_sen_package(
  TARGET rpr_fom
  DESCRIPTION "RPR FOM 2.0, and the weather and AIS of NETN"
  BASE_PATH ${CMAKE_CURRENT_LIST_DIR}
  HLA_FOM_DIRS rpr base netn ais
  HLA_MAPPINGS_FILE mapping.xml
  NO_SCHEMA
  PUBLIC_SYMBOLS
)
