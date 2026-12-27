# Writes the build's time (UTC) for `apipp version` (cmake -DOUTPUT=...
# -P build_time.cmake); run at every build.
string(TIMESTAMP now "%Y-%m-%d %H:%M:%S UTC" UTC)
file(WRITE "${OUTPUT}" "// Written by cmake/build_time.cmake at each build. Do not edit.\n"
    "extern const char* const apipp_build_time = \"${now}\";\n")
