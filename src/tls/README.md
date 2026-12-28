# TLS client for Geomys+

`smol_tls.h` is the interface: bytes in, bytes out, no Toolbox. It serves
Gemini, so certificates are not validated against anything. The caller
remembers the fingerprint (trust on first use). What the module does prove
is that the peer holds the private key of the certificate it showed.

| File | Content | Origin |
|---|---|---|
| `smol_tls.c` | public interface, TLS 1.2 glue | Geomys+ |
| `smol_tls13.c` | TLS 1.3 client | Geomys+, after macTLS and Certainly |
| `smol_cert.c` | leaf certificate to public key, signature check | Geomys+ |
| `smol_ident.c` | makes and signs with our own identities | Geomys+ |
| `smol_ed25519.c` | Ed25519 verification | Geomys+ |
| `smol_sym.c` | table GHASH, yielding ChaCha20 | Geomys+ |
| `smol_selftest.c` | known-answer tests | Geomys+ |
| `bearssl/` | everything else, TLS 1.2 included | BearSSL |

## What it speaks

- TLS 1.3: ChaCha20-Poly1305, AES-128-GCM; X25519, and P-256 or P-384
  when the server sends a HelloRetryRequest. AES-256-GCM is not offered.
- TLS 1.2 (a new connection, `STLS_FLAG_TLS12`): ECDHE with
  ChaCha20-Poly1305, AES-128-GCM or AES-256-GCM.
- Certificates: RSA 1024 to 4096, ECDSA P-256/P-384/P-521, and Ed25519
  (TLS 1.3 only; BearSSL's 1.2 engine cannot check it).
- Client certificates (P-256, self-signed, made here): only for a server
  whose own certificate the caller named, others are told there is none.
- No resumption, early data or renegotiation.

## For the caller

- `stls_feed` returns less than it was given while decrypted data waits in
  `stls_read`. Read, then feed the rest. Feed everything before `stls_eof`.
- After READY, `stls_error() == STLS_ERR_TRUNCATED` (smol_tls_errors.h)
  means TCP closed without a close_notify. Many Gemini servers do that.
- Key generation happens inside `stls_new`, so it already yields.
- The yield callback runs on top of up to 8 KB of this module's stack.
- In TLS 1.2 our certificate crosses the network unencrypted (1.3 hides
  it). It holds a name and a public key, never the private key.
- A network attacker can force the step from TLS 1.3 to 1.2. That costs no
  secrecy (1.2 is limited to ECDHE with AEAD), and the fingerprint check
  still applies.

## Why these implementations

The 68000 multiplies 16x16 bits. X25519, P-256 and Ed25519 use BearSSL's
"m15" code (13-bit limbs), RSA and the other curves "i15" (15-bit limbs).
Measured with a 68000 emulator, in millions of instructions: X25519 6
(i15: 20), P-256 15 (i15: 38). For 16 KB of data, ChaCha20-Poly1305 takes
1.5 and AES-128-GCM 3.7, so ChaCha20 is offered first. AES and GHASH use
lookup tables: faster than the constant-time versions, and a cache-timing
attack needs a second program running on the same Mac.

## BearSSL

By Thomas Pornin, MIT, see `bearssl/LICENSE.txt`. Upstream commit
7bea48e5e850ab4cafbe68d3765cdaba13a86d6f, taken from macTLS
(https://github.com/mplsllc/macTLS) at commit 36596d3. Only the files that
end up in the program are here. macTLS changed `sha2big.c` (an alternative round for
CodeWarrior, inactive under GCC) and two initialisers in `ssl_engine.c`.

Geomys+ patches:

- `inner.h`: `MUL15` is a single `mulu.w` on the 68k; before, GCC called
  `__mulsi3`. `i15_ninv15.c` and `f255_mul_a24` were adapted because they
  passed operands wider than 16 bits. `BR_MUL15_CHECK` traps such operands
  in the tests. Declarations for the helpers below.
- `br_smol_yield()` calls in the loops of `ec_c25519_m15.c`,
  `ec_p256_m15.c`, `ec_prime_i15.c`, `i15_modpow.c`, `i15_montmul.c`,
  `i15_tmont.c`, `i15_fmont.c` and `rsa_i15_pub.c`.
- `ec_c25519_m15.c`: field functions are shared with Ed25519 and, for
  the 260-bit product, with `ec_p256_m15.c`. Dead code removed.
- `rsa_i15_pub.c`: plain square-and-multiply, 17 products for e = 65537.
- `ssl_engine.c`: no system entropy source; the caller's seed is all.
- `config.h`: every option fixed, nothing detected.

## macTLS and Certainly

The key schedule and the structure of the TLS 1.3 client follow macTLS
(MIT) and, through it, Certainly (https://github.com/minorbug/certainly).

    MIT License

    Copyright (c) 2026 Patrick Britton (macTLS)
    Copyright (c) 2026 Matt Baker (Certainly)

    Permission is hereby granted, free of charge, to any person obtaining a
    copy of this software and associated documentation files (the
    "Software"), to deal in the Software without restriction, including
    without limitation the rights to use, copy, modify, merge, publish,
    distribute, sublicense, and/or sell copies of the Software, and to
    permit persons to whom the Software is furnished to do so, subject to
    the following conditions:

    The above copyright notice and this permission notice shall be included
    in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
    OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
    MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
    IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
    CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
    TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
    SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
