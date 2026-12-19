#define NET_ARP 0x0806
#define NET_IP 0x0800 
#define NET_ICMP 1 
#define NET_MIN 60 
#define NET_IP_ADDR 0x0A000002 
#define NET_UDP 17
#define NSOCK 4 
#define UDP_MAX 512 

int net_ip_id;
int udp_port[4];
int udp_ready[4];
int udp_len[4];
int udp_rip[4];
int udp_rport[4];
char udp_rmac[24];
char udp_buf[2048];

char net_mac[6];
char net_rx[1536];
char net_tx[1536];
int net_handled;

int get16(char *p) {
  return (p[0] << 8) | p[1];
}

void put16(char *p, int v) {
  p[0] = (v >> 8) & 0xFF;
  p[1] = v & 0xFF;
}

int get32(char *p) {
  return (get16(p) << 16) | get16(p + 2);
}

void put32(char *p, int v) {
  put16(p, (v >> 16) & 0xFFFF);
  put16(p + 2, v & 0xFFFF);
}

void net_copy(char *dst, char *src, int n) {
  int i;
  for (i = 0; i < n; i++)
    dst[i] = src[i];
}

int net_csum(char *p, int len) {
  int sum = 0;
  int i;
  for (i = 0; i + 1 < len; i += 2)
      sum += get16(p + i);
  if (len & 1)
    sum += p[len - 1] << 8;
  while (sum >> 16)
    sum = (sum & 0xFFFF) + (sum >> 16);
  return ~sum & 0xFFFF;
}

void net_init() {
  int s;
  net_mac[0] = 0x02;
  net_mac[1] = 0;
  net_mac[2] = 0;
  net_mac[3] = 0;
  net_mac[4] = 0;
  net_mac[5] = 0x02;
  net_handled = 0;
  for (s = 0; s < NSOCK; s++)
    udp_port[s] = 0;
}

// send net_tx. eth_send waits for the previous frame to finish first
void net_send(int len) {
  while (len < NET_MIN) {
    net_tx[len] = 0;
    len++;
  }
  eth_send(net_tx, len);
}

int net_recv() {
  int *status = (int *)ETH_STATUS;
  if (!(*status & ETH_ST_RXREADY))
      return 0;
  return eth_recv(net_rx, 1536);
}

void net_eth_reply(int type) {
  net_copy(net_tx, net_rx + 6, 6);
  net_copy(net_tx + 6, net_mac, 6);
  put16(net_tx + 12, type);
}

// eth + ip header in front of payload already at net_tx
void net_ip_send(char *mac, int rip, int proto, int len) {
  char *ip = net_tx + 14;
  net_copy(net_tx, mac, 6);
  net_copy(net_tx + 6, net_mac, 6);
  put16(net_tx + 12, NET_IP);
  ip[0] = 0x45;
  ip[1] = 0;
  put16(ip + 2, 20 + len);
  put16(ip + 4, net_ip_id);
  net_ip_id++;
  put16(ip + 6, 0);
  put32(ip + 12, NET_IP_ADDR);
  put32(ip + 16, rip);
  put16(ip + 10, net_csum(ip, 20));
  net_send(14 + 20 + len);
}

void net_arp() {
  char *a = net_rx + 14;
  char *r = net_tx + 14;
  if (get16(a + 6) != 1 || get32(a + 24) != NET_IP_ADDR)
      return;
  net_eth_reply(NET_ARP);
  net_copy(r, a, 6);
  put16(r + 6, 2);
  net_copy(r + 8, net_mac, 6);
  put32(r + 14, NET_IP_ADDR);
  net_copy(r + 18, a + 8, 10);
  net_send(14 + 28);
  net_handled++;
}

// udp checksum covers a 12 byte header (source ip, destination ip)
int udp_csum(char *u, int src, int dst, int len) {
  char *ph = u - 12;
  put32(ph, src);
  put32(ph + 4, dst);
  ph[8] = 0;
  ph[9] = NET_UDP;
  put16(ph + 10, len);
  return net_csum(ph, 12 + len);
}

