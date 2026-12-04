# ESP-IDF component. Host unit tests build the sources directly (see host_tests/).
if(ESP_PLATFORM)
    idf_component_register(SRCS "src/nmea.c" "src/geo.c" "src/immobilizer.c"
                                "src/tracker.c" "src/trk_commands.c"
                           INCLUDE_DIRS "include"
                           REQUIRES sms_cmd)
endif()
