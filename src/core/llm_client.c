/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "core/llm_client.h"
#include "core/http_parser.h"
#include "core/base64.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

void llm_image_free(llm_image_t *img) {
    if (!img) return;
    free(img->bytes);
    img->bytes = NULL;
    img->len = 0;
    img->mime[0] = '\0';
    img->filename[0] = '\0';
}

static char *dup_str(const char *s) {
    size_t n = strlen(s);
    char *p = (char *)malloc(n + 1);
    if (p) {
        memcpy(p, s, n + 1);
    }
    return p;
}

static bool is_valid_temperature(const char *s) {
    if (!s) return false;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '\0') return false;
    bool has_digit = false;
    bool has_dot = false;
    while (*s && *s != ' ' && *s != '\t') {
        if (*s >= '0' && *s <= '9') {
            has_digit = true;
        } else if (*s == '.' && !has_dot) {
            has_dot = true;
        } else {
            return false;
        }
        s++;
    }
    return has_digit;
}

static bool use_lmstudio_native_chat(const llm_config_t *cfg) {
    return (cfg->endpoint == LLM_EP_LMSTUDIO) &&
           (cfg->follow_server || cfg->no_history);
}

void llm_config_init_defaults(llm_config_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->endpoint = LLM_EP_LMSTUDIO;
    strcpy(cfg->host_port, "127.0.0.1:1234");
    cfg->max_history_turns = 10;
    cfg->no_history = false;
    cfg->follow_server = true; /* Take advantage of LM Studio stateful by default */
    cfg->thinking = LLM_THINK_AUTO;
    cfg->font_name[0] = '\0';  /* System default applFont */
    cfg->font_size = 12;
    cfg->streaming = true;     /* Real-time streaming enabled by default */
}

static bool contains_ci(const char *haystack, const char *needle) {
    if (!haystack || !needle || !*needle) return false;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0') {
            unsigned char a = (unsigned char)p[i];
            unsigned char b = (unsigned char)needle[i];
            if (a >= 'A' && a <= 'Z') a = (unsigned char)(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = (unsigned char)(b - 'A' + 'a');
            if (a != b) break;
            i++;
        }
        if (i == nlen) return true;
    }
    return false;
}

bool llm_model_supports_thinking(const char *model_id) {
    if (!model_id || model_id[0] == '\0') return false;
    static const char *const k_patterns[] = {
        "thinking", "reason", "qwq", "qwen3", "qwen4", "qwen-3", "qwen-4",
        "deepseek-r1", "r1-", "-r1", "gpt-oss", "gpt-5", "gemma-4", "gemma4",
        "claude-3-7", "claude-3.7", "claude-sonnet-4", "claude-opus-4",
        "claude-haiku-4", "claude-4", "magistral", "nemotron",
        "o1-", "o3-", "o4-"
    };
    for (size_t i = 0; i < sizeof(k_patterns) / sizeof(k_patterns[0]); i++) {
        if (contains_ci(model_id, k_patterns[i])) {
            return true;
        }
    }
    if ((model_id[0] == 'o' || model_id[0] == 'O') &&
        (model_id[1] == '1' || model_id[1] == '3' || model_id[1] == '4') &&
        model_id[2] == '\0') {
        return true;
    }
    return false;
}

const char *llm_endpoint_name(llm_endpoint_t ep) {
    switch (ep) {
        case LLM_EP_OPENAI:    return "OpenAI";
        case LLM_EP_OMLX:      return "oMLX";
        case LLM_EP_LMSTUDIO:  return "LM Studio";
        case LLM_EP_ANTHROPIC: return "Anthropic";
        default:               return "Unknown";
    }
}

void llm_session_init(llm_session_t *sess) {
    memset(sess, 0, sizeof(*sess));
}

void llm_session_clear(llm_session_t *sess) {
    for (size_t i = 0; i < sess->msg_count; i++) {
        free(sess->msgs[i].utf8_text);
        sess->msgs[i].utf8_text = NULL;
    }
    sess->msg_count = 0;
    sess->lmstudio_response_id[0] = '\0';
}

