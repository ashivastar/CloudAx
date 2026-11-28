cmake_minimum_required(VERSION 3.25)
project(CloudAx VERSION 0.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
# Static CRT: CloudAx.exe runs without installing the Visual C++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Web panel (static export of ../web, built with `npm run build`) embedded as resources.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(WEB_OUT "${CMAKE_SOURCE_DIR}/../web/out")
file(GLOB_RECURSE WEB_FILES CONFIGURE_DEPENDS "${WEB_OUT}/*")
add_custom_command(
  OUTPUT "${CMAKE_BINARY_DIR}/webres.rc" "${CMAKE_BINARY_DIR}/webres.cpp"
  COMMAND Python3::Interpreter "${CMAKE_SOURCE_DIR}/tools/embed_web.py" "${WEB_OUT}" "${CMAKE_BINARY_DIR}"
  DEPENDS "${CMAKE_SOURCE_DIR}/tools/embed_web.py" ${WEB_FILES}
  COMMENT "Embedding web panel")

add_executable(CloudAx WIN32
  src/main.cpp
  src/core/App.cpp
  src/core/Config.cpp
  src/core/FileService.cpp
  src/core/Firewall.cpp
  src/core/Identity.cpp
  src/core/Json.cpp
  src/core/Remotes.cpp
  src/core/SysInfo.cpp
  src/core/Util.cpp
  src/net/Api.cpp
  src/net/Discovery.cpp
  src/net/HttpServer.cpp
  src/net/Remote.cpp
  src/net/Tls.cpp
  src/net/WebPanel.cpp
  src/net/Relay.cpp
  "${CMAKE_BINARY_DIR}/webres.cpp"
  "${CMAKE_BINARY_DIR}/webres.rc"
  src/ui/MainWindow.cpp
  src/ui/InputBox.cpp
  res/app.rc
  res/app.manifest
)

target_include_directories(CloudAx PRIVATE src)
target_compile_definitions(CloudAx PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_compile_options(CloudAx PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc /wd4100)
target_link_options(CloudAx PRIVATE $<$<CONFIG:Release>:/OPT:REF /OPT:ICF>)
set_property(TARGET CloudAx PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)

target_link_libraries(CloudAx PRIVATE
  d2d1 dwrite dwmapi ws2_32 iphlpapi ncrypt bcrypt crypt32 secur32 oleaut32 shell32 ole32 shlwapi user32 gdi32 advapi32)

# ---------------------------------------------------------------- installer
# CloudAx-Setup-<version>.exe: a per-user installer with CloudAx.exe embedded as a resource.
set(CLOUDAX_APP_EXE "${CMAKE_BINARY_DIR}/CloudAx.exe")
set(CLOUDAX_ICON "${CMAKE_SOURCE_DIR}/res/cloudax.ico")
configure_file(installer/setup.rc.in "${CMAKE_BINARY_DIR}/setup.rc" @ONLY)
set_source_files_properties("${CMAKE_BINARY_DIR}/setup.rc" PROPERTIES OBJECT_DEPENDS "${CLOUDAX_APP_EXE};${CLOUDAX_ICON}")

add_executable(CloudAxSetup WIN32
  installer/Setup.cpp
  "${CMAKE_BINARY_DIR}/setup.rc"
  installer/setup.manifest
)
add_dependencies(CloudAxSetup CloudAx)
set_target_properties(CloudAxSetup PROPERTIES OUTPUT_NAME "CloudAx-Setup-${PROJECT_VERSION}")
target_include_directories(CloudAxSetup PRIVATE installer)
target_compile_definitions(CloudAxSetup PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
target_compile_options(CloudAxSetup PRIVATE /W4 /permissive- /utf-8 /EHsc /wd4100)
set_property(TARGET CloudAxSetup PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
target_link_libraries(CloudAxSetup PRIVATE comctl32 ncrypt shell32 ole32 advapi32 user32)
