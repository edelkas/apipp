# Writes a file's bytes as a C++ array and its size (cmake -DINPUT=...
# -DOUTPUT=... -DNAME=... -P embed.cmake), for building data into the
# executable. With no INPUT (or a missing one) the array is empty.
if(INPUT AND EXISTS "${INPUT}")
    file(READ "${INPUT}" hex HEX)
    string(LENGTH "${hex}" length)
    math(EXPR size "${length} / 2")
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    # 32 bytes a line.
    string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],){32})" "\\1\n" bytes "${bytes}")
    get_filename_component(name "${INPUT}" NAME)
    set(from "Generated from ${name}")
else()
    set(size 0)
    set(bytes "0x00")
    set(from "Generated with no input (none was built in)")
endif()
file(WRITE "${OUTPUT}.tmp"
    "// ${from} by cmake/embed.cmake. Do not edit.\n"
    "extern const unsigned char ${NAME}[] = {\n${bytes}\n};\n"
    "extern const unsigned long ${NAME}_size = ${size}UL;\n")
file(COPY_FILE "${OUTPUT}.tmp" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.tmp")
