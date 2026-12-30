
set(GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/generated")

idf_component_register(
  SRCS
    src/CaptivePortalProvisioner.cpp
    src/NetworkProvisioningMgr.cpp 
    src/DnsServer.cpp 
    src/IntfSettings.cpp
    proto-c/intf_settings.pb-c.c
  INCLUDE_DIRS
    "include"
  PRIV_INCLUDE_DIRS
    "${GEN_DIR}"
    proto-c
  REQUIRES 
    BrilliantESPNetif
    BrilliantESPNvs
    BrilliantESPWifi
    BrilliantESPEventAwaitable
    BrilliantESPHttp
    network_provisioning
    protobuf-c
)

if (NOT CMAKE_BUILD_EARLY_EXPANSION)
  set(WEB_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/web")
  set(GZIP_SCRIPT "${CMAKE_CURRENT_SOURCE_DIR}/tools/scripts/embed_gzip.py")

  set(WEB_ASSETS
      provision.html
      provision.js
      style.css
  )

  set(GENERATED_HEADERS "")

  foreach(asset IN LISTS WEB_ASSETS)
      set(in_file "${WEB_SRC_DIR}/${asset}")
      set(out_header "${GEN_DIR}/${asset}.hpp")

      add_custom_command(
          OUTPUT "${out_header}"
          COMMAND "${PYTHON}" "${GZIP_SCRIPT}" "${in_file}" "${out_header}"
          DEPENDS "${in_file}" "${GZIP_SCRIPT}"
          COMMENT "Gzipping ${asset} -> ${asset}.hpp"
          VERBATIM
      )
      list(APPEND GENERATED_HEADERS "${out_header}")
  endforeach()

  add_custom_target(generate_web_headers DEPENDS ${GENERATED_HEADERS})
  add_dependencies(${COMPONENT_LIB} generate_web_headers)
endif()
