# cmake/FindGecko.cmake
#
# The singing voice of a song (val:singer): Gecko, which is Geckospeach by Dan Brickley (https://danbri.org) ported to C++ in
# Downspout's Sam plugin. Only that part is built, as the target downspout_gecko: no SAM and no plugin framework.

set(VALIS_DOWNSPOUT_DIR "/home/danny/github/downspout" CACHE PATH "Path to the Downspout checkout (https://github.com/danja/downspout)")

if(NOT EXISTS "${VALIS_DOWNSPOUT_DIR}/plugins/sam/cmake/Gecko.cmake")
  message(FATAL_ERROR "VALIS_WITH_GECKO needs a Downspout checkout with plugins/sam/cmake/Gecko.cmake; "
                      "set VALIS_DOWNSPOUT_DIR (it is ${VALIS_DOWNSPOUT_DIR})")
endif()
include("${VALIS_DOWNSPOUT_DIR}/plugins/sam/cmake/Gecko.cmake")