bool llm_session_append(llm_session_t *sess, bool is_user, const char *utf8_text) {
    if (!sess || !utf8_text) return false;

    /* Drop oldest pair if full */
    if (sess->msg_count >= LLM_MAX_STORED_MSGS) {
        size_t drop = (sess->msg_count >= 2) ? 2 : 1;
        for (size_t i = 0; i < drop; i++) {
            free(sess->msgs[i].utf8_text);
        }
        memmove(&sess->msgs[0], &sess->msgs[drop],
                (sess->msg_count - drop) * sizeof(llm_msg_t));
        sess->msg_count -= drop;
    }

    char *copy = dup_str(utf8_text);
    if (!copy) return false;

    sess->msgs[sess->msg_count].is_user = is_user;
    sess->msgs[sess->msg_count].utf8_text = copy;
    sess->msg_count++;
    return true;
}

void llm_session_set_response_id(llm_session_t *sess, const char *resp_id) {
    if (!sess) return;
    if (!resp_id || resp_id[0] == '\0') {
        sess->lmstudio_response_id[0] = '\0';
        return;
    }
    strncpy(sess->lmstudio_response_id, resp_id, LLM_MAX_RESP_ID_LEN - 1);
    sess->lmstudio_response_id[LLM_MAX_RESP_ID_LEN - 1] = '\0';
}

static void append_auth_headers(const llm_config_t *cfg, jbuf_t *req) {
    if (cfg->endpoint == LLM_EP_ANTHROPIC) {
        jbuf_append_str(req, "anthropic-version: 2023-06-01\r\n");
        if (cfg->api_key[0] != '\0') {
            jbuf_append_str(req, "x-api-key: ");
            jbuf_append_str(req, cfg->api_key);
            jbuf_append_str(req, "\r\n");
        }
    } else {
        if (cfg->api_key[0] != '\0') {
            jbuf_append_str(req, "Authorization: Bearer ");
            jbuf_append_str(req, cfg->api_key);
            jbuf_append_str(req, "\r\n");
        }
    }
}

bool llm_build_models_request(const llm_config_t *cfg, jbuf_t *http_req) {
    if (!cfg || !http_req) return false;

    char host[LLM_MAX_HOST_LEN];
    uint16_t port = 80;
    if (!http_parse_host_port(cfg->host_port, host, sizeof(host), &port)) {
        return false;
    }

    jbuf_init(http_req, 256);
    jbuf_append_str(http_req, "GET /v1/models HTTP/1.1\r\n");
    jbuf_append_str(http_req, "Host: ");
    jbuf_append_str(http_req, host);
    if (port != 80) {
        jbuf_append_char(http_req, ':');
        jbuf_append_int(http_req, (long)port);
    }
    jbuf_append_str(http_req, "\r\n");
    jbuf_append_str(http_req, "User-Agent: DKST-LLM-Chat-for-Macintosh/1.0\r\n");
    jbuf_append_str(http_req, "Accept: application/json\r\n");
    append_auth_headers(cfg, http_req);
    jbuf_append_str(http_req, "Connection: close\r\n\r\n");

    return !http_req->oom;
}

static size_t compute_history_start(const llm_config_t *cfg, const llm_session_t *sess) {
    if (!sess || sess->msg_count == 0 || cfg->no_history) {
        return sess ? sess->msg_count : 0;
    }
    if (cfg->follow_server) {
        return 0; /* Send all stored messages; follow server context window/cache */
    }
    int max_turns = cfg->max_history_turns;
    if (max_turns <= 0) {
        return sess->msg_count;
    }
    size_t max_msgs = (size_t)max_turns * 2u;
    if (sess->msg_count <= max_msgs) {
        return 0;
    }
    return sess->msg_count - max_msgs;
}

static bool append_data_url_json_string(jbuf_t *b, const llm_image_t *img) {
    size_t b64_cap = base64_encoded_size(img->len);
    char *b64 = (char *)malloc(b64_cap);
    if (!b64) {
        b->oom = true;
        return false;
    }
    base64_encode(img->bytes, img->len, b64, b64_cap);

    bool ok = jbuf_append_str(b, "\"data:") &&
              jbuf_append_str(b, img->mime[0] ? img->mime : "image/jpeg") &&
              jbuf_append_str(b, ";base64,") &&
              jbuf_append_str(b, b64) &&
              jbuf_append_char(b, '"');
    free(b64);
    return ok;
}

