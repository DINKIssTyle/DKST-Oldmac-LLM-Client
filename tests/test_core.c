/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "core/korean_codec.h"
#include "core/base64.h"
#include "core/json_lite.h"
#include "core/http_parser.h"
#include "core/llm_client.h"
#include "core/sse_parser.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void test_korean_codec(void) {
    const char *orig_utf8 = "안녕하세요! 올드맥 68k/PPC에서 한글 테스트입니다.\n줄바꿈 123 ABC!";
    char mk[256];
    char back_utf8[256];

    size_t mk_len = utf8_to_mackorean(orig_utf8, strlen(orig_utf8), mk, sizeof(mk));
    assert(mk_len > 0);
    /* Verify LF was converted to Mac CR */
    assert(strchr(mk, '\r') != NULL);
    assert(strchr(mk, '\n') == NULL);

    size_t u8_len = mackorean_to_utf8(mk, mk_len, back_utf8, sizeof(back_utf8));
    assert(u8_len == strlen(orig_utf8));
    assert(strcmp(orig_utf8, back_utf8) == 0);

    /* Unsupported emoji should safely turn into '?' without corrupting surrounding Korean */
    const char *with_emoji = "한글😀테스트";
    char mk2[64];
    char back2[64];
    size_t mk2_len = utf8_to_mackorean(with_emoji, strlen(with_emoji), mk2, sizeof(mk2));
    mackorean_to_utf8(mk2, mk2_len, back2, sizeof(back2));
    assert(strcmp(back2, "한글?테스트") == 0);

    printf("[PASS] test_korean_codec\n");
}

static void test_http_parser(void) {
    char host[64];
    uint16_t port = 0;

    assert(http_parse_host_port("192.168.0.10:1234", host, sizeof(host), &port));
    assert(strcmp(host, "192.168.0.10") == 0 && port == 1234);

    assert(http_parse_host_port("http://my-mac.local:8000/", host, sizeof(host), &port));
    assert(strcmp(host, "my-mac.local") == 0 && port == 8000);

    assert(http_parse_host_port("10.0.0.5", host, sizeof(host), &port));
    assert(strcmp(host, "10.0.0.5") == 0 && port == 80);

    /* Standard Content-Length response */
    const char *raw_std =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: application/json\r\n"
        "Content-Length: 13\r\n"
        "\r\n"
        "{\"ok\":\"true\"}";
    http_response_t resp;
    assert(http_parse_response(raw_std, strlen(raw_std), &resp));
    assert(resp.status_code == 200);
    assert(strcmp(resp.body, "{\"ok\":\"true\"}") == 0);
    http_response_free(&resp);

    /* Chunked response */
    const char *raw_chunked =
        "HTTP/1.1 200 OK\r\n"
        "Transfer-Encoding: chunked\r\n"
        "\r\n"
        "5\r\nhello\r\n"
        "6\r\n world\r\n"
        "0\r\n\r\n";
    assert(http_parse_response(raw_chunked, strlen(raw_chunked), &resp));
    assert(resp.status_code == 200);
    assert(strcmp(resp.body, "hello world") == 0);
    http_response_free(&resp);

    printf("[PASS] test_http_parser\n");
}

static void test_json_extractors(void) {
    char out[256];
    char resp_id[64];

    /* OpenAI + \uXXXX Korean escape */
    const char *oa = "{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":\"\\uAC00\\uB098\\uB2E4\\nOK\"}}]}";
    assert(json_extract_openai_content(oa, out, sizeof(out)));
    assert(strcmp(out, "가나다\nOK") == 0);

    /* LM Studio native /api/v1/chat */
    const char *lms =
        "{\"model_instance_id\":\"qwen\",\"output\":[{\"type\":\"reasoning\",\"content\":\"think\"},"
        "{\"type\":\"message\",\"content\":\"파란색이라고 하셨습니다.\"}],\"response_id\":\"resp_abc123\"}";
    assert(json_extract_lmstudio_chat(lms, out, sizeof(out), resp_id, sizeof(resp_id)));
    assert(strcmp(out, "파란색이라고 하셨습니다.") == 0);
    assert(strcmp(resp_id, "resp_abc123") == 0);

    /* Anthropic /v1/messages */
    const char *anth = "{\"content\":[{\"type\":\"text\",\"text\":\"안녕하세요 클로드입니다.\"}]}";
    assert(json_extract_anthropic_content(anth, out, sizeof(out)));
    assert(strcmp(out, "안녕하세요 클로드입니다.") == 0);

    /* /v1/models */
    const char *models_json = "{\"data\":[{\"id\":\"gpt-4o\"},{\"id\":\"qwen3-8b\"},{\"id\":\"claude-sonnet\"}]}";
    char models[8][64];
    size_t n = json_extract_models(models_json, (char *)models, 8, 64);
    assert(n == 3);
    assert(strcmp(models[0], "gpt-4o") == 0);
    assert(strcmp(models[1], "qwen3-8b") == 0);
    assert(strcmp(models[2], "claude-sonnet") == 0);

    printf("[PASS] test_json_extractors\n");
}

