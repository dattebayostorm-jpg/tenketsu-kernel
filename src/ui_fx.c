/* Tenketsu OS — UI look & feel: boot, sounds, ripples, window open, lock particles. */

static const int fx_sin[60] = {
    0,107,213,316,416,512,602,685,761,828,887,935,974,1002,1018,
    1024,1018,1002,974,935,887,828,761,685,602,512,416,316,213,107,
    0,-107,-213,-316,-416,-512,-602,-685,-761,-828,-887,-935,-974,-1002,-1018,
    -1024,-1018,-1002,-974,-935,-887,-828,-761,-685,-602,-512,-416,-316,-213,-107
};

static int fx_cos(int i) { return fx_sin[(i + 15) % 60]; }

/* ------------------------------------------------------------------ sound */
#define FX_NOTE_MAX 8
static uint32_t fx_note_hz[FX_NOTE_MAX];
static uint32_t fx_note_dur[FX_NOTE_MAX];
static int fx_note_n;
static int fx_note_i;
static uint32_t fx_note_until;

static void fx_queue_note(uint32_t hz, uint32_t dur) {
    if (fx_note_n >= FX_NOTE_MAX) return;
    fx_note_hz[fx_note_n] = hz;
    fx_note_dur[fx_note_n] = dur;
    fx_note_n++;
}

static void fx_snd_kick(void) {
    fx_note_i = 0;
    if (fx_note_n <= 0) return;
    if (fx_note_hz[0]) beep_on(fx_note_hz[0]);
    else beep_off();
    fx_note_until = ticks + fx_note_dur[0];
}

static void fx_boot_sound(void) {
    /* Rising 5-note arpeggio (~1 s). ticks are 10 ms. */
    fx_note_n = 0;
    beep_off();
    fx_queue_note(523, 18);   /* C5 */
    fx_queue_note(659, 18);   /* E5 */
    fx_queue_note(784, 18);   /* G5 */
    fx_queue_note(988, 18);   /* B5 */
    fx_queue_note(1175, 22);  /* D6 */
    fx_snd_kick();
}

static void fx_notify_sound(void) {
    fx_note_n = 0;
    beep_off();
    fx_queue_note(880, 7);    /* A5 */
    fx_queue_note(1319, 12);  /* E6 */
    fx_snd_kick();
}

static void fx_tick(void) {
    if (fx_note_i >= fx_note_n) return;
    if (ticks < fx_note_until) return;
    fx_note_i++;
    if (fx_note_i >= fx_note_n) {
        beep_off();
        return;
    }
    if (fx_note_hz[fx_note_i]) beep_on(fx_note_hz[fx_note_i]);
    else beep_off();
    fx_note_until = ticks + fx_note_dur[fx_note_i];
}

/* ---------------------------------------------------------------- ripples */
#define FX_RIP_MAX 8
#define FX_RIP_LIFE 25
static int fx_rip_x[FX_RIP_MAX];
static int fx_rip_y[FX_RIP_MAX];
static uint32_t fx_rip_t0[FX_RIP_MAX];
static int fx_rip_on[FX_RIP_MAX];
static int fx_rip_slot;

static void fx_click_ripple(int x, int y) {
    int i = fx_rip_slot;
    fx_rip_slot = (fx_rip_slot + 1) % FX_RIP_MAX;
    fx_rip_x[i] = x;
    fx_rip_y[i] = y;
    fx_rip_t0[i] = ticks;
    fx_rip_on[i] = 1;
}

static void fx_draw_ripples(void) {
    int i;
    for (i = 0; i < FX_RIP_MAX; i++) {
        int age, r, a;
        if (!fx_rip_on[i]) continue;
        age = (int)(ticks - fx_rip_t0[i]);
        if (age < 0 || age >= FX_RIP_LIFE) {
            fx_rip_on[i] = 0;
            continue;
        }
        r = 6 + age * 3;
        a = 200 - age * 8;
        if (a < 0) a = 0;
        rstroke(fx_rip_x[i] - r, fx_rip_y[i] - r, r * 2, r * 2, r, 0x22D3EE, (unsigned)a);
        if (age < 12) {
            int r2 = r - 3;
            if (r2 > 2)
                rstroke(fx_rip_x[i] - r2, fx_rip_y[i] - r2, r2 * 2, r2 * 2, r2, 0x3B82F6, (unsigned)(a / 2));
        }
    }
}

/* ----------------------------------------------------------- window open */
#define FX_WIN_MAX 4
#define FX_WIN_LIFE 15
static int fx_win_x[FX_WIN_MAX], fx_win_y[FX_WIN_MAX];
static int fx_win_w[FX_WIN_MAX], fx_win_h[FX_WIN_MAX];
static uint32_t fx_win_t0[FX_WIN_MAX];
static int fx_win_on[FX_WIN_MAX];
static int fx_win_slot;

static void fx_window_open(int x, int y, int w, int h) {
    int i = fx_win_slot;
    fx_win_slot = (fx_win_slot + 1) % FX_WIN_MAX;
    fx_win_x[i] = x;
    fx_win_y[i] = y;
    fx_win_w[i] = w;
    fx_win_h[i] = h;
    fx_win_t0[i] = ticks;
    fx_win_on[i] = 1;
}

