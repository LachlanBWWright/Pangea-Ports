option(PANGEA_ENABLE_ENEMY_LIMITS "Enforce legacy enemy population performance limits" OFF)
add_compile_definitions(PANGEA_ENABLE_ENEMY_LIMITS=$<BOOL:${PANGEA_ENABLE_ENEMY_LIMITS}>)