static void test_llm_client_modes(void) {
    llm_config_t cfg;
    llm_session_t sess;
    jbuf_t req;

    /* 1. LM Studio + Follow Server (Stateful /api/v1/chat + previous_response_id) */
    llm_config_init_defaults(&cfg);
    cfg.endpoint = LLM_EP_LMSTUDIO;
    strcpy(cfg.host_port, "192.168.0.10:1234");
    strcpy(cfg.model, "qwen2.5-7b");
    strcpy(cfg.system_prompt, "한국어로 답하세요.");
    cfg.temperature[0] = '\0'; /* Auto: must omit temperature */
    cfg.follow_server = true;
    cfg.no_history = false;

    llm_session_init(&sess);
    llm_session_set_response_id(&sess, "resp_prev_999");

    assert(llm_build_chat_request(&cfg, &sess, "이전 색깔이 뭐였죠?", &req));
    assert(strstr(req.data, "POST /api/v1/chat HTTP/1.1") != NULL);
    assert(strstr(req.data, "\"previous_response_id\":\"resp_prev_999\"") != NULL);
    assert(strstr(req.data, "\"system_prompt\":\"한국어로 답하세요.\"") != NULL);
    assert(strstr(req.data, "\"temperature\"") == NULL);
    jbuf_free(&req);

    /* 2. LM Studio + No History (store: false, no previous_response_id) */
    cfg.follow_server = false;
    cfg.no_history = true;
    assert(llm_build_chat_request(&cfg, &sess, "단발 질문", &req));
    assert(strstr(req.data, "POST /api/v1/chat HTTP/1.1") != NULL);
    assert(strstr(req.data, "\"store\":false") != NULL);
    assert(strstr(req.data, "previous_response_id") == NULL);
    jbuf_free(&req);

    /* 3. LM Studio + Max History = 1 turn (uses /v1/chat/completions with exact slicing) */
    cfg.follow_server = false;
    cfg.no_history = false;
    cfg.max_history_turns = 1;
    strcpy(cfg.temperature, "0.7");
    llm_session_append(&sess, true, "turn1_user");
    llm_session_append(&sess, false, "turn1_ai");
    llm_session_append(&sess, true, "turn2_user");
    llm_session_append(&sess, false, "turn2_ai");

    assert(llm_build_chat_request(&cfg, &sess, "turn3_user", &req));
    assert(strstr(req.data, "POST /v1/chat/completions HTTP/1.1") != NULL);
    assert(strstr(req.data, "\"temperature\":0.7") != NULL);
    assert(strstr(req.data, "turn1_user") == NULL); /* Sliced out */
    assert(strstr(req.data, "turn2_user") != NULL); /* Kept */
    assert(strstr(req.data, "turn3_user") != NULL);
    jbuf_free(&req);

    /* 4. Anthropic + No History + API Key */
    cfg.endpoint = LLM_EP_ANTHROPIC;
    strcpy(cfg.api_key, "sk-ant-test");
    cfg.no_history = true;
    cfg.follow_server = false;
    assert(llm_build_chat_request(&cfg, &sess, "안녕 클로드", &req));
    assert(strstr(req.data, "POST /v1/messages HTTP/1.1") != NULL);
    assert(strstr(req.data, "x-api-key: sk-ant-test\r\n") != NULL);
    assert(strstr(req.data, "anthropic-version: 2023-06-01\r\n") != NULL);
    assert(strstr(req.data, "\"system\":\"한국어로 답하세요.\"") != NULL);
    assert(strstr(req.data, "turn2_user") == NULL);
    jbuf_free(&req);

    /* 5. oMLX + Follow Server (sends full stored history for SSD KV cache) */
    cfg.endpoint = LLM_EP_OMLX;
    strcpy(cfg.host_port, "192.168.0.20:8000");
    cfg.api_key[0] = '\0';
    cfg.no_history = false;
    cfg.follow_server = true;
    assert(llm_build_chat_request(&cfg, &sess, "다음 질문", &req));
    assert(strstr(req.data, "POST /v1/chat/completions HTTP/1.1") != NULL);
    assert(strstr(req.data, "Authorization:") == NULL);
    assert(strstr(req.data, "turn1_user") != NULL);
    assert(strstr(req.data, "turn2_user") != NULL);
    jbuf_free(&req);

    llm_session_clear(&sess);
    printf("[PASS] test_llm_client_modes\n");
}

