#define NET_ARP 0x0806
#define NET_IP 0x0800 
#define NET_ICMP 1 
#define NET_MIN 60 
#define NET_IP_ADDR 0x0A000002 
#define NET_UDP 17
#define NSOCK 4 
#define UDP_MAX 512 

#define NET_TCP 6
#define TCP_FIN 1 
#define TCP_SYN 2 
#define TCP_RST 4 
#define TCP_PSH 8
#define TCP_CLOSING 6
#define TCP_ACK 16

#define TCP_CLOSED 0 
#define TCP_LISTEN 1 
#define TCP_SYN_RCVD 2 
#define TCP_ESTAB 3 
#define TCP_FIN_WAIT1 4 
#define TCP_FIN_WAIT2 5
#define TCP_CLOSE_WAIT 7
#define TCP_LAST_ACK 8
#define TCP_SYN_SENT 9
#define TCP_ARP 10


#define TCP_MSS 512
#define TCP_RXMAX 1024 
#define TCP_RTO 20 
#define TCP_TRIES 8
#define TCP_ISS 1000

int tcp_eport;
int tcp_state;
int tcp_port;
int tcp_rip;
int tcp_rport;
char tcp_rmac[6];
int tcp_snd_nxt;
int tcp_rcv_nxt;
char tcp_rx[1024];
int tcp_rx_len;

char tcp_tx[512];
int tcp_tx_len;
int tcp_tx_flags;
int tcp_tx_seq;
int tcp_tx_busy;
int tcp_tx_timer;
int tcp_tx_tries;
int tcp_fin_pending;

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
  tcp_state = TCP_CLOSED;
  tcp_eport = 49152;
  net_mac[0] = 0x02;
  net_mac[1] = 0;
  net_mac[2] = 0;
  net_mac[3] = 0;
  net_mac[4] = 0;
  net_mac[5] = 0x02;
  net_handled = 0;
  for (s = 0; s < NSOCK; s++)
    udp_port[s] = 0;
  tcp_state = TCP_CLOSED;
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
  ip[8] = 64;
  ip[9] = proto;
  put16(ip + 10, 0);
  put32(ip + 12, NET_IP_ADDR);
  put32(ip + 16, rip);
  put16(ip + 10, net_csum(ip, 20));
  net_send(14 + 20 + len);
}

