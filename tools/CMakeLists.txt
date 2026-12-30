#
# Argus - The Code Map
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#


add_executable(argus argus.cpp)
target_link_libraries(argus PRIVATE argus_lib argus_warnings)
install(TARGETS argus RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
