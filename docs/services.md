# Setting up the five channels

The team confirmed receipt on all five services during the earlier hardware run. This checklist covers the accounts used for that demonstration. Access can expire. The offline tests never contact these services.

## Local settings

1. Copy [the example header](../include/secrets.example.h) to `include/secrets.h` if it does not already exist. [config.example](../config.example) is a field checklist. Only the C header is compiled.
2. Set `SECRET_DEVICE_ID` to a short label such as `Plant-01`. Enter `SECRET_WIFI_SSID` and `SECRET_WIFI_PASS` for the board's Wi-Fi. Keep unused channel fields empty.
3. Keep all credentials private. The compiled image includes the configured values. Share source and sanitized evidence only. If a secret is exposed, revoke and replace it at the provider.

| Service | Earlier test | How the account connects |
| --- | --- | --- |
| Gmail | Received | Use an eligible Google account with 2-Step Verification. Generate an [app password](https://support.google.com/accounts/answer/185833) for SMTP. Set `SECRET_GMAIL_USER`, `SECRET_GMAIL_APP_PASS` and `SECRET_GMAIL_TO`. The firmware logs in to `smtp.gmail.com` over TLS on port 465. |
| WhatsApp | Received | Use a registered business sender and an authorized Meta app with access to that WhatsApp account. Generate a token with `whatsapp_business_messaging` and verify the system user can send on that account. Set `PROJECT1_ENABLE_WHATSAPP` to `1`, `SECRET_WA_PHONE_NUMBER_ID` to the sender ID, `SECRET_WA_ACCESS_TOKEN` to the token and `SECRET_WA_RECIPIENT_E164` to a different recipient's digits with country code. See [Cloud API setup](https://developers.facebook.com/documentation/business-messaging/whatsapp/get-started). |
| Telegram | Received | Create a bot using [BotFather](https://core.telegram.org/bots/tutorial). Have the recipient start the chat and obtain the authorized chat ID through the bot. Fill in `SECRET_TG_BOT_TOKEN` and `SECRET_TG_CHAT_ID` for [sendMessage](https://core.telegram.org/bots/api#sendmessage). |
| Discord | Received | In the intended text channel, create a webhook in Integrations. Store the plain HTTPS webhook URL in `SECRET_DISCORD_WEBHOOK_URL`, without a query string. The firmware requests a [message response](https://docs.discord.com/developers/resources/webhook#execute-webhook) and disables mentions. |
| Messenger | Received | Connect only the project's Page to the Meta app, authorize Page messaging and generate a Page access token. Have the recipient message the Page and use their Page-scoped ID from that conversation. Set `SECRET_MESSENGER_PAGE_ID`, `SECRET_MESSENGER_ACCESS_TOKEN` and `SECRET_MESSENGER_PSID`. See the [Messenger Send API](https://developers.facebook.com/docs/messenger-platform/send-messages/). |

## Running a delivery check

Use consenting test recipients. Message the WhatsApp business number and the Messenger Page from the receiving accounts just before the demo. Both Meta integrations use Graph API v25.0 and plain text within the allowed messaging window. The firmware does not implement templates or automatic token renewal. A closed window or expired credential can prevent delivery even when Wi-Fi works.

Enable the demo startup report for one run. Match each received message to the device ID, time, state, reason and measurements shown by the board. In the serial summary, `OFF` means disabled or missing settings, `INVALID` indicates rejected Messenger settings, `FAIL` means acceptance was unconfirmed, and `OK` means the provider acknowledged the request. Keep recipient evidence separately.

## Failure handling

- IP assignment and SNTP clock synchronization are both required. The ESP-IDF [certificate bundle](https://docs.espressif.com/projects/esp-idf/en/v6.0.1/esp32s3/api-reference/protocols/esp_crt_bundle.html) verifies TLS peers. Automatic HTTP redirects are disabled.
- SMTP checks the expected status at each step, including the final `250` after the message body. HTTPS checks for HTTP 200, a complete bounded response and the provider's expected fields. The response checker only examines selected fields. Oversized replies can leave a successful send unconfirmed.
- HTTPS uses a 12 s client timeout. Gmail uses a 15 s TLS timeout. A failed connection gets at most one extra attempt after 1.5 s. The firmware does not replay a submitted message after an uncertain result. Each service runs separately in the notification task.
- HTTP 429 pauses that service. A numeric `Retry-After` supplies the delay up to 86,400 s. A missing or invalid value gives 60 s. Review 401/403 or SMTP authentication failures in the provider dashboard, update local credentials and rebuild. Do not paste response bodies, recipient identifiers or tokens into public logs.
