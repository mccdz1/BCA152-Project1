#include "encoding.h"
#include "../components/notifications/http_response.h"
#include <assert.h>
#include <stdio.h>

static void test_encoding(void) {
    assert(!valid_discord_webhook(""));
    assert(!valid_discord_webhook("https://discord.com/api/webhooks/"));
    assert(!valid_discord_webhook("https://example.com/api/webhooks/42/example"));
    assert(!valid_discord_webhook("https://discord.com/api/webhooks/42/"));
    assert(!valid_discord_webhook("https://discord.com/api/webhooks/42/example?x=1"));
    assert(valid_discord_webhook("https://discord.com/api/webhooks/42/example"));

    char out[96];
    const uint8_t bytes[] = "abcd";
    assert(enc_base64(bytes, 1, out, 5) && strcmp(out, "YQ==") == 0);
    assert(enc_base64(bytes, 2, out, 5) && strcmp(out, "YWI=") == 0);
    assert(enc_base64(bytes, 3, out, 5) && strcmp(out, "YWJj") == 0);
    assert(enc_base64(bytes, 4, out, 9) && strcmp(out, "YWJjZA==") == 0);
    assert(!enc_base64(bytes, 4, out, 8) && !out[0]);
    assert(!enc_base64(bytes, 4, out, 0));

    assert(enc_json_escape("\"\\\t\n\r\x01 °C", out, sizeof(out)));
    assert(strcmp(out, "\\\"\\\\\\t\\n\\r\\u0001 °C") == 0);
    assert(enc_json_escape("ab", out, 3) && strcmp(out, "ab") == 0);
    assert(!enc_json_escape("a\n", out, 3) && !out[0]);
    assert(!enc_json_escape("\x1f", out, 6) && !out[0]);
    assert(!enc_json_escape("x", out, 0));
    assert(enc_smtp_body(".a\n.\r\nb\rc", out, sizeof(out)));
    assert(strcmp(out, "..a\r\n..\r\nb\r\nc") == 0);
    assert(!enc_smtp_body("a\n.", out, 5) && !out[0]);
}

static void test_response(void) {
    assert(response_accepted(TELEGRAM, "{\"ok\": true, \"result\": {\"message_id\":1}}"));
    assert(response_accepted(TELEGRAM, "{\"result\":{\"message_id\":1},\"ok\":true}"));
    assert(!response_accepted(TELEGRAM, "{\"ok\":false,\"result\":{}}"));
    assert(!response_accepted(TELEGRAM, "{\"ok\":true,\"result\":{}}"));
    assert(!response_accepted(TELEGRAM, "{\"ok\":true}"));
    assert(response_accepted(WHATSAPP, "{\"messages\":[{\"id\":\"wamid.example\"}]}"));
    assert(!response_accepted(WHATSAPP, "{\"messages\":[]}"));
    assert(response_accepted(MESSENGER, "{\"recipient_id\":\"1\",\"message_id\":\"m_2\"}"));
    assert(!response_accepted(MESSENGER, "{\"message_id\":\"\"}"));
    assert(response_accepted(DISCORD, " { \"id\" : \"2\" } \n"));
    assert(!response_accepted(DISCORD, "{\"error\":{},\"id\":\"2\"}"));
    assert(!response_accepted(DISCORD, "{\"id\":\"2\""));
    assert(!response_accepted(DISCORD, "<html>error</html>"));
    assert(backoff_seconds("120") == 120);
    assert(backoff_seconds("100000000") == 86400);
    assert(backoff_seconds("0") == 60);
    assert(backoff_seconds("-1") == 60);
    assert(backoff_seconds("invalid") == 60);
    assert(backoff_seconds(NULL) == 60);
}

int main(void) {
    test_encoding();
    test_response();
    puts("Notification encoding and response tests passed");
    return 0;
}