static void test_image_send_and_receive(void) {
    /* Minimal valid PNG header bytes */
    static const uint8_t fake_png[12] = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D
    };
    const char *mime = image_detect_mime(fake_png, sizeof(fake_png));
    assert(mime != NULL && strcmp(mime, "image/png") == 0);
    assert(strcmp(image_mime_to_ext(mime), "png") == 0);

    char b64[64];
    uint8_t decoded[32];
    size_t b64_len = base64_encode(fake_png, sizeof(fake_png), b64, sizeof(b64));
    assert(b64_len == 16);
    size_t dec_len = base64_decode(b64, b64_len, decoded, sizeof(decoded));
    assert(dec_len == sizeof(fake_png));
    assert(memcmp(decoded, fake_png, sizeof(fake_png)) == 0);

    llm_image_t img;
    memset(&img, 0, sizeof(img));
    img.bytes = (uint8_t *)fake_png;
    img.len = sizeof(fake_png);
    strcpy(img.mime, "image/png");
    strcpy(img.filename, "sample.png");

    llm_config_t cfg;
    llm_session_t sess;
    jbuf_t req;
    llm_session_init(&sess);

    /* 1. LM Studio native Stateful Vision (/api/v1/chat -> input[] with data_url) */
    llm_config_init_defaults(&cfg);
    cfg.endpoint = LLM_EP_LMSTUDIO;
    cfg.follow_server = true;
    strcpy(cfg.model, "qwen2-vl");
    assert(llm_build_chat_request_ex(&cfg, &sess, "이 이미지 설명해줘", &img, &req));
    assert(strstr(req.data, "POST /api/v1/chat HTTP/1.1") != NULL);
    assert(strstr(req.data, "\"type\":\"image\",\"data_url\":\"data:image/png;base64,") != NULL);
    assert(strstr(req.data, b64) != NULL);
    jbuf_free(&req);

    /* 2. OpenAI / oMLX Vision (/v1/chat/completions -> image_url) */
    cfg.endpoint = LLM_EP_OPENAI;
    assert(llm_build_chat_request_ex(&cfg, &sess, "Describe", &img, &req));
    assert(strstr(req.data, "POST /v1/chat/completions HTTP/1.1") != NULL);
    assert(strstr(req.data, "\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/png;base64,") != NULL);
    jbuf_free(&req);

    /* 3. Anthropic Vision (/v1/messages -> source.type=base64) */
    cfg.endpoint = LLM_EP_ANTHROPIC;
    assert(llm_build_chat_request_ex(&cfg, &sess, "Describe", &img, &req));
    assert(strstr(req.data, "POST /v1/messages HTTP/1.1") != NULL);
    assert(strstr(req.data, "\"media_type\":\"image/png\",\"data\":\"") != NULL);
    assert(strstr(req.data, b64) != NULL);
    jbuf_free(&req);

    /* 4. Image generation request (/v1/images/generations) */
    cfg.endpoint = LLM_EP_OPENAI;
    assert(llm_build_image_gen_request(&cfg, "고양이 그림", &req));
    assert(strstr(req.data, "POST /v1/images/generations HTTP/1.1") != NULL);
    assert(strstr(req.data, "\"response_format\":\"b64_json\"") != NULL);
    jbuf_free(&req);

    /* 5. Receive image from /v1/images/generations b64_json */
    char resp_gen[256];
    snprintf(resp_gen, sizeof(resp_gen), "{\"data\":[{\"b64_json\":\"%s\"}]}", b64);
    llm_image_t rx1;
    assert(llm_extract_response_image(resp_gen, &rx1));
    assert(rx1.len == sizeof(fake_png));
    assert(memcmp(rx1.bytes, fake_png, sizeof(fake_png)) == 0);
    assert(strcmp(rx1.mime, "image/png") == 0);
    llm_image_free(&rx1);

    /* 6. Receive image embedded as Data URI in chat response */
    char resp_uri[256];
    snprintf(resp_uri, sizeof(resp_uri),
             "{\"choices\":[{\"message\":{\"content\":\"Here: ![img](data:image/png;base64,%s)\"}}]}", b64);
    llm_image_t rx2;
    assert(llm_extract_response_image(resp_uri, &rx2));
    assert(rx2.len == sizeof(fake_png));
    assert(memcmp(rx2.bytes, fake_png, sizeof(fake_png)) == 0);
    llm_image_free(&rx2);

    printf("[PASS] test_image_send_and_receive\n");
}