static bool append_raw_b64_json_string(jbuf_t *b, const llm_image_t *img) {
    size_t b64_cap = base64_encoded_size(img->len);
    char *b64 = (char *)malloc(b64_cap);
    if (!b64) {
        b->oom = true;
        return false;
    }
    base64_encode(img->bytes, img->len, b64, b64_cap);

    bool ok = jbuf_append_char(b, '"') &&
              jbuf_append_str(b, b64) &&
              jbuf_append_char(b, '"');
    free(b64);
    return ok;
}

static void build_openai_body(const llm_config_t *cfg,
                              const llm_session_t *sess,
                              const char *user_utf8,
                              const llm_image_t *image_opt,
                              jbuf_t *body) {
    jbuf_append_str(body, "{\"model\":");
    jbuf_append_json_string(body, cfg->model);
    jbuf_append_str(body, cfg->streaming ? ",\"stream\":true" : ",\"stream\":false");

    if (is_valid_temperature(cfg->temperature)) {
        const char *t = cfg->temperature;
        while (*t == ' ' || *t == '\t') t++;
        jbuf_append_str(body, ",\"temperature\":");
        jbuf_append_str(body, t);
    }

    if (cfg->thinking != LLM_THINK_AUTO && llm_model_supports_thinking(cfg->model)) {
        const char *effort = NULL;
        switch (cfg->thinking) {
            case LLM_THINK_OFF:    effort = "none";   break;
            case LLM_THINK_LOW:    effort = "low";    break;
            case LLM_THINK_MEDIUM: effort = "medium"; break;
            case LLM_THINK_HIGH:   effort = "high";   break;
            default: break;
        }
        if (cfg->endpoint == LLM_EP_OMLX) {
            jbuf_append_str(body, cfg->thinking == LLM_THINK_OFF
                            ? ",\"enable_thinking\":false"
                            : ",\"enable_thinking\":true");
        }
        if (effort) {
            jbuf_append_str(body, ",\"reasoning_effort\":\"");
            jbuf_append_str(body, effort);
            jbuf_append_char(body, '"');
        }
    }

    jbuf_append_str(body, ",\"messages\":[");
    bool need_comma = false;

    if (cfg->system_prompt[0] != '\0') {
        jbuf_append_str(body, "{\"role\":\"system\",\"content\":");
        jbuf_append_json_string(body, cfg->system_prompt);
        jbuf_append_char(body, '}');
        need_comma = true;
    }

    if (sess && !cfg->no_history) {
        size_t start = compute_history_start(cfg, sess);
        for (size_t i = start; i < sess->msg_count; i++) {
            if (need_comma) jbuf_append_char(body, ',');
            jbuf_append_str(body, "{\"role\":");
            jbuf_append_str(body, sess->msgs[i].is_user ? "\"user\"" : "\"assistant\"");
            jbuf_append_str(body, ",\"content\":");
            jbuf_append_json_string(body, sess->msgs[i].utf8_text);
            jbuf_append_char(body, '}');
            need_comma = true;
        }
    }

    if (need_comma) jbuf_append_char(body, ',');
    if (image_opt && image_opt->bytes && image_opt->len > 0) {
        jbuf_append_str(body, "{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":");
        jbuf_append_json_string(body, user_utf8);
        jbuf_append_str(body, "},{\"type\":\"image_url\",\"image_url\":{\"url\":");
        append_data_url_json_string(body, image_opt);
        jbuf_append_str(body, "}}]}]}");
    } else {
        jbuf_append_str(body, "{\"role\":\"user\",\"content\":");
        jbuf_append_json_string(body, user_utf8);
        jbuf_append_str(body, "}]}");
    }
}

static void build_lmstudio_native_body(const llm_config_t *cfg,
                                       const llm_session_t *sess,
                                       const char *user_utf8,
                                       const llm_image_t *image_opt,
                                       jbuf_t *body) {
    jbuf_append_str(body, "{\"model\":");
    jbuf_append_json_string(body, cfg->model);

    if (image_opt && image_opt->bytes && image_opt->len > 0) {
        jbuf_append_str(body, ",\"input\":[{\"type\":\"text\",\"content\":");
        jbuf_append_json_string(body, user_utf8);
        jbuf_append_str(body, "},{\"type\":\"image\",\"data_url\":");
        append_data_url_json_string(body, image_opt);
        jbuf_append_str(body, "}]");
    } else {
        jbuf_append_str(body, ",\"input\":");
        jbuf_append_json_string(body, user_utf8);
    }

    if (cfg->streaming) {
        jbuf_append_str(body, ",\"stream\":true");
    }

    if (cfg->system_prompt[0] != '\0') {
        jbuf_append_str(body, ",\"system_prompt\":");
        jbuf_append_json_string(body, cfg->system_prompt);
    }

    if (is_valid_temperature(cfg->temperature)) {
        const char *t = cfg->temperature;
        while (*t == ' ' || *t == '\t') t++;
        jbuf_append_str(body, ",\"temperature\":");
        jbuf_append_str(body, t);
    }

    if (cfg->thinking != LLM_THINK_AUTO && llm_model_supports_thinking(cfg->model)) {
        const char *r = NULL;
        switch (cfg->thinking) {
            case LLM_THINK_OFF:    r = "off";    break;
            case LLM_THINK_LOW:    r = "low";    break;
            case LLM_THINK_MEDIUM: r = "medium"; break;
            case LLM_THINK_HIGH:   r = "high";   break;
            default: break;
        }
        if (r) {
            jbuf_append_str(body, ",\"reasoning\":\"");
            jbuf_append_str(body, r);
            jbuf_append_char(body, '"');
        }
    }

    if (cfg->no_history) {
        jbuf_append_str(body, ",\"store\":false");
    } else if (cfg->follow_server && sess && sess->lmstudio_response_id[0] != '\0') {
        jbuf_append_str(body, ",\"previous_response_id\":");
        jbuf_append_json_string(body, sess->lmstudio_response_id);
    }

    jbuf_append_char(body, '}');
}

static void build_anthropic_body(const llm_config_t *cfg,
                                 const llm_session_t *sess,
                                 const char *user_utf8,
                                 const llm_image_t *image_opt,
                                 jbuf_t *body) {
    bool think_active = (cfg->thinking != LLM_THINK_AUTO &&
                         llm_model_supports_thinking(cfg->model));
    bool think_enabled = (think_active && cfg->thinking != LLM_THINK_OFF);
    long max_tok = 2048;
    long budget_tok = 0;
    if (think_enabled) {
        switch (cfg->thinking) {
            case LLM_THINK_LOW:    budget_tok = 1024;  max_tok = 4096;  break;
            case LLM_THINK_MEDIUM: budget_tok = 4096;  max_tok = 8192;  break;
            case LLM_THINK_HIGH:   budget_tok = 10240; max_tok = 16384; break;
            default: break;
        }
    }

    jbuf_append_str(body, "{\"model\":");
    jbuf_append_json_string(body, cfg->model);
    jbuf_append_str(body, ",\"max_tokens\":");
    jbuf_append_int(body, max_tok);
    if (cfg->streaming) {
        jbuf_append_str(body, ",\"stream\":true");
    }

    if (think_active) {
        if (think_enabled && budget_tok > 0) {
            jbuf_append_str(body, ",\"thinking\":{\"type\":\"enabled\",\"budget_tokens\":");
            jbuf_append_int(body, budget_tok);
            jbuf_append_char(body, '}');
        } else {
            jbuf_append_str(body, ",\"thinking\":{\"type\":\"disabled\"}");
        }
    }

    if (cfg->system_prompt[0] != '\0') {
        jbuf_append_str(body, ",\"system\":");
        jbuf_append_json_string(body, cfg->system_prompt);
    }

    /* Anthropic requires omitting custom temperature when extended thinking is enabled */
    if (!think_enabled && is_valid_temperature(cfg->temperature)) {
        const char *t = cfg->temperature;
        while (*t == ' ' || *t == '\t') t++;
        jbuf_append_str(body, ",\"temperature\":");
        jbuf_append_str(body, t);
    }

    jbuf_append_str(body, ",\"messages\":[");
    bool need_comma = false;

    if (sess && !cfg->no_history) {
        size_t start = compute_history_start(cfg, sess);
        /* Anthropic requires first message in messages[] to be "user" */
        while (start < sess->msg_count && !sess->msgs[start].is_user) {
            start++;
        }
        for (size_t i = start; i < sess->msg_count; i++) {
            if (need_comma) jbuf_append_char(body, ',');
            jbuf_append_str(body, "{\"role\":");
            jbuf_append_str(body, sess->msgs[i].is_user ? "\"user\"" : "\"assistant\"");
            jbuf_append_str(body, ",\"content\":");
            jbuf_append_json_string(body, sess->msgs[i].utf8_text);
            jbuf_append_char(body, '}');
            need_comma = true;
        }
    }

    if (need_comma) jbuf_append_char(body, ',');
    if (image_opt && image_opt->bytes && image_opt->len > 0) {
        jbuf_append_str(body, "{\"role\":\"user\",\"content\":[{\"type\":\"image\",\"source\":{\"type\":\"base64\",\"media_type\":");
        jbuf_append_json_string(body, image_opt->mime[0] ? image_opt->mime : "image/jpeg");
        jbuf_append_str(body, ",\"data\":");
        append_raw_b64_json_string(body, image_opt);
        jbuf_append_str(body, "}},{\"type\":\"text\",\"text\":");
        jbuf_append_json_string(body, user_utf8);
        jbuf_append_str(body, "}]}]}");
    } else {
        jbuf_append_str(body, "{\"role\":\"user\",\"content\":");
        jbuf_append_json_string(body, user_utf8);
        jbuf_append_str(body, "}]}");
    }
}

bool llm_build_chat_request_ex(const llm_config_t *cfg,
                               const llm_session_t *sess,
                               const char *user_utf8,
                               const llm_image_t *image_opt,
                               jbuf_t *http_req) {
    if (!cfg || !user_utf8 || !http_req) return false;

    char host[LLM_MAX_HOST_LEN];
    uint16_t port = 80;
    if (!http_parse_host_port(cfg->host_port, host, sizeof(host), &port)) {
        return false;
    }

    jbuf_t body;
    jbuf_init(&body, image_opt ? (image_opt->len * 2 + 512) : 512);

    const char *path = "/v1/chat/completions";
    if (cfg->endpoint == LLM_EP_ANTHROPIC) {
        path = "/v1/messages";
        build_anthropic_body(cfg, sess, user_utf8, image_opt, &body);
    } else if (use_lmstudio_native_chat(cfg)) {
        path = "/api/v1/chat";
        build_lmstudio_native_body(cfg, sess, user_utf8, image_opt, &body);
    } else {
        path = "/v1/chat/completions";
        build_openai_body(cfg, sess, user_utf8, image_opt, &body);
    }

    if (body.oom) {
        jbuf_free(&body);
        return false;
    }

    jbuf_init(http_req, body.len + 384);
    jbuf_append_str(http_req, "POST ");
    jbuf_append_str(http_req, path);
    jbuf_append_str(http_req, " HTTP/1.1\r\n");
    jbuf_append_str(http_req, "Host: ");
    jbuf_append_str(http_req, host);
    if (port != 80) {
        jbuf_append_char(http_req, ':');
        jbuf_append_int(http_req, (long)port);
    }
    jbuf_append_str(http_req, "\r\n");
    jbuf_append_str(http_req, "User-Agent: DKST-LLM-Chat-for-Macintosh/1.0\r\n");
    jbuf_append_str(http_req, "Content-Type: application/json\r\n");
    jbuf_append_str(http_req, cfg->streaming
                    ? "Accept: text/event-stream, application/json\r\n"
                    : "Accept: application/json\r\n");
    append_auth_headers(cfg, http_req);
    jbuf_append_str(http_req, "Content-Length: ");
    jbuf_append_int(http_req, (long)body.len);
    jbuf_append_str(http_req, "\r\nConnection: close\r\n\r\n");
    jbuf_append_mem(http_req, body.data, body.len);

    jbuf_free(&body);
    return !http_req->oom;
}

bool llm_build_chat_request(const llm_config_t *cfg,
                            const llm_session_t *sess,
                            const char *user_utf8,
                            jbuf_t *http_req) {
    return llm_build_chat_request_ex(cfg, sess, user_utf8, NULL, http_req);
}

bool llm_build_image_gen_request(const llm_config_t *cfg,
                                 const char *prompt_utf8,
                                 jbuf_t *http_req) {
    if (!cfg || !prompt_utf8 || !http_req) return false;

    char host[LLM_MAX_HOST_LEN];
    uint16_t port = 80;
    if (!http_parse_host_port(cfg->host_port, host, sizeof(host), &port)) {
        return false;
    }

    jbuf_t body;
    jbuf_init(&body, 256);
    jbuf_append_str(&body, "{\"model\":");
    jbuf_append_json_string(&body, cfg->model);
    jbuf_append_str(&body, ",\"prompt\":");
    jbuf_append_json_string(&body, prompt_utf8);
    jbuf_append_str(&body, ",\"n\":1,\"response_format\":\"b64_json\"}");
    if (body.oom) {
        jbuf_free(&body);
        return false;
    }

    jbuf_init(http_req, body.len + 384);
    jbuf_append_str(http_req, "POST /v1/images/generations HTTP/1.1\r\n");
    jbuf_append_str(http_req, "Host: ");
    jbuf_append_str(http_req, host);
    if (port != 80) {
        jbuf_append_char(http_req, ':');
        jbuf_append_int(http_req, (long)port);
    }
    jbuf_append_str(http_req, "\r\n");
    jbuf_append_str(http_req, "User-Agent: DKST-LLM-Chat-for-Macintosh/1.0\r\n");
    jbuf_append_str(http_req, "Content-Type: application/json\r\n");
    jbuf_append_str(http_req, cfg->streaming
                    ? "Accept: text/event-stream, application/json\r\n"
                    : "Accept: application/json\r\n");
    append_auth_headers(cfg, http_req);
    jbuf_append_str(http_req, "Content-Length: ");
    jbuf_append_int(http_req, (long)body.len);
    jbuf_append_str(http_req, "\r\nConnection: close\r\n\r\n");
    jbuf_append_mem(http_req, body.data, body.len);

    jbuf_free(&body);
    return !http_req->oom;
}

bool llm_extract_response_image(const char *body, llm_image_t *img_out) {
    if (!body || !img_out) return false;
    memset(img_out, 0, sizeof(*img_out));

    char mime[32] = {0};
    char *b64 = NULL;
    size_t b64_len = 0;
    if (!json_extract_image_b64(body, mime, sizeof(mime), &b64, &b64_len)) {
        return false;
    }

    size_t max_raw = (b64_len * 3u) / 4u + 4u;
    uint8_t *raw = (uint8_t *)malloc(max_raw);
    if (!raw) {
        free(b64);
        return false;
    }

    size_t decoded_len = base64_decode(b64, b64_len, raw, max_raw);
    free(b64);

    if (decoded_len == 0) {
        free(raw);
        return false;
    }

    const char *detected = image_detect_mime(raw, decoded_len);
    const char *final_mime = detected ? detected : (mime[0] ? mime : "image/png");

    img_out->bytes = raw;
    img_out->len = decoded_len;
    strncpy(img_out->mime, final_mime, sizeof(img_out->mime) - 1);
    snprintf(img_out->filename, sizeof(img_out->filename),
             "llm_image.%s", image_mime_to_ext(final_mime));
    return true;
}

bool llm_parse_chat_response(const llm_config_t *cfg,
                             int http_status,
                             const char *body,
                             char *reply_out, size_t reply_cap,
                             char *new_resp_id_out, size_t new_resp_id_cap,
                             char *err_out, size_t err_cap) {
    if (reply_out && reply_cap > 0) reply_out[0] = '\0';
    if (new_resp_id_out && new_resp_id_cap > 0) new_resp_id_out[0] = '\0';
    if (err_out && err_cap > 0) err_out[0] = '\0';

    if (!cfg || !body) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "Empty response from server.");
        }
        return false;
    }

    if (http_status < 200 || http_status >= 300) {
        char api_err[256] = {0};
        if (json_extract_error_message(body, api_err, sizeof(api_err)) && api_err[0] != '\0') {
            if (err_out && err_cap > 0) {
                snprintf(err_out, err_cap, "HTTP %d: %s", http_status, api_err);
            }
        } else if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "HTTP error %d", http_status);
        }
        return false;
    }

    bool ok = false;
    if (cfg->endpoint == LLM_EP_ANTHROPIC) {
        ok = json_extract_anthropic_content(body, reply_out, reply_cap);
    } else if (use_lmstudio_native_chat(cfg)) {
        ok = json_extract_lmstudio_chat(body, reply_out, reply_cap,
                                        new_resp_id_out, new_resp_id_cap);
    } else {
        ok = json_extract_openai_content(body, reply_out, reply_cap);
    }

    if (!ok && err_out && err_cap > 0) {
        char api_err[256] = {0};
        if (json_extract_error_message(body, api_err, sizeof(api_err)) && api_err[0] != '\0') {
            snprintf(err_out, err_cap, "API error: %s", api_err);
        } else {
            snprintf(err_out, err_cap, "Failed to parse JSON response.");
        }
    }
    return ok;
}
