# Turns the control page into a C++ byte array (no compiler has a size limit on those).
file(READ "${INPUT}" hex HEX)
string(REGEX REPLACE "([0-9a-f][0-9a-f])" "'\\\\x\\1'," bytes "${hex}")
file(WRITE "${OUTPUT}" "static const char WEB_PAGE[] = {${bytes}};\n")
