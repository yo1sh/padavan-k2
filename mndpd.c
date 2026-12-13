#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/sysinfo.h>
#include <net/if.h>

static int add_tlv(uint8_t *buf, int off, uint16_t type, const void *val, uint16_t len) {
    uint16_t t = htons(type), l = htons(len);
    memcpy(buf + off, &t, 2);
    memcpy(buf + off + 2, &l, 2);
    memcpy(buf + off + 4, val, len);
    return off + 4 + len;
}

int main(int argc, char **argv) {
    const char *ifname = (argc > 1) ? argv[1] : "br0";
    const char *identity = (argc > 2) ? argv[2] : "K2-PSG1218";
    const char *board = (argc > 3) ? argv[3] : "PSG1218";
    const char *version = "Padavan-MT7620A";
    const char *platform = "Phicomm-K2";

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) return 1;

    int bcast = 1;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &bcast, sizeof(bcast));
    setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, ifname, strlen(ifname));

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    strncpy(ifr.ifr_name, ifname, IFNAMSIZ - 1);
    uint8_t mac[6] = {0};
    if (ioctl(fd, SIOCGIFHWADDR, &ifr) == 0)
        memcpy(mac, ifr.ifr_hwaddr.sa_data, 6);

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(5678);
    dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);

    uint16_t seq = 1;
    while (1) {
        uint8_t pkt[512];
        int off = 0;
        pkt[off++] = 0; pkt[off++] = 0;
        pkt[off++] = (seq >> 8) & 0xFF;
        pkt[off++] = seq & 0xFF;
        seq++;

        struct sysinfo si;
        uint32_t up = (sysinfo(&si) == 0) ? (uint32_t)si.uptime : 0;

        off = add_tlv(pkt, off, 1, mac, 6);
        off = add_tlv(pkt, off, 5, identity, strlen(identity));
        off = add_tlv(pkt, off, 7, version, strlen(version));
        off = add_tlv(pkt, off, 8, platform, strlen(platform));
        off = add_tlv(pkt, off, 10, &up, 4);
        off = add_tlv(pkt, off, 12, board, strlen(board));
        off = add_tlv(pkt, off, 16, ifname, strlen(ifname));

        sendto(fd, pkt, off, 0, (struct sockaddr *)&dst, sizeof(dst));
        sleep(30);
    }
    return 0;
}
