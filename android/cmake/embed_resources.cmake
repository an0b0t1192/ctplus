# Generates embedded_resources.h from the 16 PNG assets in resources/
# matching the IDB_PNG1..IDB_PNG16 definitions in resources/resource_data.rc.

set(RES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources")
set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${GEN_DIR}")
set(OUT_HEADER "${GEN_DIR}/embedded_resources.h")

set(RESOURCE_ENTRIES
    "101:skeld.png"
    "102:mira_hq.png"
    "103:polus.png"
    "104:airship.png"
    "105:vent_in.png"
    "106:vent_out.png"
    "107:kill.png"
    "108:report.png"
    "109:tick.png"
    "110:player.png"
    "111:cross.png"
    "112:dead_body.png"
    "113:play.png"
    "114:pause.png"
    "115:fungle.png"
    "116:player_visor.png"
    "117:logo.gif"
)

set(HEADER_CONTENT "#pragma once\n#include <cstddef>\n#include <cstdint>\n\n")
set(SWITCH_CASES "")

foreach(ENTRY ${RESOURCE_ENTRIES})
    string(REPLACE ":" ";" PARTS "${ENTRY}")
    list(GET PARTS 0 RES_ID)
    list(GET PARTS 1 RES_FILE)

    set(FULL_PATH "${RES_DIR}/${RES_FILE}")
    if(NOT EXISTS "${FULL_PATH}")
        message(FATAL_ERROR "Missing resource file: ${FULL_PATH}")
    endif()

    file(READ "${FULL_PATH}" HEX_DATA HEX)
    string(LENGTH "${HEX_DATA}" HEX_LEN)
    math(EXPR BYTE_LEN "${HEX_LEN} / 2")

    # Convert hex pairs into 0xNN,
    string(REGEX REPLACE "([0-9a-fA-F][0-9a-fA-F])" "0x\\1," C_BYTES "${HEX_DATA}")

    string(APPEND HEADER_CONTENT "static const unsigned char g_res_${RES_ID}[] = { ${C_BYTES} };\n")
    string(APPEND SWITCH_CASES "        case ${RES_ID}: if (outSize) *outSize = ${BYTE_LEN}; return g_res_${RES_ID};\n")
endforeach()

string(APPEND HEADER_CONTENT "\ninline const unsigned char* Android_GetEmbeddedResource(int32_t id, size_t* outSize) {\n")
string(APPEND HEADER_CONTENT "    switch (id) {\n")
string(APPEND HEADER_CONTENT "${SWITCH_CASES}")
string(APPEND HEADER_CONTENT "        default: if (outSize) *outSize = 0; return nullptr;\n")
string(APPEND HEADER_CONTENT "    }\n")
string(APPEND HEADER_CONTENT "}\n")

file(WRITE "${OUT_HEADER}" "${HEADER_CONTENT}")
message(STATUS "Generated embedded Android resources header: ${OUT_HEADER}")
