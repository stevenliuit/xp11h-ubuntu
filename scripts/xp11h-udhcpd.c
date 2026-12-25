// SPDX-License-Identifier: GPL-2.0
/*
 * Tiny DHCP server for the XP11H bring-up initramfs.
 *
 * The tablet's only port is USB Type-C; the mainline kernel exposes an RNDIS
 * gadget on usb0.  This answers DHCPDISCOVER/DHCPREQUEST on usb0 so a Windows
 * host automatically gets 10.42.66.100/24 (router/DNS 10.42.66.66) even while
 * still inside the initramfs, before the Ubuntu systemd-networkd DHCP server
 * takes over.  Static aarch64 build, no dependencies.
 *
 * Usage: xp11h-udhcpd usb0
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#define SERVER_IP   "10.42.66.66"
#define LEASE_IP    "10.42.66.100"
#define NETMASK     "255.255.255.0"
#define LEASE_SECS  3600

struct dhcp_pkt {
	uint8_t op, htype, hlen, hops;
	uint32_t xid;
	uint16_t secs, flags;
	uint8_t ciaddr[4], yiaddr[4], siaddr[4], giaddr[4];
	uint8_t chaddr[16];
	uint8_t sname[64];
	uint8_t file[128];
	uint8_t magic[4];
	uint8_t options[308];
} __attribute__((packed));

static uint8_t *put_opt(uint8_t *p, uint8_t code, uint8_t len, const void *data)
{
	*p++ = code;
	*p++ = len;
	memcpy(p, data, len);
	return p + len;
}

static int build_reply(const struct dhcp_pkt *req, uint8_t msg_type,
		       struct dhcp_pkt *rep, size_t *rep_len)
{
	uint8_t *o = rep->options;
	uint32_t lease = htonl(LEASE_SECS);
	uint32_t t1 = htonl(LEASE_SECS / 2);
	uint32_t t2 = htonl(LEASE_SECS * 7 / 8);
	struct in_addr ip, mask, router;

	memset(rep, 0, sizeof(*rep));
	rep->op = 2; /* BOOTREPLY */
	rep->htype = 1;
	rep->hlen = 6;
	rep->xid = req->xid;
	rep->flags = req->flags | htons(0x8000); /* broadcast reply */
	rep->giaddr[0] = 0;
	inet_pton(AF_INET, LEASE_IP, &ip);
	inet_pton(AF_INET, SERVER_IP, &router);
	inet_pton(AF_INET, NETMASK, &mask);
	memcpy(rep->yiaddr, &ip, 4);
	memcpy(rep->siaddr, &router, 4);
	memcpy(rep->chaddr, req->chaddr, 16);
	memcpy(rep->sname, "xp11h", 6);
	rep->magic[0] = 99; rep->magic[1] = 130; rep->magic[2] = 83; rep->magic[3] = 99;

	o = put_opt(o, 53, 1, &msg_type);
	o = put_opt(o, 54, 4, &router);   /* server identifier */
	o = put_opt(o, 51, 4, &lease);
	o = put_opt(o, 1, 4, &mask);
	o = put_opt(o, 3, 4, &router);    /* default gateway */
	o = put_opt(o, 6, 4, &router);    /* DNS */
	o = put_opt(o, 58, 4, &t1);
	o = put_opt(o, 59, 4, &t2);
	*o++ = 255;
	*rep_len = (size_t)(o - (uint8_t *)rep);
	return 0;
}

static int find_msg_type(const struct dhcp_pkt *p)
{
	const uint8_t *o = p->options;
	const uint8_t *end = (const uint8_t *)p + sizeof(*p);
	if (p->magic[0] != 99 || p->magic[1] != 130 ||
	    p->magic[2] != 83 || p->magic[3] != 99)
		return -1;
	while (o < end && *o != 255) {
		uint8_t code = *o++;
		uint8_t len;
		if (code == 0)
			continue;
		if (o >= end) break;
		len = *o++;
		if (o + len > end) break;
		if (code == 53 && len == 1)
			return *o;
		o += len;
	}
	return -1;
}

int main(int argc, char **argv)
{
	const char *ifname = argc > 1 ? argv[1] : "usb0";
	int fd, one = 1;
	struct sockaddr_in bind_addr, bcast;
	struct dhcp_pkt req, rep;
	size_t rep_len;

	fd = socket(AF_INET, SOCK_DGRAM, 0);
	if (fd < 0) { perror("socket"); return 1; }
	setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
	setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof(one));
	setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, ifname, strlen(ifname));

	memset(&bind_addr, 0, sizeof(bind_addr));
	bind_addr.sin_family = AF_INET;
	bind_addr.sin_port = htons(67);
	bind_addr.sin_addr.s_addr = htonl(INADDR_ANY);
	if (bind(fd, (struct sockaddr *)&bind_addr, sizeof(bind_addr)) < 0) {
		perror("bind");
		return 1;
	}
	memset(&bcast, 0, sizeof(bcast));
	bcast.sin_family = AF_INET;
	bcast.sin_port = htons(68);
	bcast.sin_addr.s_addr = htonl(INADDR_BROADCAST);

	for (;;) {
		ssize_t n = recv(fd, &req, sizeof(req), 0);
		int type;
		if (n < 240)
			continue;
		if (req.op != 1)
			continue;
		type = find_msg_type(&req);
		if (type == 1) {          /* DHCPDISCOVER -> OFFER */
			build_reply(&req, 2, &rep, &rep_len);
			sendto(fd, &rep, rep_len, 0, (struct sockaddr *)&bcast, sizeof(bcast));
		} else if (type == 3) {   /* DHCPREQUEST -> ACK */
			build_reply(&req, 5, &rep, &rep_len);
			sendto(fd, &rep, rep_len, 0, (struct sockaddr *)&bcast, sizeof(bcast));
		}
	}
}
