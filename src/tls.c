/*
 * Tenketsu OS TLS 1.3 client - written from scratch (RFC 8446).
 * Cipher suite TLS_CHACHA20_POLY1305_SHA256, key exchange X25519, over our own TCP.
 * The connection is encrypted; the server certificate is NOT verified yet (no RSA/ECDSA yet) - the UI says so.
 */
#define TLS_RAW (3 * 1024 * 1024)
static uint8_t *traw;                                   /* everything the server sends (ciphertext) */
static uint32_t trd;                                    /* how much of it we have consumed */
static uint8_t *ttr; static uint32_t ttrn;              /* handshake transcript */
static uint8_t *ths; static uint32_t thsn, thsr;        /* decrypted handshake bytes waiting to be parsed */
static uint8_t s_key[32], s_iv[12], c_key[32], c_iv[12];
static uint64_t s_seq, c_seq;
static char tls_err[64];
static uint8_t trec[16384 + 512];

static void tr_add(const uint8_t *p, uint32_t n) { if (ttrn + n < 65536) { kmemcpy(ttr + ttrn, p, n); ttrn += n; } }
static void tr_hash(uint8_t out[32]) { sha256(ttr, ttrn, out); }
static void mk_nonce(const uint8_t iv[12], uint64_t seq, uint8_t out[12]) { kmemcpy(out, iv, 12); for (int i = 0; i < 8; i++) out[11 - i] ^= (uint8_t)(seq >> (i * 8)); }
static void traffic_keys(const uint8_t secret[32], uint8_t key[32], uint8_t iv[12]) { hkdf_label(secret, "key", 0, 0, key, 32); hkdf_label(secret, "iv", 0, 0, iv, 12); }

static int tls_wait(uint32_t need, uint32_t timeout) {   /* wait until `need` unread bytes have arrived */
    uint32_t t0 = ticks, last = tin_len;
    while (tin_len - trd < need) {
        if (tst != T_EST) return tin_len - trd >= need;
        net_poll();
        if (tin_len != last) { last = tin_len; t0 = ticks; }
        if (ticks - t0 > timeout) return 0;
    }
    return 1;
}
/* next record: returns outer type, payload pointer in traw and its length, or -1 */
static int tls_rec(uint8_t **pl, uint32_t *len) {
    if (!tls_wait(5, 1000)) return -1;
    uint8_t *h = traw + trd; uint32_t n = ((uint32_t)h[3] << 8) | h[4];
    if (n > 16384 + 256) { scpy(tls_err, "bad record length", 64); return -1; }
    if (!tls_wait(5 + n, 1000)) return -1;
    *pl = traw + trd + 5; *len = n; trd += 5 + n;
    return h[0];
}
/* decrypt an application_data record in place: returns inner content type, plaintext length in *len */
static int tls_open(uint8_t *hdr_then_payload_minus5, uint8_t *pl, uint32_t *len) {
    (void)hdr_then_payload_minus5;
    if (*len < 17) return -1;
    uint8_t nonce[12]; mk_nonce(s_iv, s_seq, nonce);
    uint8_t aad[5]; aad[0] = 23; aad[1] = 3; aad[2] = 3; aad[3] = (uint8_t)(*len >> 8); aad[4] = (uint8_t)*len;
    uint32_t cl = *len - 16;
    if (!aead_open(s_key, nonce, aad, 5, pl, cl, pl + cl)) { scpy(tls_err, "decrypt failed (bad tag)", 64); return -1; }
    s_seq++;
    while (cl && pl[cl - 1] == 0) cl--;
    if (!cl) return -1;
    *len = cl - 1;
    return pl[cl - 1];
}
static void tls_send_enc(int inner, const uint8_t *d, uint32_t n) {
    while (n || inner != 23) {
        uint32_t k = n > 16000 ? 16000 : n;
        uint8_t *r = trec; r[0] = 23; r[1] = 3; r[2] = 3;
        uint32_t L = k + 1 + 16; r[3] = (uint8_t)(L >> 8); r[4] = (uint8_t)L;
        kmemcpy(r + 5, d, k); r[5 + k] = (uint8_t)inner;
        uint8_t nonce[12]; mk_nonce(c_iv, c_seq, nonce);
        aead_seal(c_key, nonce, r, 5, r + 5, k + 1, r + 5 + k + 1);
        c_seq++;
        tcp_write(r, (int)(5 + L));
        d += k; n -= k;
        if (inner != 23) break;
    }
}

