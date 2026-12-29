/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#ifndef KOREAN_CODEC_H
#define KOREAN_CODEC_H

#include <stddef.h>
#include <stdint.h>

/*
 * Encodes a Unicode codepoint (U+0000..U+10FFFF) into UTF-8.
 * Returns number of bytes written (1..4), or 0 on invalid codepoint.
 * Caller must ensure 'out' has at least 4 bytes.
 */
size_t utf8_encode_codepoint(uint32_t cp, char *out);

/*
 * Decodes one UTF-8 character starting at s[0..len-1].
 * Stores decoded codepoint into *out_cp and returns bytes consumed (1..4).
 */
size_t utf8_decode_codepoint(const char *s, size_t len, uint32_t *out_cp);

/*
 * Converts UTF-8 text (LF or CRLF line endings) into Classic Mac OS
 * MacKorean (EUC-KR / KS X 1001) text with CR ('\r') line endings.
 * Always NUL-terminates 'out' if out_cap > 0.
 * Returns number of bytes written (excluding NUL).
 */
size_t utf8_to_mackorean(const char *utf8, size_t utf8_len,
                         char *out, size_t out_cap);

/*
 * Converts Classic Mac OS MacKorean (EUC-KR / KS X 1001) text with CR ('\r')
 * line endings into UTF-8 text with LF ('\n') line endings.
 * Always NUL-terminates 'out' if out_cap > 0.
 * Returns number of bytes written (excluding NUL).
 */
size_t mackorean_to_utf8(const char *mk, size_t mk_len,
                         char *out, size_t out_cap);

#endif /* KOREAN_CODEC_H */
