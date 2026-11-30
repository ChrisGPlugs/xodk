https_client
============

![screenshot](screenshot.png)

A page fetched over HTTPS:
- loads Mozilla's certificate authorities from the disc (the SDK's `share/certificates/mozilla_ca_bundle.pem`, copied as
  `D:\ca_bundle.pem` by `XODK_CA_BUNDLE := yes` in the Makefile);
- connects to `example.com` with `xodk::network::tls::Connect` and shows the TLS version, cipher suite and handshake time;
- fetches `https://example.com/` with `tls::HttpsGet` and shows the HTTP status and the page's text without markup.

The network starts by itself on the first connection, with the console's settings. The certificate is checked against the
authorities, its name against `example.com`, its dates against the console's clock when the clock looks set
([`docs/networking.md`](../../../docs/networking.md), "TLS and HTTPS"). Needs a network that reaches the internet. No controls.

Written for XODK.
