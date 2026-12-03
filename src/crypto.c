/*
 * Tenketsu OS cryptography - written from scratch (no libraries).
 *   SHA-256 (FIPS 180-4), HMAC-SHA256 (RFC 2104), HKDF (RFC 5869) + TLS 1.3 labels (RFC 8446),
 *   X25519 key exchange (RFC 7748, field arithmetic in the style of TweetNaCl),
 *   ChaCha20 + Poly1305 AEAD (RFC 8439).
 * Self-tests against the RFC test vectors run at boot and print to the serial port.
 */

/* ---------------------------------------------------------------- SHA-256 */
typedef struct { uint32_t h[8]; uint8_t buf[64]; uint32_t n; uint64_t len; } Sha;
static const uint32_t SK[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
    0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
    0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
    0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2 };
#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static void sha_block(Sha *s, const uint8_t *p) {
    uint32_t w[64], a, b, c, d, e, f, g, h;
    for (int i = 0; i < 16; i++) w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) | ((uint32_t)p[i * 4 + 2] << 8) | p[i * 4 + 3];
    for (int i = 16; i < 64; i++) { uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3), s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10); w[i] = w[i - 16] + s0 + w[i - 7] + s1; }
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4]; f = s->h[5]; g = s->h[6]; h = s->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + SK[i] + w[i];
        uint32_t t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    s->h[0] += a; s->h[1] += b; s->h[2] += c; s->h[3] += d; s->h[4] += e; s->h[5] += f; s->h[6] += g; s->h[7] += h;
}
static void sha_init(Sha *s) {
    static const uint32_t H0[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
    for (int i = 0; i < 8; i++) s->h[i] = H0[i]; s->n = 0; s->len = 0;
}
static void sha_update(Sha *s, const uint8_t *p, uint32_t n) {
    s->len += n;
    while (n) { uint32_t k = 64 - s->n; if (k > n) k = n; kmemcpy(s->buf + s->n, p, k); s->n += k; p += k; n -= k; if (s->n == 64) { sha_block(s, s->buf); s->n = 0; } }
}
static void sha_final(Sha *s, uint8_t out[32]) {
    uint64_t bits = s->len * 8; uint8_t pad = 0x80, z = 0;
    sha_update(s, &pad, 1); while (s->n != 56) sha_update(s, &z, 1);
    uint8_t L[8]; for (int i = 0; i < 8; i++) L[i] = (uint8_t)(bits >> (56 - i * 8));
    sha_update(s, L, 8);
    for (int i = 0; i < 8; i++) { out[i * 4] = (uint8_t)(s->h[i] >> 24); out[i * 4 + 1] = (uint8_t)(s->h[i] >> 16); out[i * 4 + 2] = (uint8_t)(s->h[i] >> 8); out[i * 4 + 3] = (uint8_t)s->h[i]; }
}
static void sha256(const uint8_t *p, uint32_t n, uint8_t out[32]) { Sha s; sha_init(&s); sha_update(&s, p, n); sha_final(&s, out); }

/* ---------------------------------------------------------------- HMAC + HKDF */
static void hmac2(const uint8_t *key, uint32_t kl, const uint8_t *m1, uint32_t n1, const uint8_t *m2, uint32_t n2, uint8_t out[32]) {
    uint8_t k[64], ih[32]; Sha s;
    for (int i = 0; i < 64; i++) k[i] = 0;
    if (kl > 64) sha256(key, kl, k); else kmemcpy(k, key, kl);
    for (int i = 0; i < 64; i++) k[i] ^= 0x36;
    sha_init(&s); sha_update(&s, k, 64); if (n1) sha_update(&s, m1, n1); if (n2) sha_update(&s, m2, n2); sha_final(&s, ih);
    for (int i = 0; i < 64; i++) k[i] ^= 0x36 ^ 0x5c;
    sha_init(&s); sha_update(&s, k, 64); sha_update(&s, ih, 32); sha_final(&s, out);
}
static void hmac(const uint8_t *key, uint32_t kl, const uint8_t *m, uint32_t n, uint8_t out[32]) { hmac2(key, kl, m, n, 0, 0, out); }
static void hkdf_extract(const uint8_t *salt, uint32_t sl, const uint8_t *ikm, uint32_t il, uint8_t out[32]) { hmac(salt, sl, ikm, il, out); }
static void hkdf_label(const uint8_t secret[32], const char *label, const uint8_t *ctx, uint32_t cl, uint8_t *out, uint32_t len) {
    uint8_t info[100]; uint32_t n = 0, ll = (uint32_t)kstrlen(label);
    info[n++] = (uint8_t)(len >> 8); info[n++] = (uint8_t)len; info[n++] = (uint8_t)(6 + ll);
    kmemcpy(info + n, "tls13 ", 6); n += 6; kmemcpy(info + n, label, ll); n += ll;
    info[n++] = (uint8_t)cl; if (cl) { kmemcpy(info + n, ctx, cl); n += cl; }
    info[n++] = 1;                                         /* first (and only) block: len <= 32 */
    uint8_t t[32]; hmac(secret, 32, info, n, t); kmemcpy(out, t, len);
}

/* ---------------------------------------------------------------- X25519 */
typedef int64_t gf[16];
static const gf G121665 = { 0xDB41, 1 };
static void car25519(gf o) {
    for (int i = 0; i < 16; i++) { o[i] += (1LL << 16); int64_t c = o[i] >> 16; o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15); o[i] -= c << 16; }
}
static void sel25519(gf p, gf q, int b) { int64_t c = ~((int64_t)b - 1); for (int i = 0; i < 16; i++) { int64_t t = c & (p[i] ^ q[i]); p[i] ^= t; q[i] ^= t; } }
static void pack25519(uint8_t *o, const gf n) {
    gf m, t; for (int i = 0; i < 16; i++) t[i] = n[i];
    car25519(t); car25519(t); car25519(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xffed;
        for (int i = 1; i < 15; i++) { m[i] = t[i] - 0xffff - ((m[i - 1] >> 16) & 1); m[i - 1] &= 0xffff; }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1); m[14] &= 0xffff;
        sel25519(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) { o[2 * i] = (uint8_t)(t[i] & 0xff); o[2 * i + 1] = (uint8_t)(t[i] >> 8); }
}
static void unpack25519(gf o, const uint8_t *n) { for (int i = 0; i < 16; i++) o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8); o[15] &= 0x7fff; }
static void fA(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] + b[i]; }
static void fZ(gf o, const gf a, const gf b) { for (int i = 0; i < 16; i++) o[i] = a[i] - b[i]; }
static void fM(gf o, const gf a, const gf b) {
    int64_t t[31]; for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++) for (int j = 0; j < 16; j++) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    car25519(o); car25519(o);
}
static void fS(gf o, const gf a) { fM(o, a, a); }
static void inv25519(gf o, const gf i) {
    gf c; for (int a = 0; a < 16; a++) c[a] = i[a];
    for (int a = 253; a >= 0; a--) { fS(c, c); if (a != 2 && a != 4) fM(c, c, i); }
    for (int a = 0; a < 16; a++) o[a] = c[a];
}
static void x25519(uint8_t q[32], const uint8_t n[32], const uint8_t p[32]) {
    uint8_t z[32]; gf x, a, b, c, d, e, f;
    for (int i = 0; i < 31; i++) z[i] = n[i];
    z[31] = (uint8_t)((n[31] & 127) | 64); z[0] &= 248;
    unpack25519(x, p);
    for (int i = 0; i < 16; i++) { b[i] = x[i]; a[i] = c[i] = d[i] = 0; }
    a[0] = d[0] = 1;
    for (int i = 254; i >= 0; --i) {
        int r = (z[i >> 3] >> (i & 7)) & 1;
        sel25519(a, b, r); sel25519(c, d, r);
        fA(e, a, c); fZ(a, a, c); fA(c, b, d); fZ(b, b, d);
        fS(d, e); fS(f, a);
        fM(a, c, a); fM(c, b, e);
        fA(e, a, c); fZ(a, a, c);
        fS(b, a); fZ(c, d, f);
        fM(a, c, G121665); fA(a, a, d);
        fM(c, c, a); fM(a, d, f);
        fM(d, b, x); fS(b, e);
        sel25519(a, b, r); sel25519(c, d, r);
    }
    inv25519(c, c); fM(a, a, c); pack25519(q, a);
}