static void fx_draw_window_anims(void) {
    int i;
    for (i = 0; i < FX_WIN_MAX; i++) {
        int age, p, cx, cy, cw, ch, ox, oy, a;
        if (!fx_win_on[i]) continue;
        age = (int)(ticks - fx_win_t0[i]);
        if (age < 0 || age >= FX_WIN_LIFE) {
            fx_win_on[i] = 0;
            continue;
        }
        p = age + 1; /* 1..15 */
        cx = fx_win_x[i] + fx_win_w[i] / 2;
        cy = fx_win_y[i] + fx_win_h[i] / 2;
        cw = fx_win_w[i] * p / FX_WIN_LIFE;
        ch = fx_win_h[i] * p / FX_WIN_LIFE;
        if (cw < 8) cw = 8;
        if (ch < 8) ch = 8;
        ox = cx - cw / 2;
        oy = cy - ch / 2;
        a = 220 - age * 12;
        if (a < 0) a = 0;
        rstroke(ox, oy, cw, ch, 10, 0x22D3EE, (unsigned)a);
        rstroke(ox - 2, oy - 2, cw + 4, ch + 4, 12, 0x3B82F6, (unsigned)(a / 3));
    }
}

/* --------------------------------------------------------- lock particles */
static uint32_t fx_hash(uint32_t x) {
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return x;
}

static void fx_lock_particles(void) {
    int i;
    for (i = 0; i < 40; i++) {
        uint32_t h = fx_hash((uint32_t)(i + 1) * 747796405u ^ (ticks / 4));
        uint32_t h2 = fx_hash(h + 0x9E3779B9u);
        int x = (int)(h % (uint32_t)FW);
        int y = (int)((h2 + ticks / 6) % (uint32_t)FH);
        int rad = 1 + (int)(h & 3u);
        unsigned a = 50u + (unsigned)(h2 & 127u);
        uint32_t col = (h & 1u) ? 0x22D3EEu : 0x8B5CF6u;
        aadisc(x, y, rad, col, a);
        if (rad >= 2)
            aadisc(x, y, rad + 3, col, a / 3);
    }
}

/* --------------------------------------------------------------- boot FX */
static void fx_boot_frame(int step, int total) {
    int cx = FW / 2;
    int cy = FH / 2 - 36;
    int pulse = (int)(ticks % 50);
    int glow_r, i, bw, bh, bx, by, fw;
    unsigned glow_a;

    if (pulse > 25) pulse = 50 - pulse;

    fill(0, 0, FW, FH, 0x030712);

    /* Soft ambient wash */
    shade(cx - 220, cy - 180, 440, 360, 0x0B1224, 160);

    /* Pulsing glow behind logo */
    glow_r = 72 + pulse;
    glow_a = 36u + (unsigned)pulse * 2u;
    aadisc(cx, cy, glow_r + 28, 0x3B82F6, glow_a / 2);
    aadisc(cx, cy, glow_r + 8, 0x22D3EE, glow_a);
    aadisc(cx, cy, 54, 0x0B1224, 200);
    rstroke(cx - glow_r, cy - glow_r, glow_r * 2, glow_r * 2, glow_r, 0x22D3EE, 70u + (unsigned)pulse);
    rstroke(cx - (glow_r + 14), cy - (glow_r + 14), (glow_r + 14) * 2, (glow_r + 14) * 2,
            glow_r + 14, 0x8B5CF6, 40u + (unsigned)(pulse / 2));

    blit(&IMG_LOGO120, cx - 66, cy - 60, 255);

    /* Orbiting nodes */
    for (i = 0; i < 8; i++) {
        int ang = ((int)(ticks / 2) + i * 7 + step) % 60;
        int R = 108 + (i & 1) * 16;
        int dx = (fx_sin[ang] * R) / 1024;
        int dy = -(fx_cos(ang) * R) / 1024;
        unsigned da = 160u + (unsigned)((i * 17) & 63u);
        aadisc(cx + dx, cy + dy, 3 + (i & 1), (i & 1) ? 0x8B5CF6u : 0x22D3EEu, da);
        aadisc(cx + dx, cy + dy, 6, 0x22D3EE, da / 4);
    }

    ftc(cx, cy + 96, "Tenketsu", C_TXT, &F_TITLE);
    ftc(cx, cy + 124, "Starting…", C_DIM, &F_SM);

    /* Slim progress bar */
    bw = 260;
    bh = 4;
    bx = cx - bw / 2;
    by = cy + 152;
    rrect(bx, by, bw, bh, 2, 0x1A2035, 255);
    rstroke(bx - 1, by - 1, bw + 2, bh + 2, 3, 0x334155, 120);
    fw = 0;
    if (total > 0) {
        fw = bw * step / total;
        if (fw > bw) fw = bw;
    }
    if (fw > 0) {
        rrect(bx, by, fw, bh, 2, 0x22D3EE, 255);
        if (fw > 6)
            rrect(bx + fw - 6, by - 1, 8, bh + 2, 2, 0x67E8F9, 180);
    }
}

/* ----------------------------------------------------------- shutdown FX */
static void fx_shutdown_frame(int step, int total) {
    int cx = FW / 2;
    int cy = FH / 2;
    unsigned fade;
    int remain, r;
    unsigned la;

    fade = 255;
    if (total > 0) {
        fade = (unsigned)(255 * step / total);
        if (fade > 255) fade = 255;
    }
    shade(0, 0, FW, FH, 0x000000, fade);

    remain = total > step ? total - step : 0;
    la = 0;
    if (total > 0)
        la = (unsigned)(255 * remain / total);

    if (la > 16) {
        r = 70 * remain / (total > 0 ? total : 1);
        if (r < 8) r = 8;
        aadisc(cx, cy, r + 18, 0x3B82F6, la / 5);
        aadisc(cx, cy, r, 0x22D3EE, la / 3);
        rstroke(cx - r, cy - r, r * 2, r * 2, r, 0x22D3EE, la / 2);
        blit(&IMG_LOGO120, cx - 66, cy - 60, la);
    }
}
