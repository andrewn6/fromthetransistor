#define NET_ARP 0x0806
#define NET_IP 0x0800 
#define NET_ICMP 1 
#define NET_MIN 60 
#define NET_IP_ADDR 0x0A000002 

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
  net_mac[0] = 0x02;
  net_mac[1] = 0;
  net_mac[2] = 0;
  net_mac[3] = 0;
  net_mac[4] = 0;
  net_mac[5] = 0x02;
  net_handled = 0;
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
