# The RPR FOM 2.0 classes as C++: rpr.Aircraft and what it is made of. Also what is used of the NETN FOM: the weather, aircraft with a UUID, and the
# orders and handovers, which programs send each other through a federation.Participant.
add_sen_package(
  TARGET rpr_fom
  DESCRIPTION "RPR FOM 2.0 and parts of NETN"
  BASE_PATH ${CMAKE_CURRENT_LIST_DIR}
  HLA_FOM_DIRS rpr base netn federation
  HLA_MAPPINGS_FILE mapping.xml
  NO_SCHEMA
  PUBLIC_SYMBOLS
)
