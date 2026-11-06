# OpenBeatz skins: the shared theme header (OBZSkin.h), its fonts and the OpenBeatz logo, built in as binary data.
# Include after JUCE is available, then:  obz_use_skin(<target>)
if(NOT TARGET obz_skin_fonts)
    file(GLOB OBZ_SKIN_FONT_FILES "${CMAKE_CURRENT_LIST_DIR}/fonts/*.ttf" "${CMAKE_CURRENT_LIST_DIR}/brand/*.png")
    juce_add_binary_data(obz_skin_fonts NAMESPACE OBZFonts HEADER_NAME OBZFonts.h SOURCES ${OBZ_SKIN_FONT_FILES})
    set_target_properties(obz_skin_fonts PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()
set(OBZ_SKIN_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(obz_use_skin target)
    target_include_directories(${target} PRIVATE "${OBZ_SKIN_DIR}")
    target_link_libraries(${target} PRIVATE obz_skin_fonts)
endfunction()