static void test_thinking_effort(void) {
    assert(llm_model_supports_thinking("Qwen4-35B-A3B-oQ4e-mtp") == true);
    assert(llm_model_supports_thinking("deepseek-r1-distill-7b") == true);
    assert(llm_model_supports_thinking("claude-sonnet-4-20250514") == true);
    assert(llm_model_supports_thinking("o3-mini") == true);
    assert(llm_model_supports_thinking("gpt-4o") == false);

    llm_config_t cfg;
    llm_session_t sess;
    jbuf_t req;
    llm_session_init(&sess);

    /* 1. oMLX + Qwen4 + High */
    llm_config_init_defaults(&cfg);
    cfg.endpoint = LLM_EP_OMLX;
    strcpy(cfg.model, "Qwen4-35B-A3B-oQ4e-mtp");
    cfg.thinking = LLM_THINK_HIGH;
    assert(llm_build_chat_request(&cfg, &sess, "풀어줘", &req));
    assert(strstr(req.data, "\"enable_thinking\":true") != NULL);
    assert(strstr(req.data, "\"reasoning_effort\":\"high\"") != NULL);
    jbuf_free(&req);

    /* 2. oMLX + Qwen4 + Off */
    cfg.thinking = LLM_THINK_OFF;
    assert(llm_build_chat_request(&cfg, &sess, "간단히 답해", &req));
    assert(strstr(req.data, "\"enable_thinking\":false") != NULL);
    assert(strstr(req.data, "\"reasoning_effort\":\"none\"") != NULL);
    jbuf_free(&req);

    /* 3. LM Studio Stateful + Thinking model + Medium */
    cfg.endpoint = LLM_EP_LMSTUDIO;
    cfg.follow_server = true;
    cfg.thinking = LLM_THINK_MEDIUM;
    assert(llm_build_chat_request(&cfg, &sess, "생각해봐", &req));
    assert(strstr(req.data, "POST /api/v1/chat HTTP/1.1") != NULL);
    assert(strstr(req.data, "\"reasoning\":\"medium\"") != NULL);
    jbuf_free(&req);

    /* 4. Non-thinking model must omit reasoning field */
    strcpy(cfg.model, "llama-3.1-8b");
    assert(llm_build_chat_request(&cfg, &sess, "안녕", &req));
    assert(strstr(req.data, "\"reasoning\"") == NULL);
    jbuf_free(&req);

    /* 5. Anthropic + Claude 4 + Low */
    cfg.endpoint = LLM_EP_ANTHROPIC;
    strcpy(cfg.model, "claude-sonnet-4-20250514");
    strcpy(cfg.temperature, "0.5"); /* Must be omitted when thinking enabled */
    cfg.thinking = LLM_THINK_LOW;
    assert(llm_build_chat_request(&cfg, &sess, "분석해줘", &req));
    assert(strstr(req.data, "\"thinking\":{\"type\":\"enabled\",\"budget_tokens\":1024}") != NULL);
    assert(strstr(req.data, "\"max_tokens\":4096") != NULL);
    assert(strstr(req.data, "\"temperature\"") == NULL);
    jbuf_free(&req);

    printf("[PASS] test_thinking_effort\n");
}

typedef struct {
    int  thinking_hits;
    int  delta_hits;
    char out[256];
} sse_test_acc_t;

static void sse_test_think(void *ctx) {
    ((sse_test_acc_t *)ctx)->thinking_hits++;
}

static void sse_test_delta(const char *d, size_t len, void *ctx) {
    sse_test_acc_t *a = (sse_test_acc_t *)ctx;
    a->delta_hits++;
    strncat(a->out, d, len);
}

