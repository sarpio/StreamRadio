/*
 * SPDX-FileCopyrightText: 2026 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdlib.h>
#include <string.h>
#include "unity.h"
#include "esp_rmaker_cmd_resp.h"

#define TEST_CMD        0x1001
#define TEST_ROLE       ESP_RMAKER_USER_ROLE_PRIMARY_USER
#define TEST_RESPONSE   "ok"

/* What the test command handler last received */
static struct {
    int calls;
    esp_rmaker_cmd_ctx_t ctx;
    size_t data_len;
    uint8_t data[400];
} s_seen;

static esp_err_t test_cmd_handler(const void *in_data, size_t in_len, void **out_data, size_t *out_len,
                                  esp_rmaker_cmd_ctx_t *ctx, void *priv)
{
    s_seen.calls++;
    s_seen.ctx = *ctx;
    s_seen.data_len = in_len;
    if (in_len && in_len <= sizeof(s_seen.data)) {
        memcpy(s_seen.data, in_data, in_len);
    }
    *out_data = strdup(TEST_RESPONSE);
    *out_len = strlen(TEST_RESPONSE);
    return *out_data ? ESP_OK : ESP_ERR_NO_MEM;
}

/* Register the test command once, and clear what the handler saw */
static void test_cmd_reset(void)
{
    static bool registered;
    if (!registered) {
        TEST_ASSERT_EQUAL(ESP_OK, esp_rmaker_cmd_register(TEST_CMD, TEST_ROLE, test_cmd_handler, true, NULL));
        registered = true;
    }
    memset(&s_seen, 0, sizeof(s_seen));
}

/* Append a TLV to buf at *pos */
static void put_tlv(uint8_t *buf, size_t *pos, uint8_t type, const void *val, uint8_t len)
{
    buf[(*pos)++] = type;
    buf[(*pos)++] = len;
    memcpy(&buf[*pos], val, len);
    *pos += len;
}

/* Append the request ID, user role and command TLVs */
static void put_request_header(uint8_t *buf, size_t *pos, const char *req_id)
{
    uint8_t role = TEST_ROLE;
    uint8_t cmd[2] = { TEST_CMD & 0xff, TEST_CMD >> 8 };
    put_tlv(buf, pos, ESP_RMAKER_TLV_TYPE_REQ_ID, req_id, strlen(req_id));
    put_tlv(buf, pos, ESP_RMAKER_TLV_TYPE_USER_ROLE, &role, sizeof(role));
    put_tlv(buf, pos, ESP_RMAKER_TLV_TYPE_CMD, cmd, sizeof(cmd));
}

/* Copy len bytes to a heap buffer of exactly that size, so that ASan catches any read past it */
static uint8_t *dup_exact(const uint8_t *buf, size_t len)
{
    uint8_t *copy = malloc(len);
    TEST_ASSERT_NOT_NULL(copy);
    memcpy(copy, buf, len);
    return copy;
}

/* Find a single-segment TLV in a response. Returns its value, or NULL if it is not there. */
static const uint8_t *find_tlv(const void *buf, size_t len, uint8_t type, uint8_t *val_len)
{
    const uint8_t *p = buf;
    size_t pos = 0;
    while (pos + 2 <= len && pos + 2 + p[pos + 1] <= len) {
        if (p[pos] == type) {
            *val_len = p[pos + 1];
            return &p[pos + 2];
        }
        pos += 2 + p[pos + 1];
    }
    return NULL;
}

/* Run the command handler on a copy of the input, and check the status of the response */
static void run_cmd(const uint8_t *in, size_t in_len, uint8_t status, void **out, size_t *out_len)
{
    uint8_t *input = dup_exact(in, in_len);
    TEST_ASSERT_EQUAL(ESP_OK, esp_rmaker_cmd_response_handler(input, in_len, out, out_len));
    free(input);
    TEST_ASSERT_NOT_NULL(*out);

    uint8_t len = 0;
    const uint8_t *val = find_tlv(*out, *out_len, ESP_RMAKER_TLV_TYPE_STATUS, &len);
    TEST_ASSERT_NOT_NULL(val);
    TEST_ASSERT_EQUAL(1, len);
    TEST_ASSERT_EQUAL(status, val[0]);
}

/* Check that the response carries the given request ID */
static void check_resp_req_id(const void *out, size_t out_len, const char *req_id)
{
    uint8_t len = 0;
    const uint8_t *val = find_tlv(out, out_len, ESP_RMAKER_TLV_TYPE_REQ_ID, &len);
    TEST_ASSERT_NOT_NULL(val);
    TEST_ASSERT_EQUAL(strlen(req_id), len);
    TEST_ASSERT_EQUAL_MEMORY(req_id, val, len);
}

TEST_CASE("A valid command reaches its handler", "[cmd_resp]")
{
    test_cmd_reset();
    uint8_t in[64];
    size_t in_len = 0;
    put_request_header(in, &in_len, "req-1");
    put_tlv(in, &in_len, ESP_RMAKER_TLV_TYPE_DATA, "hello", 5);

    void *out = NULL;
    size_t out_len = 0;
    run_cmd(in, in_len, ESP_RMAKER_CMD_STATUS_SUCCESS, &out, &out_len);

    TEST_ASSERT_EQUAL(1, s_seen.calls);
    TEST_ASSERT_EQUAL_STRING("req-1", s_seen.ctx.req_id);
    TEST_ASSERT_EQUAL(TEST_ROLE, s_seen.ctx.user_role);
    TEST_ASSERT_EQUAL(TEST_CMD, s_seen.ctx.cmd);
    TEST_ASSERT_EQUAL(5, s_seen.data_len);
    TEST_ASSERT_EQUAL_MEMORY("hello", s_seen.data, 5);

    check_resp_req_id(out, out_len, "req-1");
    uint8_t len = 0;
    const uint8_t *val = find_tlv(out, out_len, ESP_RMAKER_TLV_TYPE_DATA, &len);
    TEST_ASSERT_NOT_NULL(val);
    TEST_ASSERT_EQUAL(strlen(TEST_RESPONSE), len);
    TEST_ASSERT_EQUAL_MEMORY(TEST_RESPONSE, val, len);
    free(out);
}