void net_arp() {
  char *a = net_rx + 14;
  char *r = net_tx + 14;
  if (get16(a + 6) == 2 && get32(a + 24) == NET_IP_ADDR) {
    tcp_arp_reply(get32(a + 14), a + 8);
    return;
  }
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

void net_arp_request(int ip) {
  char *r = net_tx + 14;
  int k;
  for (k = 0; k < 6; k++)
    net_tx[k] = 0xFF;
  net_copy(net_tx + 6, net_mac, 6);
  put16(net_tx + 12, NET_ARP);
  put16(r, 1);
  put16(r + 2, NET_IP);
  r[4] = 6;
  r[5] = 4;
  put16(r + 6, 1);
  net_copy(r + 8, net_mac, 6);
  put32(r + 14, NET_IP_ADDR);
  for (k = 18; k < 24; k++)
    r[k] = 0;
  put32(r + 24, ip);
  net_send(14 + 28);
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

int tcp_csum(char *t, int src, int dst, int len) {
  char *ph = t - 12;
  put32(ph, src);
  put32(ph + 4, dst);
  ph[8] = 0;
  ph[9] = NET_TCP;
  put16(ph + 10, len);
  return net_csum(ph, 12 + len);
}

void tcp_out(int flags, int seq, char *data, int len) {
  char *t = net_tx + 34;
  put16(t, tcp_port);
  put16(t + 2, tcp_rport);
  put32(t + 4, seq);
  put32(t + 8, tcp_rcv_nxt);
  t[12] = 5 << 4;
  t[13] = flags;
  put16(t + 14, TCP_RXMAX - tcp_rx_len);
  put16(t + 16, 0);
  put16(t + 18, 0);
  net_copy(t + 20, data, len);
  put16(t + 16, tcp_csum(t, NET_IP_ADDR, tcp_rip, 20 + len));
  net_ip_send(tcp_rmac, tcp_rip, NET_TCP, 20 + len);
}

void tcp_queue(int flags, char *data, int len) {
  net_copy(tcp_tx, data, len);
  tcp_tx_len = len;
  tcp_tx_flags = flags;
  tcp_tx_seq = tcp_snd_nxt;
  tcp_snd_nxt = tcp_snd_nxt + len;
  if (flags & (TCP_SYN | TCP_FIN))
    tcp_snd_nxt = tcp_snd_nxt + 1; 
  tcp_tx_busy = 1;
  tcp_tx_timer = TCP_RTO;
  tcp_tx_tries = 0;
  tcp_out(flags, tcp_tx_seq, tcp_tx, len);
}

void tcp_fin() {
  tcp_fin_pending = 0;
  if (tcp_state == TCP_ESTAB)
    tcp_state = TCP_FIN_WAIT1;
  else if (tcp_state == TCP_CLOSE_WAIT)
    tcp_state = TCP_LAST_ACK;
  else
    return;
  tcp_queue(TCP_FIN | TCP_ACK, 0, 0);
}

int tcp_listen(int port) {
  if (tcp_state != TCP_CLOSED || port <= 0 || port > 0xFFFF)
    return -1;
  tcp_port = port;
  tcp_rx_len = 0;
  tcp_tx_busy = 0;
  tcp_fin_pending = 0;
  tcp_state = TCP_LISTEN;
  return 0;
}

int tcp_connect(int ip, int port) {
  if (tcp_state != TCP_CLOSED || port <= 0 || port > 0xFFFF)
    return -1;
  tcp_port = tcp_eport;
  tcp_eport = tcp_eport + 1;
  if (tcp_eport > 65535)
    tcp_eport = 49152;
  tcp_rip = ip;
  tcp_rport = port;
  tcp_rcv_nxt = 0;
  tcp_rx_len = 0;
  tcp_tx_busy = 0;
  tcp_fin_pending = 0;
  tcp_tx_timer = TCP_RTO;
  tcp_tx_tries = 0;
  tcp_state = TCP_ARP;
  net_arp_request(ip);
  return 0;
}

void tcp_arp_reply(int ip, char *mac) {
  if (tcp_state != TCP_ARP || ip != tcp_rip)
    return;
  net_copy(tcp_rmac, mac, 6);
  tcp_snd_nxt = TCP_ISS;
  tcp_state = TCP_SYN_SENT;
  tcp_queue(TCP_SYN, 0, 0);
}


void tcp_close() {
  if (tcp_state == TCP_LISTEN || tcp_state == TCP_SYN_RCVD
      || tcp_state == TCP_ARP || tcp_state == TCP_SYN_SENT) {
    tcp_tx_busy = 0;
    tcp_state = TCP_CLOSED;
  } else if (tcp_tx_busy) {
    tcp_fin_pending = 1;
  } else {
    tcp_fin();
  }
}

int tcp_eof() {
  return tcp_state == TCP_CLOSE_WAIT || tcp_state == TCP_LAST_ACK
    || tcp_state == TCP_CLOSING || tcp_state == TCP_CLOSED;
}

int tcp_recv(char *buf, int len) {
  int i;
  int full = tcp_rx_len == TCP_RXMAX;
  if (len > tcp_rx_len)
    len = tcp_rx_len;
  net_copy(buf, tcp_rx, len);
  for (i = len; i < tcp_rx_len; i++)
    tcp_rx[i - len] = tcp_rx[i];
  tcp_rx_len = tcp_rx_len - len;
  if (full && len > 0)
    tcp_out(TCP_ACK, tcp_snd_nxt, 0, 0);
  return len;
}

int tcp_send(char *buf, int len) {
  if (tcp_state != TCP_ESTAB && tcp_state != TCP_CLOSE_WAIT)
    return -1;
  if (len < 0)
    return -1;
  if (len == 0)
    return 0;
  if (len > TCP_MSS)
    len = TCP_MSS;
  tcp_queue(TCP_ACK | TCP_PSH, buf, len);
  return len;
}

void tcp_timer() {
  if (tcp_state == TCP_ARP) {
    tcp_tx_timer = tcp_tx_timer - 1;
    if (tcp_tx_timer > 0)
      return;
    tcp_tx_tries = tcp_tx_tries + 1;
    if (tcp_tx_tries > TCP_TRIES) {
      tcp_state = TCP_CLOSED;
      return;
    }
    tcp_tx_timer = TCP_RTO;
    net_arp_request(tcp_rip);
    return;
  }
  if (!tcp_tx_busy)
    return;
  tcp_tx_timer = tcp_tx_timer - 1;
  if (tcp_tx_timer > 0)
    return;
  tcp_tx_tries = tcp_tx_tries + 1; 
  if (tcp_tx_tries > TCP_TRIES) {
    tcp_tx_busy = 0;
    if (tcp_state == TCP_SYN_RCVD)
      tcp_state = TCP_LISTEN;
    else 
      tcp_state = TCP_CLOSED;
    return;
  }
  tcp_tx_timer = TCP_RTO;
  tcp_out(tcp_tx_flags, tcp_tx_seq, tcp_tx, tcp_tx_len);
}

void net_tcp(char *ip, int hlen, int total) {
  char *t = ip + hlen;
  int len = total - hlen;
  int src = get32(ip + 12);
  int thlen;
  int flags;
  int seq;
  int ack;
  int n;
  int fin;
  if (len < 20 || tcp_state == TCP_CLOSED || get16(t + 2) != tcp_port)
    return;
  thlen = (t[12] >> 4) * 4;
  if (thlen < 20 || thlen > len)
    return;
  if (tcp_csum(t, src, NET_IP_ADDR, len) != 0)
    return;
  flags = t[13];
  seq = get32(t + 4);
  ack = get32(t + 8);
  n = len - thlen;

  if (tcp_state == TCP_LISTEN) {
    if ((flags & TCP_SYN) == 0 || (flags & (TCP_ACK | TCP_RST)) != 0)
      return;
    tcp_rip = src;
    tcp_rport = get16(t);
    net_copy(tcp_rmac, net_rx + 6, 6);
    tcp_rcv_nxt = seq + 1;
    tcp_snd_nxt = TCP_ISS;
    tcp_state = TCP_SYN_RCVD;
    tcp_queue(TCP_SYN | TCP_ACK, 0, 0);
    return;
  }

  if (src != tcp_rip || get16(t) != tcp_rport)
    return;
  if (flags & TCP_RST) {
    tcp_tx_busy = 0;
    tcp_state = TCP_CLOSED;
    return;
  }

  if (tcp_state == TCP_SYN_SENT) {
    if ((flags & (TCP_SYN | TCP_ACK)) != (TCP_SYN | TCP_ACK) || ack != tcp_snd_nxt)
        return;
    tcp_tx_busy = 0;
    tcp_rcv_nxt = seq + 1;
    tcp_state = TCP_ESTAB;
    tcp_out(TCP_ACK, tcp_snd_nxt, 0, 0);
    return;
  }

  if ((flags & TCP_ACK) && tcp_tx_busy && ack == tcp_snd_nxt) {
    tcp_tx_busy = 0;
    if (tcp_state == TCP_SYN_RCVD)
      tcp_state = TCP_ESTAB;
    else if (tcp_state == TCP_FIN_WAIT1)
      tcp_state = TCP_FIN_WAIT2;
    else if (tcp_state == TCP_CLOSING || tcp_state == TCP_LAST_ACK) {
      tcp_state = TCP_CLOSED;
      return;
    }
    if (tcp_fin_pending)
      tcp_fin();
  }

  if (seq != tcp_rcv_nxt) {
    if (tcp_state != TCP_SYN_RCVD && (n > 0 || (flags & (TCP_SYN | TCP_FIN))))
      tcp_out(TCP_ACK, tcp_snd_nxt, 0, 0);
    return;
  }

  fin = flags & TCP_FIN;
  if (tcp_state != TCP_ESTAB && tcp_state != TCP_FIN_WAIT1 && tcp_state != TCP_FIN_WAIT2) {
    n = 0;
    fin = 0;
  }
  if (n > TCP_RXMAX - tcp_rx_len) {
    n = TCP_RXMAX - tcp_rx_len;
    fin = 0;
  }
  net_copy(tcp_rx + tcp_rx_len, t + thlen, n);
  tcp_rx_len = tcp_rx_len + n;
  tcp_rcv_nxt = tcp_rcv_nxt + n;
  if (fin) {
    tcp_rcv_nxt = tcp_rcv_nxt + 1;
    if (tcp_state == TCP_ESTAB) 
      tcp_state = TCP_CLOSE_WAIT;
    else if (tcp_state == TCP_FIN_WAIT1) 
      tcp_state = TCP_CLOSING;
    else 
      tcp_state = TCP_CLOSED;
  }
  if (n > 0 || fin)
    tcp_out(TCP_ACK, tcp_snd_nxt, 0, 0);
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
  if (ip[9] == NET_TCP) {
    net_tcp(ip, hlen, total);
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