static void test_sse_streaming(void) {
    llm_config_t cfg;
    sse_parser_t p;
    sse_test_acc_t acc;

    /* 1. oMLX / OpenAI chunked SSE with reasoning_content + Korean delta */
    llm_config_init_defaults(&cfg);
    cfg.endpoint = LLM_EP_OMLX;
    memset(&acc, 0, sizeof(acc));
    sse_parser_init(&p, &cfg, sse_test_delta, sse_test_think, &acc);

    const char *c1 = "data: {\"choices\":[{\"delta\":{\"reasoning_content\":\"hmm\"}}]}\n\n";
    const char *c2 = "data: {\"choices\":[{\"delta\":{\"content\":\"안녕\"}}]}\n\n";
    const char *c3 = "data: {\"choices\":[{\"delta\":{\"content\":\"하세요!\"}}]}\n\n";
    char sse_omlx[512];
    snprintf(sse_omlx, sizeof(sse_omlx),
             "HTTP/1.1 200 OK\r\n"
             "Content-Type: text/event-stream\r\n"
             "Transfer-Encoding: chunked\r\n\r\n"
             "%x\r\n%s\r\n%x\r\n%s\r\n%x\r\n%s\r\n0\r\n\r\n",
             (unsigned)strlen(c1), c1,
             (unsigned)strlen(c2), c2,
             (unsigned)strlen(c3), c3);
    /* Feed byte-by-byte in small slices to test split boundaries */
    size_t slen = strlen(sse_omlx);
    for (size_t i = 0; i < slen; i += 7) {
        size_t n = (i + 7 <= slen) ? 7 : (slen - i);
        sse_parser_feed(&p, sse_omlx + i, n);
    }
    sse_parser_finish(&p);
    assert(p.http_status == 200);
    assert(acc.thinking_hits >= 1);
    assert(acc.delta_hits == 2);
    assert(strcmp(acc.out, "안녕하세요!") == 0);
    sse_parser_free(&p);

    /* 2. LM Studio native /api/v1/chat SSE (reasoning.delta + message.delta + chat.end) */
    cfg.endpoint = LLM_EP_LMSTUDIO;
    cfg.follow_server = true;
    memset(&acc, 0, sizeof(acc));
    sse_parser_init(&p, &cfg, sse_test_delta, sse_test_think, &acc);

    const char *sse_lms =
        "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n\r\n"
        "event: reasoning.delta\ndata: {\"type\":\"reasoning.delta\",\"content\":\"step1\"}\n\n"
        "event: message.delta\ndata: {\"type\":\"message.delta\",\"content\":\"반갑\"}\n\n"
        "event: message.delta\ndata: {\"type\":\"message.delta\",\"content\":\"습니다\"}\n\n"
        "event: chat.end\ndata: {\"type\":\"chat.end\",\"result\":{\"response_id\":\"resp_stream_77\"}}\n\n";
    sse_parser_feed(&p, sse_lms, strlen(sse_lms));
    sse_parser_finish(&p);
    assert(acc.thinking_hits >= 1);
    assert(strcmp(acc.out, "반갑습니다") == 0);
    assert(strcmp(p.response_id, "resp_stream_77") == 0);
    sse_parser_free(&p);

    /* 3. Anthropic SSE (thinking_delta + text_delta) */
    cfg.endpoint = LLM_EP_ANTHROPIC;
    memset(&acc, 0, sizeof(acc));
    sse_parser_init(&p, &cfg, sse_test_delta, sse_test_think, &acc);

    const char *sse_anth =
        "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n\r\n"
        "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"delta\":{\"type\":\"thinking_delta\",\"thinking\":\"...\"}}\n\n"
        "event: content_block_delta\ndata: {\"type\":\"content_block_delta\",\"delta\":{\"type\":\"text_delta\",\"text\":\"클로드 응답\"}}\n\n";
    sse_parser_feed(&p, sse_anth, strlen(sse_anth));
    sse_parser_finish(&p);
    assert(acc.thinking_hits >= 1);
    assert(strcmp(acc.out, "클로드 응답") == 0);
    sse_parser_free(&p);

    printf("[PASS] test_sse_streaming\n");
}

int main(void) {
    test_korean_codec();
    test_http_parser();
    test_json_extractors();
    test_llm_client_modes();
    test_image_send_and_receive();
    test_thinking_effort();
    test_sse_streaming();
    printf("All DKST LLM Chat for Macintosh core tests passed!\n");
    return 0;
}
