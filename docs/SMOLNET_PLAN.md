# Geomys+ smolnet plan

Geomys+ adds Gemini, Finger, Spartan and Nex to Geomys. One 68k
application; on a Power Macintosh it runs under the built-in 68k
emulator and reaches the network through the MacTCP interface that
Open Transport provides.

## Design
- **A protocol is an item type.** Pages are already (host, port, type,
  selector). Each new protocol gets a private type code (`src/smolnet/
  smolnet.h`), so history, cache, refresh and windows work unchanged.
  Codes from a gopher server that collide with ours are never trusted.
- **Gemtext becomes a directory page.** Paragraphs are word-wrapped into
  info items, links become selectable items.
- **TLS** is `src/tls/smol_tls.h`: no Toolbox, bytes in, bytes out. Built
  from BearSSL and macTLS's TLS 1.3 code, both MIT. Compiled for the
  68000 like everything else.
- **Trust on first use** for Gemini certificates, as the protocol
  recommends: the first fingerprint is remembered, a change asks. If
  the list of known sites is damaged or can't be read, every site not
  found in it asks, too.
- **Loading animations** are `src/smolnet/loadanim.h`.
- Feature flags: `GEOMYS_SMOLNET` (finger, spartan, nex, gemtext,
  animations) and `GEOMYS_GEMINI` (TLS; needs SMOLNET). Full: both on.
  Lite: SMOLNET only. Minimal and 512ke: both off, and
  nothing of this is compiled in (they are a few hundred bytes larger
  than upstream, from the new name and fixes to shared code).

| Protocol | Port | Request | Reply |
|---|---|---|---|
| gemini | 1965 TLS | full URL CRLF | `NN meta` CRLF, body |
| finger | 79 | user CRLF | text |
| spartan | 300 | `host path length` CRLF, data | `N meta` CRLF, body |
| nex | 1900 | path LF | text or a listing with `=>` links |