int udp_open(int port) {
  int s;
  if (port <= 0 || port > 0xFFFF)
    return -1;
  for (s = 0; s < NSOCK; s++)
    if (udp_port[s] == port)
      return -1;
  for (s = 0; s < NSOCK; s++) {
    if (udp_port[s] == 0) {
      udp_port[s] = port;
      udp_ready[s] = 0;
      udp_rip[s] = 0;
      return s;
    }
  }
  return -1;
}

void udp_close(int s) {
  udp_port[s] = 0;
  udp_ready[s] = 0;
}

void net_udp(char *ip, int hlen, int total) {
  char *u = ip + hlen;
  int ulen = get16(u + 4);
  int src = get32(ip + 12);
  int port = get16(u + 2);
  int s;
  int n;
  if (ulen < 8 || ulen > total - hlen)
    return;
  for (s = 0; s < NSOCK; s++)
    if (udp_port[s] == port)
      break;
  if (s == NSOCK || udp_ready[s])
    return;
  if (get16(u + 6) != 0 && udp_csum(u, src, NET_IP_ADDR, ulen) != 0)
    return;
  n = ulen - 8;
  if (n > UDP_MAX)
    n = UDP_MAX;
  net_copy(udp_buf + s * UDP_MAX, u + 8, n);
  udp_len[s] = n;
  udp_rip[s] = src;
  udp_rport[s] = get16(u);
  net_copy(udp_rmac + s * 6, net_rx + 6, 6);
  udp_ready[s] = 1;
}

int udp_recv(int s, char *buf, int len) {
  if (!udp_ready[s])
    return -1;
  if (len > udp_len[s])
    len = udp_len[s];
  net_copy(buf, udp_buf + s * UDP_MAX, len);
  udp_ready[s] = 0;
  return len;
}

int udp_send(int s, char *buf, int len) {
  char *u = net_tx + 34;
  int c;
  if (udp_rip[s] == 0 || len < 0 || len > UDP_MAX)
    return -1;
  put16(u, udp_port[s]);
  put16(u + 2, udp_rport[s]);
  put16(u + 4, 8 + len);
  put16(u + 6, 0);
  net_copy(u + 8, buf, len);
  c = udp_csum(u, NET_IP_ADDR, udp_rip[s], 8 + len);
  if (c == 0)
    c = 0xFFFF;
  put16(u + 6, c);
  net_ip_send(udp_rmac + s * 6, udp_rip[s], NET_UDP, 8 + len);
  return len;
}

// ip: version & header length, 2, 8 ttl, protocol 9
void net_ip() {
  char *ip = net_rx + 14;
  int hlen = (ip[0] & 15) * 4;
  int total = get16(ip + 2);
  char *icmp = ip + hlen;
  char *rip = net_tx + 14;
  char *ricmp = rip + hlen;
  if ((ip[0] >> 4) != 4 || total > 1500 || get32(ip + 16) != NET_IP_ADDR)
    return;
  if (ip[9] == NET_UDP) {
    net_udp(ip, hlen, total);
    return;
  }
  if (ip[9] != NET_ICMP || icmp[0] != 8)
    return;
  net_eth_reply(NET_IP);
  net_copy(rip, ip, total);
  put32(rip + 12, NET_IP_ADDR);
  net_copy(rip + 16, ip + 12, 4);
  rip[8] = 64;
  put16(rip + 10, 0);
  put16(rip + 10, net_csum(rip, hlen));
  ricmp[0] = 0;
  put16(ricmp + 2, 0);
  put16(ricmp + 2, net_csum(ricmp, total - hlen));
  net_send(14 + total);
  net_handled++;
}

void net_poll() {
  int len = net_recv();
  if (len < 14 + 4)
    return;
  if (get16(net_rx + 12) == NET_ARP)
    net_arp();
  else if (get16(net_rx + 12) == NET_IP)
    net_ip();
}
