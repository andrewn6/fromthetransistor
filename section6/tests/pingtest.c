// pingtest.c - the net code against the sim's peer: answer an arp request
// and a ping. run with --net ping, the peer checks the replies
#include "../../section4/uart.h"
#include "../../section4/eth.h"
#include "../net.c"

int main() {
    net_init();
    while (net_handled < 2)
        net_poll();
    // this line takes far longer on the uart than the last frame on the wire
    uputs("pingtest: answered arp and ping\n");
    uflush();
    halt();
    return 0;
}
