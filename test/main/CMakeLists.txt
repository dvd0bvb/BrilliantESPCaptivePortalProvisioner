idf_component_register(
  SRCS
    main.cpp
  REQUIRES 
    BrilliantESPCaptivePortalProvisioner
  PRIV_REQUIRES
    unity
  PRIV_INCLUDE_DIRS
    "../../src"
  # WHOLE_ARCHIVE
)

nvs_create_partition_image(nvs 
  ${CMAKE_CURRENT_SOURCE_DIR}/app_config.csv 
  FLASH_IN_PROJECT)