/* ---------------------------------------------------------------- ChaCha20 */
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static void st32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
#define ROL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
#define QR(a, b, c, d) a += b; d ^= a; d = ROL(d, 16); c += d; b ^= c; b = ROL(b, 12); a += b; d ^= a; d = ROL(d, 8); c += d; b ^= c; b = ROL(b, 7);
static void chacha_block(const uint8_t key[32], uint32_t ctr, const uint8_t nonce[12], uint8_t out[64]) {
    uint32_t s[16], x[16];
    s[0] = 0x61707865; s[1] = 0x3320646e; s[2] = 0x79622d32; s[3] = 0x6b206574;
    for (int i = 0; i < 8; i++) s[4 + i] = le32(key + i * 4);
    s[12] = ctr; s[13] = le32(nonce); s[14] = le32(nonce + 4); s[15] = le32(nonce + 8);
    for (int i = 0; i < 16; i++) x[i] = s[i];
    for (int i = 0; i < 10; i++) {
        QR(x[0], x[4], x[8], x[12]) QR(x[1], x[5], x[9], x[13]) QR(x[2], x[6], x[10], x[14]) QR(x[3], x[7], x[11], x[15])
        QR(x[0], x[5], x[10], x[15]) QR(x[1], x[6], x[11], x[12]) QR(x[2], x[7], x[8], x[13]) QR(x[3], x[4], x[9], x[14])
    }
    for (int i = 0; i < 16; i++) st32(out + i * 4, x[i] + s[i]);
}
static void chacha_xor(const uint8_t key[32], uint32_t ctr, const uint8_t nonce[12], uint8_t *p, uint32_t n) {
    uint8_t ks[64];
    for (uint32_t off = 0; off < n; off += 64, ctr++) { chacha_block(key, ctr, nonce, ks); uint32_t k = n - off < 64 ? n - off : 64; for (uint32_t i = 0; i < k; i++) p[off + i] ^= ks[i]; }
}