static int tls_get(uint32_t ip, const char *host, const char *path, uint8_t *out, uint32_t cap, uint32_t *outlen) {
    *outlen = 0; tls_err[0] = 0;
    if (!traw) { traw = kmalloc(TLS_RAW); ttr = kmalloc(65536); ths = kmalloc(65536); }
    if (crypto_ok < 0) crypto_selftest();
    if (!crypto_ok) { scpy(tls_err, "crypto self-test failed", 64); return -1; }
    dbg("TLS: connecting to "); dbg(host); dbg("\n");
    if (!tcp_open(ip, 443, traw, TLS_RAW)) { scpy(tls_err, "could not connect to port 443", 64); return -1; }
    trd = 0; ttrn = 0; thsn = 0; thsr = 0; s_seq = c_seq = 0;

    /* ---- ClientHello */
    uint8_t priv[32], pub[32], rnd[32], sid[32]; static const uint8_t NINE[32] = { 9 };
    rnd_bytes(priv, 32); rnd_bytes(rnd, 32); rnd_bytes(sid, 32);
    x25519(pub, priv, NINE);
    static uint8_t ch[1024]; uint32_t n = 0;
    ch[n++] = 1; n += 3;                                  /* handshake type ClientHello + length later */
    ch[n++] = 3; ch[n++] = 3;                             /* legacy_version TLS 1.2 */
    kmemcpy(ch + n, rnd, 32); n += 32;
    ch[n++] = 32; kmemcpy(ch + n, sid, 32); n += 32;      /* legacy_session_id (middlebox compatibility) */
    ch[n++] = 0; ch[n++] = 2; ch[n++] = 0x13; ch[n++] = 0x03;   /* cipher suites: TLS_CHACHA20_POLY1305_SHA256 */
    ch[n++] = 1; ch[n++] = 0;                             /* compression: null */
    uint32_t extlen_at = n; n += 2;
    /* server_name */
    uint32_t hl = (uint32_t)kstrlen(host);
    ch[n++] = 0; ch[n++] = 0; put16(ch + n, hl + 5); n += 2; put16(ch + n, hl + 3); n += 2; ch[n++] = 0; put16(ch + n, hl); n += 2; kmemcpy(ch + n, host, hl); n += hl;
    /* supported_groups: x25519 */
    ch[n++] = 0; ch[n++] = 0x0a; ch[n++] = 0; ch[n++] = 4; ch[n++] = 0; ch[n++] = 2; ch[n++] = 0; ch[n++] = 0x1d;
    /* signature_algorithms */
    static const uint8_t SIGS[] = { 0x04, 0x03, 0x08, 0x04, 0x04, 0x01, 0x05, 0x03, 0x08, 0x05, 0x05, 0x01, 0x08, 0x06, 0x06, 0x01 };
    ch[n++] = 0; ch[n++] = 0x0d; put16(ch + n, sizeof(SIGS) + 2); n += 2; put16(ch + n, sizeof(SIGS)); n += 2; kmemcpy(ch + n, SIGS, sizeof(SIGS)); n += sizeof(SIGS);
    /* supported_versions: TLS 1.3 */
    ch[n++] = 0; ch[n++] = 0x2b; ch[n++] = 0; ch[n++] = 3; ch[n++] = 2; ch[n++] = 3; ch[n++] = 4;
    /* psk_key_exchange_modes (some servers want it) */
    ch[n++] = 0; ch[n++] = 0x2d; ch[n++] = 0; ch[n++] = 2; ch[n++] = 1; ch[n++] = 1;
    /* key_share: x25519 */
    ch[n++] = 0; ch[n++] = 0x33; put16(ch + n, 38); n += 2; put16(ch + n, 36); n += 2; ch[n++] = 0; ch[n++] = 0x1d; put16(ch + n, 32); n += 2; kmemcpy(ch + n, pub, 32); n += 32;
    put16(ch + extlen_at, n - extlen_at - 2);
    ch[1] = (uint8_t)((n - 4) >> 16); ch[2] = (uint8_t)((n - 4) >> 8); ch[3] = (uint8_t)(n - 4);
    tr_add(ch, n);
    { uint8_t hdr[5] = { 22, 3, 1, (uint8_t)(n >> 8), (uint8_t)n }; tcp_write(hdr, 5); tcp_write(ch, (int)n); }

    /* ---- ServerHello */
    uint8_t *pl; uint32_t len; int t;
    t = tls_rec(&pl, &len);
    if (t == 21) { scpy(tls_err, "server refused (alert) - it may not offer ChaCha20", 64); tcp_close(); return -1; }
    if (t != 22 || len < 40 || pl[0] != 2) { scpy(tls_err, "no ServerHello", 64); tcp_close(); return -1; }
    {
        static const uint8_t HRR[8] = { 0xCF, 0x21, 0xAD, 0x74, 0xE5, 0x9A, 0x61, 0x11 };
        if (memeq(pl + 6, HRR, 8)) { scpy(tls_err, "server asked to retry (HelloRetryRequest)", 64); tcp_close(); return -1; }
    }
    uint32_t p = 4 + 2 + 32; p += 1 + pl[p];             /* version, random, session id */
    uint32_t cs = get16(pl + p); p += 2 + 1;
    if (cs != 0x1303) { scpy(tls_err, "server chose another cipher", 64); tcp_close(); return -1; }
    uint32_t el = get16(pl + p); p += 2; uint32_t end = p + el; int got_key = 0; uint8_t spub[32];
    while (p + 4 <= end && p + 4 <= len) {
        uint32_t et = get16(pl + p), ln = get16(pl + p + 2);
        if (et == 0x33 && ln >= 36 && get16(pl + p + 4) == 0x1d) { kmemcpy(spub, pl + p + 8, 32); got_key = 1; }
        p += 4 + ln;
    }
    if (!got_key) { scpy(tls_err, "no X25519 key share", 64); tcp_close(); return -1; }
    tr_add(pl, len);
    dbg("TLS: ServerHello ok\n");

    /* ---- handshake keys */
    uint8_t shared[32], zero[32], early[32], der[32], hs[32], h[32], cs_hs[32], ss_hs[32], empty[32], master[32];
    for (int i = 0; i < 32; i++) zero[i] = 0;
    x25519(shared, priv, spub);
    sha256((const uint8_t *)"", 0, empty);
    hkdf_extract(zero, 32, zero, 32, early);
    hkdf_label(early, "derived", empty, 32, der, 32);
    hkdf_extract(der, 32, shared, 32, hs);
    tr_hash(h);
    hkdf_label(hs, "c hs traffic", h, 32, cs_hs, 32);
    hkdf_label(hs, "s hs traffic", h, 32, ss_hs, 32);
    traffic_keys(ss_hs, s_key, s_iv); traffic_keys(cs_hs, c_key, c_iv);
    hkdf_label(hs, "derived", empty, 32, der, 32);
    hkdf_extract(der, 32, zero, 32, master);

    /* ---- encrypted handshake: EncryptedExtensions, Certificate, CertificateVerify, Finished */
    int done = 0; uint8_t th_fin[32];
    while (!done) {
        t = tls_rec(&pl, &len);
        if (t < 0) { if (!tls_err[0]) scpy(tls_err, "handshake timed out", 64); tcp_close(); return -1; }
        if (t == 20) continue;                           /* change_cipher_spec (compatibility) */
        if (t == 21) { scpy(tls_err, "alert during handshake", 64); tcp_close(); return -1; }
        if (t != 23) continue;
        int inner = tls_open(0, pl, &len);
        if (inner < 0) { tcp_close(); return -1; }
        if (inner != 22) continue;
        if (thsn + len > 65536) { scpy(tls_err, "handshake too big", 64); tcp_close(); return -1; }
        kmemcpy(ths + thsn, pl, len); thsn += len;
        while (thsn - thsr >= 4) {
            uint8_t *m = ths + thsr; uint32_t ml = ((uint32_t)m[1] << 16) | ((uint32_t)m[2] << 8) | m[3];
            if (thsn - thsr < 4 + ml) break;
            if (m[0] == 20) { tr_add(m, 4 + ml); tr_hash(th_fin); done = 1; thsr += 4 + ml; break; }
            tr_add(m, 4 + ml); thsr += 4 + ml;
        }
    }
    dbg("TLS: server Finished\n");
    /* ---- client Finished + application keys */
    uint8_t cs_ap[32], ss_ap[32], fk[32], vd[32];
    hkdf_label(master, "c ap traffic", th_fin, 32, cs_ap, 32);
    hkdf_label(master, "s ap traffic", th_fin, 32, ss_ap, 32);
    hkdf_label(cs_hs, "finished", 0, 0, fk, 32);
    hmac(fk, 32, th_fin, 32, vd);
    { static const uint8_t CCS[6] = { 20, 3, 3, 0, 1, 1 }; tcp_write(CCS, 6); }
    { uint8_t fin[36]; fin[0] = 20; fin[1] = 0; fin[2] = 0; fin[3] = 32; kmemcpy(fin + 4, vd, 32); tls_send_enc(22, fin, 36); }
    traffic_keys(ss_ap, s_key, s_iv); traffic_keys(cs_ap, c_key, c_iv); s_seq = c_seq = 0;

    /* ---- HTTP request */
    static char req[800];
    scpy(req, "GET ", 800); scat(req, path); scat(req, " HTTP/1.0\r\nHost: "); scat(req, host);
    scat(req, "\r\nUser-Agent: TenketsuBrowser/0.2 (Tenketsu OS; from scratch)\r\nAccept: text/html, text/plain\r\nConnection: close\r\n\r\n");
    tls_send_enc(23, (const uint8_t *)req, (uint32_t)kstrlen(req));
    dbg("TLS: request sent\n");

    /* ---- response */
    uint32_t o = 0;
    for (;;) {
        t = tls_rec(&pl, &len);
        if (t < 0) break;
        if (t != 23) continue;
        int inner = tls_open(0, pl, &len);
        if (inner < 0) break;
        if (inner == 21) break;                          /* close_notify */
        if (inner != 23) continue;                       /* NewSessionTicket etc. */
        uint32_t k = len; if (o + k > cap) k = cap - o;
        kmemcpy(out + o, pl, k); o += k;
        if (o >= cap) break;
    }
    tcp_close();
    *outlen = o;
    dbgn("TLS: bytes received ", o);
    return o ? 0 : -1;
}