TEST_CASE("Data longer than 255 bytes is reassembled", "[cmd_resp]")
{
    test_cmd_reset();
    uint8_t data[300];
    for (size_t i = 0; i < sizeof(data); i++) {
        data[i] = (uint8_t)i;
    }
    /* A command and a response share the TLV format, so the payload builder can make the input */
    void *in = NULL;
    size_t in_len = 0;
    TEST_ASSERT_EQUAL(ESP_OK, esp_rmaker_cmd_prepare_payload("req-2", TEST_ROLE, 0, TEST_CMD,
                                                             data, sizeof(data), &in, &in_len));
    void *out = NULL;
    size_t out_len = 0;
    run_cmd(in, in_len, ESP_RMAKER_CMD_STATUS_SUCCESS, &out, &out_len);
    free(in);
    free(out);

    TEST_ASSERT_EQUAL(1, s_seen.calls);
    TEST_ASSERT_EQUAL(sizeof(data), s_seen.data_len);
    TEST_ASSERT_EQUAL_MEMORY(data, s_seen.data, sizeof(data));
}

TEST_CASE("A 32-character request ID is NULL terminated", "[cmd_resp]")
{
    test_cmd_reset();
    char req_id[REQ_ID_LEN + 1];
    memset(req_id, 'a', REQ_ID_LEN);
    req_id[REQ_ID_LEN] = '\0';
    /* The user role follows the request ID in the context, so a missing terminator runs into it */
    uint8_t in[64];
    size_t in_len = 0;
    put_request_header(in, &in_len, req_id);

    void *out = NULL;
    size_t out_len = 0;
    run_cmd(in, in_len, ESP_RMAKER_CMD_STATUS_SUCCESS, &out, &out_len);

    TEST_ASSERT_EQUAL(1, s_seen.calls);
    TEST_ASSERT_EQUAL_STRING(req_id, s_seen.ctx.req_id);
    check_resp_req_id(out, out_len, req_id);
    free(out);
}

TEST_CASE("A request ID over 32 characters is rejected", "[cmd_resp]")
{
    test_cmd_reset();
    char req_id[REQ_ID_LEN + 2];
    memset(req_id, 'a', REQ_ID_LEN + 1);
    req_id[REQ_ID_LEN + 1] = '\0';
    uint8_t in[64];
    size_t in_len = 0;
    put_request_header(in, &in_len, req_id);

    void *out = NULL;
    size_t out_len = 0;
    run_cmd(in, in_len, ESP_RMAKER_CMD_STATUS_CMD_INVALID, &out, &out_len);
    free(out);

    TEST_ASSERT_EQUAL(0, s_seen.calls);
}

TEST_CASE("A trailing byte after the last TLV is not read past", "[cmd_resp]")
{
    test_cmd_reset();
    uint8_t in[64];
    size_t in_len = 0;
    put_request_header(in, &in_len, "req-3");
    /* A lone type byte with no length byte after it */
    in[in_len++] = ESP_RMAKER_TLV_TYPE_DATA;

    void *out = NULL;
    size_t out_len = 0;
    run_cmd(in, in_len, ESP_RMAKER_CMD_STATUS_SUCCESS, &out, &out_len);
    free(out);

    TEST_ASSERT_EQUAL(1, s_seen.calls);
    TEST_ASSERT_EQUAL_STRING("req-3", s_seen.ctx.req_id);
    TEST_ASSERT_EQUAL(0, s_seen.data_len);
}

TEST_CASE("Parsing a response with an unknown status", "[cmd_resp]")
{
    void *resp = NULL;
    size_t resp_len = 0;
    TEST_ASSERT_EQUAL(ESP_OK, esp_rmaker_cmd_prepare_payload("req-4", 0, 250, TEST_CMD, NULL, 0, &resp, &resp_len));
    TEST_ASSERT_EQUAL(ESP_OK, esp_rmaker_cmd_resp_parse_response(resp, resp_len, NULL));
    free(resp);
}

TEST_CASE("Parsing a response with data that fills the parse buffer", "[cmd_resp]")
{
    /* esp_rmaker_cmd_resp_parse_response() prints up to 199 bytes of data */
    for (size_t data_len = 199; data_len <= 200; data_len++) {
        uint8_t data[200];
        memset(data, 'x', sizeof(data));
        void *resp = NULL;
        size_t resp_len = 0;
        TEST_ASSERT_EQUAL(ESP_OK, esp_rmaker_cmd_prepare_payload("req-5", 0, ESP_RMAKER_CMD_STATUS_SUCCESS, TEST_CMD,
                                                                 data, data_len, &resp, &resp_len));
        TEST_ASSERT_EQUAL(ESP_OK, esp_rmaker_cmd_resp_parse_response(resp, resp_len, NULL));
        free(resp);
    }
}
