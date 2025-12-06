idf_component_register(
    SRCS
        "esp_ot_router.c"
        "coap_relay.c"
        "router_monitor.c"
    INCLUDE_DIRS "."
    REQUIRES
        openthread
        nvs_flash
        esp_event
        esp_netif
)
