# Pomme asks for SDL3 even when the game already builds it as a subdirectory.
if(TARGET SDL3::SDL3)
	set(SDL3_FOUND TRUE)
else()
	find_package(SDL3 CONFIG REQUIRED)
endif()
