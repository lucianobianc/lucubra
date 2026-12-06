cmake_minimum_required(VERSION 3.20)
project(lucubra VERSION 0.2.0 LANGUAGES CXX)
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  set(CMAKE_INSTALL_PREFIX "$ENV{HOME}/.local" CACHE PATH "Installation prefix" FORCE)
endif()
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets)
find_package(PkgConfig REQUIRED)
set(LUCUBRA_PDF_BACKEND "mupdf" CACHE STRING "PDF backend (poppler or mupdf)")
set_property(CACHE LUCUBRA_PDF_BACKEND PROPERTY STRINGS poppler mupdf)
if(LUCUBRA_PDF_BACKEND STREQUAL "poppler")
  pkg_check_modules(Poppler REQUIRED IMPORTED_TARGET poppler-qt6)
  set(PDF_BACKEND_SOURCE src/document_poppler.cpp)
  set(PDF_BACKEND_LIBRARY PkgConfig::Poppler)
elseif(LUCUBRA_PDF_BACKEND STREQUAL "mupdf")
  find_path(MUPDF_INCLUDE_DIR NAMES mupdf/fitz.h REQUIRED)
  find_library(MUPDF_LIBRARY NAMES mupdf REQUIRED)
  set(PDF_BACKEND_SOURCE src/document_mupdf.cpp src/epub_outline.cpp)
  set(PDF_BACKEND_LIBRARY "${MUPDF_LIBRARY}")
  if(MUPDF_LIBRARY MATCHES "[.]a$" AND NOT MUPDF_LIBRARY MATCHES "[.]dll[.]a$")
    pkg_check_modules(MuPDF REQUIRED mupdf)
    set(PDF_BACKEND_LIBRARY ${MuPDF_STATIC_LDFLAGS})
    # Ubuntu 24.04 links MuPDF against the system HarfBuzz but omits it from mupdf.pc.
    pkg_check_modules(HarfBuzz QUIET harfbuzz)
    if(HarfBuzz_FOUND)
      list(APPEND PDF_BACKEND_LIBRARY ${HarfBuzz_LDFLAGS})
    endif()
  endif()
else()
  message(FATAL_ERROR "LUCUBRA_PDF_BACKEND must be poppler or mupdf")
endif()
message(STATUS "Lucubra PDF backend: ${LUCUBRA_PDF_BACKEND}")
add_library(reader_core
  src/document.cpp
  ${PDF_BACKEND_SOURCE}
  src/annotations.cpp
  src/page_renderer.cpp
  src/page_canvas.cpp
  src/document_view.cpp
  src/icons.cpp
  src/keymap.cpp
  src/prompt_bar.cpp
  src/link_hints.cpp
  src/reading_state.cpp
  src/reader_panels.cpp
  src/reader_window.cpp
  src/reader_commands.cpp
  src/reader_input.cpp
  src/reader_prompts.cpp
  src/reader_navigation.cpp
  src/reader_tools.cpp
  src/reader_files.cpp
  src/reader_help.cpp
  src/reader_popups.cpp
  src/reader_search.cpp
  src/tabbed_reader_window.cpp
)
target_include_directories(reader_core PUBLIC src)
target_link_libraries(reader_core PUBLIC Qt6::Widgets PRIVATE ${PDF_BACKEND_LIBRARY})
if(LUCUBRA_PDF_BACKEND STREQUAL "mupdf")
  target_include_directories(reader_core PRIVATE "${MUPDF_INCLUDE_DIR}")
endif()
target_compile_options(reader_core PRIVATE -Wall -Wextra -Wpedantic)
add_executable(lucubra src/main.cpp resources/lucubra.qrc)
target_compile_definitions(lucubra PRIVATE LUCUBRA_VERSION="${PROJECT_VERSION}")
target_link_libraries(lucubra PRIVATE reader_core)
include(CTest)
if(BUILD_TESTING)
  find_package(Qt6 REQUIRED COMPONENTS Test)
  add_executable(reader_tests tests/reader_tests.cpp)
  target_link_libraries(reader_tests PRIVATE reader_core Qt6::Test)
  add_test(NAME reader_tests COMMAND reader_tests)
  set_tests_properties(reader_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()
install(TARGETS lucubra RUNTIME DESTINATION bin)
if(UNIX)
  include(GNUInstallDirs)
  configure_file(doc/lucubra.1.in lucubra.1 @ONLY)
  install(FILES "${CMAKE_CURRENT_BINARY_DIR}/lucubra.1" DESTINATION "${CMAKE_INSTALL_MANDIR}/man1")
endif()
install(FILES resources/lucubra.svg DESTINATION share/icons/hicolor/scalable/apps)
install(FILES resources/lucubra.png DESTINATION share/icons/hicolor/128x128/apps)
set(LUCUBRA_MIME_TYPES "application/pdf;")
if(LUCUBRA_PDF_BACKEND STREQUAL "mupdf")
  string(APPEND LUCUBRA_MIME_TYPES "application/epub+zip;")
endif()
install(CODE "set(LUCUBRA_MIME_TYPES [==[${LUCUBRA_MIME_TYPES}]==])")
install(SCRIPT cmake/InstallDesktop.cmake)
install(FILES LICENSE DESTINATION share/doc/lucubra RENAME copyright)
if(LUCUBRA_PDF_BACKEND STREQUAL "mupdf")
  install(FILES LICENSES/AGPL-3.0.txt DESTINATION share/doc/lucubra/licenses)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  set(CPACK_GENERATOR DEB)
  set(CPACK_SET_DESTDIR ON)
  set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Lucubra maintainers")
  set(CPACK_DEBIAN_PACKAGE_SECTION graphics)
  set(CPACK_DEBIAN_PACKAGE_DESCRIPTION "Document reader with vi-style navigation and annotations")
  set(CPACK_DEBIAN_PACKAGE_DEPENDS "qt6-qpa-plugins")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  include(CPack)
endif()
