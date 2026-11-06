# Embedded WASM data and native post-link copies must follow script edits.
file(GLOB_RECURSE PANGEA_SCRIPT_DATA CONFIGURE_DEPENDS "${GAME_DATADIR}/Scripts/*")
set_property(TARGET ${GAME_TARGET} APPEND PROPERTY LINK_DEPENDS ${PANGEA_SCRIPT_DATA})
