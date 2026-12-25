idf_component_register(
  SRCS
    "main.c"
    "app_state.c"
    "base_detect.c"
    "home_clock.c"
    "idle_screen.c"
    "weather.c"
    "geo.c"
    "sensors.c"
    "ir_remote.c"
    "battery.c"
    "usb_host.c"
    "usb_camera.c"
    "nettools.c"
    "notify.c"
    "ui_menu.c"
    "ui_theme.c"
    "ui_icons.c"
    "evil_tools.c"
    "ble_scan.c"
    "tv_player.c"
    "wifi_setup.c"
    "user_settings.c"
    "setup_screen.c"
    "voice_assistant.c"
    "audio_out.c"
    "mp3_player.c"
    "radio.c"
    "mp3_stream.cpp"
    "web_file_server.c"
  INCLUDE_DIRS "."
  REQUIRES esp-box-3 nvs_flash esp_wifi esp_event esp_netif esp_http_client esp_http_server
           cjson esp_timer driver fatfs sdmmc mdns usb bt lwip spi_flash
           esp_driver_gpio esp_driver_rmt esp_driver_i2c esp_adc button esp_codec_dev lvgl mbedtls
           esphome__micro-mp3
)
