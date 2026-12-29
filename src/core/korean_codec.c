/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "core/korean_codec.h"
#include "core/ksx1001_table.h"

static uint16_t ksx_bsearch(const ksx_pair_t *table, size_t n, uint16_t key) {
    size_t lo = 0;
    size_t hi = n;
    while (lo < hi) {
        size_t mid = lo + ((hi - lo) >> 1);
        uint16_t k = table[mid].key;
        if (k == key) {
            return table[mid].val;
        } else if (k < key) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return 0;
}

size_t utf8_encode_codepoint(uint32_t cp, char *out) {
    if (cp <= 0x7Fu) {
        out[0] = (char)cp;
        return 1;
    } else if (cp <= 0x7FFu) {
        out[0] = (char)(0xC0u | (cp >> 6));
        out[1] = (char)(0x80u | (cp & 0x3Fu));
        return 2;
    } else if (cp <= 0xFFFFu) {
        out[0] = (char)(0xE0u | (cp >> 12));
        out[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[2] = (char)(0x80u | (cp & 0x3Fu));
        return 3;
    } else if (cp <= 0x10FFFFu) {
        out[0] = (char)(0xF0u | (cp >> 18));
        out[1] = (char)(0x80u | ((cp >> 12) & 0x3Fu));
        out[2] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
        out[3] = (char)(0x80u | (cp & 0x3Fu));
        return 4;
    }
    return 0;
}

size_t utf8_decode_codepoint(const char *s, size_t len, uint32_t *out_cp) {
    if (len == 0) {
        *out_cp = 0;
        return 0;
    }
    unsigned char b0 = (unsigned char)s[0];
    if (b0 < 0x80u) {
        *out_cp = b0;
        return 1;
    }
    if ((b0 & 0xE0u) == 0xC0u && len >= 2) {
        unsigned char b1 = (unsigned char)s[1];
        if ((b1 & 0xC0u) == 0x80u) {
            *out_cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(b1 & 0x3Fu);
            return 2;
        }
    } else if ((b0 & 0xF0u) == 0xE0u && len >= 3) {
        unsigned char b1 = (unsigned char)s[1];
        unsigned char b2 = (unsigned char)s[2];
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
            *out_cp = ((uint32_t)(b0 & 0x0Fu) << 12) |
                      ((uint32_t)(b1 & 0x3Fu) << 6) |
                      (uint32_t)(b2 & 0x3Fu);
            return 3;
        }
    } else if ((b0 & 0xF8u) == 0xF0u && len >= 4) {
        unsigned char b1 = (unsigned char)s[1];
        unsigned char b2 = (unsigned char)s[2];
        unsigned char b3 = (unsigned char)s[3];
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u &&
            (b3 & 0xC0u) == 0x80u) {
            *out_cp = ((uint32_t)(b0 & 0x07u) << 18) |
                      ((uint32_t)(b1 & 0x3Fu) << 12) |
                      ((uint32_t)(b2 & 0x3Fu) << 6) |
                      (uint32_t)(b3 & 0x3Fu);
            return 4;
        }
    }
    *out_cp = '?';
    return 1;
}

size_t utf8_to_mackorean(const char *utf8, size_t utf8_len,
                         char *out, size_t out_cap) {
    if (!out || out_cap == 0) {
        return 0;
    }
    size_t i = 0;
    size_t w = 0;
    size_t max_w = out_cap - 1;

    while (i < utf8_len && w < max_w) {
        uint32_t cp = 0;
        size_t consumed = utf8_decode_codepoint(utf8 + i, utf8_len - i, &cp);
        if (consumed == 0) {
            break;
        }
        i += consumed;

        if (cp == '\r') {
            /* Collapse CRLF into single Mac CR */
            if (i < utf8_len && utf8[i] == '\n') {
                i++;
            }
            out[w++] = '\r';
        } else if (cp == '\n') {
            out[w++] = '\r';
        } else if (cp < 0x80u) {
            out[w++] = (char)cp;
        } else if (cp == 0x20A9u) {
            /* Won sign: MacKorean maps 0xA3DC or ASCII backslash depending on font; use KS X 1001 Won */
            if (w + 2 <= max_w) {
                out[w++] = (char)0xA3;
                out[w++] = (char)0xDC;
            } else {
                break;
            }
        } else if (cp <= 0xFFFFu) {
            uint16_t euc = ksx_bsearch(k_ucs_to_euc, KSX1001_TABLE_LEN, (uint16_t)cp);
            if (euc != 0) {
                if (w + 2 <= max_w) {
                    out[w++] = (char)(euc >> 8);
                    out[w++] = (char)(euc & 0xFFu);
                } else {
                    break;
                }
            } else {
                /* Safe ASCII fallback for unsupported characters (e.g. emoji, rare Hanja) */
                out[w++] = '?';
            }
        } else {
            out[w++] = '?';
        }
    }

    out[w] = '\0';
    return w;
}

size_t mackorean_to_utf8(const char *mk, size_t mk_len,
                         char *out, size_t out_cap) {
    if (!out || out_cap == 0) {
        return 0;
    }
    size_t i = 0;
    size_t w = 0;
    size_t max_w = out_cap - 1;

    while (i < mk_len && w < max_w) {
        unsigned char b0 = (unsigned char)mk[i];
        if (b0 < 0x80u) {
            i++;
            if (b0 == '\r') {
                if (i < mk_len && mk[i] == '\n') {
                    i++;
                }
                out[w++] = '\n';
            } else {
                out[w++] = (char)b0;
            }
        } else if (i + 1 < mk_len) {
            unsigned char b1 = (unsigned char)mk[i + 1];
            uint16_t key = (uint16_t)(((uint16_t)b0 << 8) | b1);
            uint16_t ucs = ksx_bsearch(k_euc_to_ucs, KSX1001_TABLE_LEN, key);
            i += 2;

            char tmp[4];
            size_t n = utf8_encode_codepoint(ucs ? (uint32_t)ucs : (uint32_t)'?', tmp);
            if (w + n <= max_w) {
                for (size_t k = 0; k < n; k++) {
                    out[w++] = tmp[k];
                }
            } else {
                break;
            }
        } else {
            /* Trailing incomplete multibyte lead byte */
            i++;
            out[w++] = '?';
        }
    }

    out[w] = '\0';
    return w;
}
