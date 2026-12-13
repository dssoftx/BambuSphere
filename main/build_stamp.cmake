# Writes the build time (UTC epoch) into a tiny C file, rewritten every build
# so the on-screen label ("v1.8.4 13.12.26 22:41") has the real build time.
string(TIMESTAMP now "%s" UTC)
# The tag lets a firmware find the build time of the image in the other OTA
# slot (to name a rejected update); see build_info.cpp.
set(content "const char printsphere_build_tag[] = \"PSBUILD=${now};\";\n")
if(EXISTS "${OUT}")
  file(READ "${OUT}" old)
endif()
if(NOT "${old}" STREQUAL "${content}")
  file(WRITE "${OUT}" "${content}")
endif()
