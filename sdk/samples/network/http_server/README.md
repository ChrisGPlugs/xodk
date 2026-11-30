http_server
===========

![screenshot](screenshot.png)

A web server on the console. It starts the network (DHCP, or the dashboard's address), prints its address, mask and
gateway, and answers on port 80 with a page showing the console's time and a Restart link. One thread serves any number of
clients: `xodk::network::WaitForSockets` waits on the listener and every connection at once, so a slow client holds up
nobody. Needs a network cable; open the address in a browser on the same network.

**Controls:** none on the pad; asking for `/quit` (the Restart link) reboots the console.

Merges nxdk's [httpd](https://github.com/XboxDev/nxdk/tree/master/samples/httpd) (Matt Borgerson, 2016, after lwIP's
httpserver-netconn example) and [httpd_bsd](https://github.com/XboxDev/nxdk/tree/master/samples/httpd_bsd) (Lucas Eriksson,
2019) samples, with changes by Stefan Schmidt and Kosmas Raptis, rewritten on `xodk::network` in place of lwIP's netconn and
socket APIs. nxdk's samples are MIT, as nxdk (THIRD_PARTY.md); so is XODK's version.
