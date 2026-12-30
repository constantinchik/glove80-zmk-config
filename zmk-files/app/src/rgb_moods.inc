/*
 * Aurora and moods 8-18, included by rgb_underglow.c.
 *
 * Each mood is a pure function of the animation step (about 120 per second at the default speed) and
 * the key's row (0 top - 5 bottom) and column (0-17 across both halves). It returns 0xRRGGBB.
 * Both halves compute their own keys, so everything must depend only on these arguments.
 *
 * Only int arithmetic and no preprocessor lines, on purpose: this file is also valid C#, which is
 * how tools/test-moods.ps1 runs it on Windows without a C compiler. Keep intermediate values within 31 bits.
 */
static int m_min(int a, int b) { return a < b ? a : b; }
static int m_max(int a, int b) { return a > b ? a : b; }
static int m_clamp(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static int m_abs(int v) { return v < 0 ? -v : v; }

static int m_rgb(int r, int g, int b) {
    return (m_clamp(r) << 16) | (m_clamp(g) << 8) | m_clamp(b);
}
static int m_mix(int a, int b, int w) {
    int r = (a >> 16) & 255, g = (a >> 8) & 255, l = a & 255;
    return m_rgb(r + (((b >> 16) & 255) - r) * w / 255, g + (((b >> 8) & 255) - g) * w / 255,
                 l + ((b & 255) - l) * w / 255);
}
static int m_dim(int c, int level) { return m_mix(0, c, m_clamp(level)); }
static int m_add(int a, int b) {
    return m_rgb(((a >> 16) & 255) + ((b >> 16) & 255), ((a >> 8) & 255) + ((b >> 8) & 255),
                 (a & 255) + (b & 255));
}
/* 0-255-0 over one period */
static int m_tri(int v, int period) {
    int p = v % period * 510 / period;
    return p > 255 ? 510 - p : p;
}
static int m_smooth(int x) { return x * x / 255 * (765 - 2 * x) / 255; }
static int m_hash(int n) {
    n = ((n & 0xffff) * 109 + 8191) & 0xffff;
    n = n ^ (n >> 7);
    n = (n * 157 + 57) & 0xffff;
    n = n ^ (n >> 9);
    n = (n * 73) & 0xffff;
    return (n >> 8) & 255;
}
static int m_noise(int seed, int phase, int span) {
    int n = phase / span, w = m_smooth(phase % span * 255 / span);
    int a = m_hash(seed * 211 + n), b = m_hash(seed * 211 + n + 1);
    return a + (b - a) * w / 255;
}
/* Full-saturation color, h = 0-255 around the wheel */
static int m_hue(int h) {
    int p = (h & 255) * 6, s = p >> 8, f = p & 255;
    return s == 0   ? m_rgb(255, f, 0)
           : s == 1 ? m_rgb(255 - f, 255, 0)
           : s == 2 ? m_rgb(0, 255, f)
           : s == 3 ? m_rgb(0, 255 - f, 255)
           : s == 4 ? m_rgb(f, 0, 255)
                    : m_rgb(255, 0, 255 - f);
}

/* Curtains of light drift sideways: a bright green lower edge that sways, fading up into violet.
   Two layers move at different speeds, so the folds keep changing shape. One column is 240 units. */
static int m_curtain(int s, int row, int col, int seed, int drift) {
    int x = col * 240 + drift;
    int fold = m_noise(seed, x, 600), ray = m_noise(seed + 1, x + s / 9, 330);
    int swell = m_noise(seed + 2, s + col * 60, 1100);
    int edge = 620 + m_noise(seed + 3, col * 240 + s / 3, 1500) * 3;
    int up = edge - row * 256;
    int level = up < 0 ? 255 + up * 255 / 420 : 255 - up * 110 / 1280;
    int color = up < 256   ? 0x14FF46
                : up < 640 ? m_mix(0x14FF46, 0x00BE96, (up - 256) * 255 / 384)
                           : m_mix(0x00BE96, 0xA014FF, m_clamp((up - 640) * 255 / 384));
    level = m_clamp(level) * m_smooth(m_clamp((fold - 35) * 2)) / 255;
    level = level * (130 + ray * 125 / 255) / 255 * (110 + swell * 145 / 255) / 255;
    return m_dim(color, level);
}
static int mood_aurora(int s, int row, int col) {
    return m_add(0x00060C, m_add(m_curtain(s, row, col, 21, s / 2),
                                 m_dim(m_curtain(s, row, col, 47, 24000 - s / 3), 170)));
}

/* A band of one color crawls over a blue-violet-red blend, stretching and shrinking */
static int m_march_stop(int i) {
    return i <= 0 ? 0x001EFF : i == 1 ? 0x5A00FF : i == 2 ? 0xDC0075 : 0xFF0000;
}
static int m_march(int s, int row, int col, int band, int more_blue) {
    int pos = col * 256 / 18 + row * 4;
    int at = m_min(more_blue > 0 ? pos * pos / 256 * 13 / 5 : pos * 3, 767);
    int back = m_mix(m_march_stop(at >> 8), m_march_stop((at >> 8) + 1), at & 255);
    int width = 56 + m_tri(s, 463) * 64 / 255;
    int f = (pos + 256 - s * 64 / 81 % 256) % 256;
    return m_dim(m_mix(back, band, m_clamp(128 + m_min(f, width - f) * 255 / 20)), 170);
}
static int mood_android(int s, int row, int col) { return m_march(s, row, col, 0x08FF00, 0); }
static int mood_magenta_flow(int s, int row, int col) { return m_march(s, row, col, 0xFF00FF, 1); }

/* Balls fall and lose height with every bounce, three columns to a ball */
static int mood_bounce(int s, int row, int col) {
    int ball = col / 3, t = s + m_hash(ball + 40) * 2, n = t / 541, f = t % 541;
    int flight = 156, j = 0;
    while (j < 6 && f >= flight) {
        f -= flight;
        flight = flight * 74 / 100;
        j++;
    }
    int q = j < 6 ? f * 255 / flight : 0;
    int height = q * (255 - q) / 64 * flight / 156 * flight / 156;
    int near = m_clamp(255 - m_abs((5 - row) * 255 - height * 5) * 255 / 330);
    int hit = j > 0 && j < 6 ? m_clamp(255 - f * 20) : 0;
    int c = m_mix(m_hue(120 + m_hash(ball + n * 13) * 100 / 255), 0xFFFFFF, hit * 3 / 4);
    return m_add(m_dim(0x1428C8, 22), m_dim(c, near * (col % 3 == 1 ? 255 : 150) / 255));
}

/* The whole board breathes together */
static int mood_breath(int s, int row, int col) {
    return m_dim(0xFFA000, 24 + m_smooth(m_tri(s, 720)) * 146 / 255);
}
static int mood_focus(int s, int row, int col) {
    return m_dim(0xB4DCFF, 26 + m_smooth(m_tri(s, 960)) * 80 / 255);
}

/* 100 * cosine, in twelfths of a turn */
static int m_cos12(int i) {
    int j = i % 12 > 6 ? 12 - i % 12 : i % 12;
    return j == 0   ? 100
           : j == 1 ? 87
           : j == 2 ? 50
           : j == 3 ? 0
           : j == 4 ? -50
           : j == 5 ? -87
                    : -100;
}
/* Rough distance, in tenths of a key */
static int m_dist(int dx, int dy) {
    return m_max(m_abs(dx), m_abs(dy)) + m_min(m_abs(dx), m_abs(dy)) * 2 / 5;
}

/* Rockets climb with a trail, then burst into colored pieces that fly out, fall and fade.
 * Each half has its own two rockets, over its main keys. Positions are in tenths of a key. */
static int mood_fireworks(int s, int row, int col) {
    int half = col < 9 ? 0 : 1, x = col * 10, y = row * 10, c = 0;
    for (int k = 0; k < 2; k++) {
        int period = 310 + k * 34, t = s + k * 165 + half * 83 + 40, n = t / period, f = t % period;
        int seed = half * 90 + k * 41 + n * 17;
        int cx = half * 120 + 12 + m_hash(seed) * 28 / 255, top = 10 + m_hash(seed + 5) * 14 / 255;
        if (f < 84) {
            /* slows down toward the top */
            int left = 84 - f, head = top + (62 - top) * left / 84 * left / 84;
            int side = m_abs(x - cx), below = y - head;
            if (side < 8 && below > -8) {
                int glow = below < 0 ? 255 + below * 30 : 255 - below * 8;
                int hot = m_mix(0xFF5A00, 0xFFF0C8, m_clamp(255 - m_abs(below) * 22));
                c = m_add(c, m_dim(hot, m_clamp(glow) * (8 - side) / 6));
            }
        } else if (f < 290) {
            int a = f - 84, left = m_max(0, 130 - a);
            int spread = 34 - 34 * left / 130 * left / 130, fade = m_clamp(300 - a * 300 / 206);
            int flash = m_clamp(255 - a * 14);
            if (flash > 0) {
                c = m_add(c, m_dim(0xFFFFFF, flash * m_clamp(255 - m_dist(x - cx, y - top) * 11) / 255));
            }
            for (int i = 0; i < 12; i++) {
                int reach = spread * (165 + m_hash(seed + i * 7 + 60) * 90 / 255) / 255;
                int px = cx + m_cos12(i) * reach / 100;
                int py = top + m_cos12(i + 9) * reach / 100 + a * a / 1500;
                int near = 9 - m_dist(x - px, y - py);
                if (near > 0) {
                    int piece = m_hue(m_hash(seed + i * 13 + 30));
                    c = m_add(c, m_dim(piece, fade * m_min(near, 6) / 6));
                }
            }
        }
    }
    return c;
}

/* Position along a clockwise path on one half: thumb keys first, then around the main keys and inward */
static int m_spiral(int row, int col) {
    int left = col < 9 ? 1 : 0;
    if (col > 5 && col < 12) {
        return left > 0 ? 8 - col : col - 9;
    }
    /* turned so that the spiral starts at the corner next to the thumb keys */
    int r = left > 0 ? 5 - row : col - 12, c = left > 0 ? 5 - col : 5 - row;
    int ring = m_min(m_min(r, c), m_min(5 - r, 5 - c)), side = 5 - 2 * ring;
    int along = r == ring       ? c - ring
                : c == 5 - ring ? side + r - ring
                : r == 5 - ring ? 2 * side + 5 - ring - c
                                : 3 * side + 5 - ring - r;
    return 3 + 36 - (side + 1) * (side + 1) + along;
}
/* Comets with a white head spiral clockwise on each half */
static int mood_meteor(int s, int row, int col) {
    int at = m_spiral(row, col) * 10, c = m_dim(0x3014C8, 24);
    for (int k = 0; k < 2; k++) {
        int behind = (s + k * 570 + (col < 9 ? 0 : 285)) % 1140 * 530 / 1140 - 10 - at;
        int g = behind < 0 ? m_clamp(255 + behind * 25) : m_clamp(255 - behind * 255 / 110);
        int comet = m_mix(m_mix(0x7828FF, 0x28A0FF, g), 0xFFFFFF, m_clamp(230 - m_abs(behind) * 20));
        c = m_add(c, m_dim(comet, g * g / 255));
    }
    return c;
}

/* Made-up level bars: the keyboard does not hear the room */
static int mood_music(int s, int row, int col) {
    int up = 5 - row, level = m_noise(col / 2 + 11, s + 4000, 26) * 3 / 4 + m_noise(col / 2 + 71, s, 11) / 4;
    return m_dim(m_mix(0x00DCC8, 0xDC28F0, up * 51), 10 + m_clamp((level - up * 38) * 6) * 185 / 255);
}

/* Dark blue-violet sky, mostly green and teal twinkles, a few white stars */
static int mood_space(int s, int row, int col) {
    int seed = row * 18 + col, period = 144 + m_hash(seed + 7) * 240 / 255;
    int t = s + m_hash(seed + 500) * 3, n = t / period, star = m_smooth(m_tri(t, period));
    int h = m_hash(seed * 5 + n * 23), w = m_noise(col / 3 + row / 2 * 7, s + col * 9, 330);
    int c = h < 140 ? 0x00EB1E : h < 199 ? 0x00AA78 : 0xAAAAAA;
    return m_mix(m_dim(m_mix(0x000222, 0x2800A0, w), 90 + w * 130 / 255), c,
                 m_hash(seed + n * 37) > 140 ? star * star / 255 : 0);
}

/* A green tree with bulbs that never move: every fifth key along diagonal garlands, red and white
   in turn. Each bulb blinks at its own pace. */
static int mood_christmas(int s, int row, int col) {
    int along = col + row * 2, seed = row * 18 + col;
    if (along % 5 == 0) {
        int period = 210 + m_hash(seed + 9) * 130 / 255;
        int on = m_clamp((m_tri(s + m_hash(seed + 300) * 3, period) - 95) * 5);
        int bulb = (along / 5 + row) % 2 == 0 ? 0xFF0600 : 0xDCCDB4;
        return m_dim(bulb, 14 + on * 241 / 255);
    }
    int sway = m_noise(row * 3 + 5, s + col * 70, 400), needle = m_noise(seed + 90, s, 260);
    return m_dim(m_mix(0x00B40A, 0x1EDC00, needle), 48 + sway * 50 / 255 + needle * 30 / 255);
}

/* Strength of the lightning, 0-255: a short flash, then a longer one that fades. Strikes come at
   uneven times, about ten seconds apart. n = which strike. */
static int m_storm(int s, int n) {
    int f = s % 900 - 60 - m_hash(n * 7 + 3) * 2;
    return n % 4 == 1 || f < 0 ? 0
           : f < 18            ? 220
           : f < 36            ? 40
           : f < 60            ? 255
                               : m_max(0, 255 - (f - 60) * 2);
}
/* A carved pumpkin with a candle inside on the main keys of each half, night on the thumb keys, and
   now and then a bolt of lightning down one of the halves */
static int mood_halloween(int s, int row, int col) {
    int half = col < 9 ? 0 : 1, x = half == 0 ? col : 17 - col, n = s / 900, storm = m_storm(s, n), c;
    int candle = 150 + m_noise(half + 31, s + 2000, 34) * 60 / 255 + m_noise(half + 57, s, 13) * 45 / 255;
    if (x > 5) {
        c = m_dim(0x6E00FF, 40 + m_noise(x + row * 5 + 17, s, 300) * 60 / 255);
    } else if (row == 0) {
        c = x == 2 || x == 3 ? m_dim(0x28C800, 110) : m_dim(0x6E00FF, 45);
    } else if ((row == 1 && (x == 1 || x == 4)) || (row == 3 && (x == 0 || x == 5)) ||
               (row == 4 && x > 0 && x < 5)) {
        c = m_dim(0xFFA800, candle);
    } else {
        c = m_dim(0xFF3200, 40 + candle * 50 / 255);
    }
    if (storm > 0) {
        /* the bolt steps at most one key sideways per row */
        int bolt = 2 + m_hash(n * 11) % 2;
        for (int i = 1; i <= row; i++) {
            bolt += m_hash(n * 11 + i) % 3 - 1;
        }
        int hit = m_hash(n * 5 + 1) % 2 == half && x == m_max(0, m_min(5, bolt)) ? 1 : 0;
        c = m_mix(c, hit > 0 ? 0xDCE6FF : 0x3C46A0, hit > 0 ? storm : storm * 200 / 255);
    }
    return c;
}
