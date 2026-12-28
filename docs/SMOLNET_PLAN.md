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
- **Identities** (client certificates, `src/smolnet/ident.h`): a P-256
  key and a self-signed certificate with a name, made on the Mac. The
  user picks one when a capsule answers 60, 61 or 62, for the whole
  capsule or one folder, and it is shown nowhere else: not after a
  redirect to another server, and not to a server whose own certificate
  isn't the one it had when the user chose. If that changed we ask, even
  if the list of known sites has forgotten the server; once the user
  trusts it, we connect again. Making a key asks
  for mouse movement first (see `entropy.c` for why). Keys are stored
  unencrypted in "Geomys+ Identities"; a damaged file is never written
  over. `tests/smolnet/identity_server.py` is a capsule to try it on.
- **Loading animations** are `src/smolnet/loadanim.h`.
- Feature flags: `GEOMYS_SMOLNET` (finger, spartan, nex, gemtext,
  animations) and `GEOMYS_GEMINI` (TLS; needs SMOLNET). Both are
  always on in what we ship.
- **One application.** No smaller editions: Gemini is what Geomys+ adds,
  so a build without it has no reason to exist. Smaller Macs are served
  by the original Geomys.
- **The home page** `geomys://home` is `resources/home.gmi`, made into a
  'TEXT' resource by `scripts/mkhome.py`. It is a page like any other,
  with a private type and no network.
- **The loading picture plays once** before a page shows
  (`loadanim_release`): the page loads at full speed behind it, and a
  click or key skips to it. Errors and questions don't wait.

| Protocol | Port | Request | Reply |
|---|---|---|---|
| gemini | 1965 TLS | full URL CRLF | `NN meta` CRLF, body |
| finger | 79 | user CRLF | text |
| spartan | 300 | `host path length` CRLF, data | `N meta` CRLF, body |
| nex | 1900 | path LF | text or a listing with `=>` links |