/* ---------------------------------------------------------------- Poly1305 (26-bit limbs) */
typedef struct { uint32_t r[5], s[4], h[5]; } Poly;
static void poly_init(Poly *p, const uint8_t key[32]) {
    p->r[0] = (le32(key + 0)) & 0x3ffffff; p->r[1] = (le32(key + 3) >> 2) & 0x3ffff03; p->r[2] = (le32(key + 6) >> 4) & 0x3ffc0ff;
    p->r[3] = (le32(key + 9) >> 6) & 0x3f03fff; p->r[4] = (le32(key + 12) >> 8) & 0x00fffff;
    for (int i = 0; i < 4; i++) p->s[i] = le32(key + 16 + i * 4);
    for (int i = 0; i < 5; i++) p->h[i] = 0;
}
static void poly_blocks_x(Poly *p, const uint8_t *m, uint32_t n, int raw) {   /* raw: standard Poly1305 last-block rule; else zero-pad to 16 (AEAD) */
    uint32_t r0 = p->r[0], r1 = p->r[1], r2 = p->r[2], r3 = p->r[3], r4 = p->r[4];
    uint32_t s1 = r1 * 5, s2 = r2 * 5, s3 = r3 * 5, s4 = r4 * 5;
    uint32_t h0 = p->h[0], h1 = p->h[1], h2 = p->h[2], h3 = p->h[3], h4 = p->h[4];
    while (n) {
        uint8_t b[16]; uint32_t k = n < 16 ? n : 16;
        for (uint32_t i = 0; i < 16; i++) b[i] = i < k ? m[i] : 0;
        uint32_t hib = 1u << 24;
        if (raw && k < 16) { b[k] = 1; hib = 0; }
        h0 += (le32(b + 0)) & 0x3ffffff; h1 += (le32(b + 3) >> 2) & 0x3ffffff; h2 += (le32(b + 6) >> 4) & 0x3ffffff;
        h3 += (le32(b + 9) >> 6) & 0x3ffffff; h4 += (le32(b + 12) >> 8) | hib;
        uint64_t d0 = (uint64_t)h0 * r0 + (uint64_t)h1 * s4 + (uint64_t)h2 * s3 + (uint64_t)h3 * s2 + (uint64_t)h4 * s1;
        uint64_t d1 = (uint64_t)h0 * r1 + (uint64_t)h1 * r0 + (uint64_t)h2 * s4 + (uint64_t)h3 * s3 + (uint64_t)h4 * s2;
        uint64_t d2 = (uint64_t)h0 * r2 + (uint64_t)h1 * r1 + (uint64_t)h2 * r0 + (uint64_t)h3 * s4 + (uint64_t)h4 * s3;
        uint64_t d3 = (uint64_t)h0 * r3 + (uint64_t)h1 * r2 + (uint64_t)h2 * r1 + (uint64_t)h3 * r0 + (uint64_t)h4 * s4;
        uint64_t d4 = (uint64_t)h0 * r4 + (uint64_t)h1 * r3 + (uint64_t)h2 * r2 + (uint64_t)h3 * r1 + (uint64_t)h4 * r0;
        uint32_t c = (uint32_t)(d0 >> 26); h0 = (uint32_t)d0 & 0x3ffffff;
        d1 += c; c = (uint32_t)(d1 >> 26); h1 = (uint32_t)d1 & 0x3ffffff;
        d2 += c; c = (uint32_t)(d2 >> 26); h2 = (uint32_t)d2 & 0x3ffffff;
        d3 += c; c = (uint32_t)(d3 >> 26); h3 = (uint32_t)d3 & 0x3ffffff;
        d4 += c; c = (uint32_t)(d4 >> 26); h4 = (uint32_t)d4 & 0x3ffffff;
        h0 += c * 5; c = h0 >> 26; h0 &= 0x3ffffff; h1 += c;
        m += k; n -= k;
    }
    p->h[0] = h0; p->h[1] = h1; p->h[2] = h2; p->h[3] = h3; p->h[4] = h4;
}
static void poly_blocks(Poly *p, const uint8_t *m, uint32_t n) { poly_blocks_x(p, m, n, 0); }
static void poly_final(Poly *p, uint8_t out[16]) {
    uint32_t h0 = p->h[0], h1 = p->h[1], h2 = p->h[2], h3 = p->h[3], h4 = p->h[4], c;
    c = h1 >> 26; h1 &= 0x3ffffff; h2 += c; c = h2 >> 26; h2 &= 0x3ffffff; h3 += c; c = h3 >> 26; h3 &= 0x3ffffff;
    h4 += c; c = h4 >> 26; h4 &= 0x3ffffff; h0 += c * 5; c = h0 >> 26; h0 &= 0x3ffffff; h1 += c;
    uint32_t g0 = h0 + 5; c = g0 >> 26; g0 &= 0x3ffffff;
    uint32_t g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffff;
    uint32_t g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffff;
    uint32_t g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffff;
    uint32_t g4 = h4 + c - (1u << 26);
    uint32_t mask = (g4 >> 31) - 1;
    g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask; mask = ~mask;
    h0 = (h0 & mask) | g0; h1 = (h1 & mask) | g1; h2 = (h2 & mask) | g2; h3 = (h3 & mask) | g3; h4 = (h4 & mask) | g4;
    h0 = (h0 | (h1 << 26)); h1 = ((h1 >> 6) | (h2 << 20)); h2 = ((h2 >> 12) | (h3 << 14)); h3 = ((h3 >> 18) | (h4 << 8));
    uint64_t f = (uint64_t)h0 + p->s[0]; h0 = (uint32_t)f;
    f = (uint64_t)h1 + p->s[1] + (f >> 32); h1 = (uint32_t)f;
    f = (uint64_t)h2 + p->s[2] + (f >> 32); h2 = (uint32_t)f;
    f = (uint64_t)h3 + p->s[3] + (f >> 32); h3 = (uint32_t)f;
    st32(out, h0); st32(out + 4, h1); st32(out + 8, h2); st32(out + 12, h3);
}
/* RFC 8439 AEAD. encrypt: p is plaintext in/out, tag written. decrypt: returns 1 if the tag matches (p decrypted). */
static void aead_tag(const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad, uint32_t al, const uint8_t *ct, uint32_t cl, uint8_t tag[16]) {
    uint8_t pk[64]; chacha_block(key, 0, nonce, pk);
    Poly P; poly_init(&P, pk);
    poly_blocks(&P, aad, al); poly_blocks(&P, ct, cl);
    uint8_t L[16]; for (int i = 0; i < 8; i++) { L[i] = (uint8_t)((uint64_t)al >> (i * 8)); L[8 + i] = (uint8_t)((uint64_t)cl >> (i * 8)); }
    poly_blocks(&P, L, 16); poly_final(&P, tag);
}
static void aead_seal(const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad, uint32_t al, uint8_t *p, uint32_t n, uint8_t tag[16]) {
    chacha_xor(key, 1, nonce, p, n); aead_tag(key, nonce, aad, al, p, n, tag);
}
static int aead_open(const uint8_t key[32], const uint8_t nonce[12], const uint8_t *aad, uint32_t al, uint8_t *p, uint32_t n, const uint8_t tag[16]) {
    uint8_t t[16]; aead_tag(key, nonce, aad, al, p, n, t);
    uint8_t d = 0; for (int i = 0; i < 16; i++) d |= (uint8_t)(t[i] ^ tag[i]);
    if (d) return 0;
    chacha_xor(key, 1, nonce, p, n); return 1;
}

