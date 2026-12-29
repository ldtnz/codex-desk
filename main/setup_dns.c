#include "esp_netif.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "setup_dns_packet.h"

/* Exists only during setup; the station interface is not connected to the home network. */
static void run(void *argument)
{
    esp_netif_t *ap = argument;
    esp_netif_ip_info_t info;
    if (esp_netif_get_ip_info(ap, &info) != ESP_OK) { vTaskDelete(NULL); return; }
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in local = { .sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = info.ip.addr };
    if (sock < 0 || bind(sock, (struct sockaddr *)&local, sizeof(local)) != 0) {
        if (sock >= 0) close(sock);
        vTaskDelete(NULL); return;
    }
    for (;;) {
        uint8_t packet[512];
        struct sockaddr_in peer;
        socklen_t peer_size = sizeof(peer);
        int length = recvfrom(sock, packet, sizeof(packet), 0, (struct sockaddr *)&peer, &peer_size);
        if (length <= 0) continue;
        size_t reply = setup_dns_reply(packet, length, sizeof(packet), (uint8_t *)&info.ip.addr);
        if (reply) sendto(sock, packet, reply, 0, (struct sockaddr *)&peer, peer_size);
    }
}

void setup_dns_start(esp_netif_t *ap)
{
    xTaskCreate(run, "setup_dns", 3072, ap, 3, NULL);
}
