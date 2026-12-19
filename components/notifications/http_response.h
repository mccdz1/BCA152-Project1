#pragma once

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

// The providers return different acknowledgements. These are sanity checks on
// complete, bounded JSON responses, not proof of delivery to a person's device.
typedef enum { TELEGRAM, WHATSAPP, DISCORD, MESSENGER, SERVICE_COUNT } service_t;

static const char *skip_ws(const char *s) {
    return s + strspn(s, " \t\r\n");
}

static const char *field_value(const char *json, const char *quoted_key) {
    const char *p = strstr(json, quoted_key);
    if (!p) return "";
    p = skip_ws(p + strlen(quoted_key));
    return *p == ':' ? skip_ws(p + 1) : "";
}

static bool has_string_id(const char *id) {
    return *id == '"' && id[1] && id[1] != '"' && strchr(id + 1, '"');
}

static bool response_accepted(service_t service, const char *json) {
    json = skip_ws(json);
    if (*json != '{') return false;
    const char *end = strrchr(json, '}');
    if (!end || *skip_ws(end + 1) || *field_value(json, "\"error\"")) return false;
    switch (service) {
        case TELEGRAM: {
            const char *ok = field_value(json, "\"ok\"");
            if (strncmp(ok, "true", 4) != 0) return false;
            char next = *skip_ws(ok + 4);
            const char *result = field_value(json, "\"result\"");
            return (next == ',' || next == '}') && *result == '{' &&
                   strspn(field_value(result, "\"message_id\""), "0123456789") != 0;
        }
        case WHATSAPP: {
            const char *messages = field_value(json, "\"messages\"");
            return *messages == '[' && *skip_ws(messages + 1) == '{' &&
                   has_string_id(field_value(messages, "\"id\""));
        }
        case DISCORD:
            return has_string_id(field_value(json, "\"id\""));
        case MESSENGER:
            return has_string_id(field_value(json, "\"message_id\""));
        default:
            return false;
    }
}

// Use one minute if the provider omits Retry-After or gives a non-numeric date.
static unsigned backoff_seconds(const char *value) {
    if (!value || *value < '0' || *value > '9') return 60;
    char *end;
    unsigned long seconds = strtoul(value, &end, 10);
    return *skip_ws(end) || !seconds ? 60 : (seconds > 86400 ? 86400 : (unsigned)seconds);
}