/* ---------------------------------------------------------------- randomness (timer + CPU cycle counter, mixed by SHA-256) */
static uint8_t rnd_pool[32]; static uint32_t rnd_ctr;
static void rnd_bytes(uint8_t *out, uint32_t n) {
    while (n) {
        uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
        uint8_t in[48]; kmemcpy(in, rnd_pool, 32); st32(in + 32, lo); st32(in + 36, hi); st32(in + 40, ticks); st32(in + 44, ++rnd_ctr);
        sha256(in, 48, rnd_pool);
        uint8_t blk[32]; kmemcpy(in, rnd_pool, 32); in[32] ^= 0x5a; sha256(in, 33, blk);
        uint32_t k = n < 32 ? n : 32; kmemcpy(out, blk, k); out += k; n -= k;
    }
}

/* ---------------------------------------------------------------- self-tests (RFC vectors) */
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10; }
static void unhex(const char *h, uint8_t *o) { for (int i = 0; h[2 * i] && h[2 * i + 1]; i++) o[i] = (uint8_t)(hexv(h[2 * i]) * 16 + hexv(h[2 * i + 1])); }
static int memeq(const uint8_t *a, const uint8_t *b, int n) { for (int i = 0; i < n; i++) if (a[i] != b[i]) return 0; return 1; }
static int crypto_ok = -1;
static int crypto_selftest(void) {
    uint8_t o[64], e[64], k[32], u[32]; int chacha_ok = 0;
    sha256((const uint8_t *)"abc", 3, o); unhex("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", e);
    int sha_ok = memeq(o, e, 32);
    hmac((const uint8_t *)"key", 3, (const uint8_t *)"The quick brown fox jumps over the lazy dog", 43, o);
    unhex("f7bc83f430538424b13298e6aa6fb143ef4d59a14946175997479dbc2d1a3cd8", e); int hmac_ok = memeq(o, e, 32);
    unhex("a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4", k);
    unhex("e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c", u);
    x25519(o, k, u); unhex("c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552", e); int x_ok = memeq(o, e, 32);
    /* RFC 8439 2.5.2 Poly1305 */
    unhex("85d6be7857556d337f4452fe42d506a80103808afb0db2fd4abff6af4149f51b", k);
    { Poly P; poly_init(&P, k); const char *msg = "Cryptographic Forum Research Group"; poly_blocks_x(&P, (const uint8_t *)msg, 34, 1); poly_final(&P, o); }
    unhex("a8061dc1305136c6c22b8baf0c0127a9", e); int poly_ok = memeq(o, e, 16);
    /* RFC 8439 2.4.2 ChaCha20 */
    for (int i = 0; i < 32; i++) k[i] = (uint8_t)i;
    { uint8_t nn[12]; unhex("000000000000004a00000000", nn); uint8_t m[16]; for (int i = 0; i < 16; i++) m[i] = 0; chacha_xor(k, 1, nn, m, 16); unhex("224f51f3401bd9e12fde276fb8631ded", e); chacha_ok = memeq(m, e, 16); }
    int mask = (sha_ok ? 1 : 0) | (hmac_ok ? 2 : 0) | (x_ok ? 4 : 0) | (poly_ok ? 8 : 0) | (chacha_ok ? 16 : 0);
    crypto_ok = mask == 31;
    return mask;
}
