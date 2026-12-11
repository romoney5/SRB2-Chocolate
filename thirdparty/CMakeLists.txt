
include("Ccache.cmake")

if(NOT "${SRB2_CONFIG_SYSTEM_LIBRARIES}" AND SRB2_CONFIG_ENABLE_WEBM_MOVIES)
	add_subdirectory(libwebm)
endif()
