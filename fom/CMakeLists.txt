# The RPR FOM 2.0 classes as C++: rpr.Aircraft and what it is made of. Also the weather of the NETN FOM: netn.Weather and its layers.
add_sen_package(
  TARGET rpr_fom
  DESCRIPTION "RPR FOM 2.0 and the weather of NETN"
  BASE_PATH ${CMAKE_CURRENT_LIST_DIR}
  HLA_FOM_DIRS rpr base netn
  HLA_MAPPINGS_FILE mapping.xml
  NO_SCHEMA
  PUBLIC_SYMBOLS
)
