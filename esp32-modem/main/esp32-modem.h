#ifndef ESP32_MODEM_H
#define ESP32_MODEM_H

#include <stdint.h>

enum esp32_modem_cmd {
    ESP32_MODEM_CMD_GET_VERSION = 1,
    ESP32_MODEM_CMD_STATUS,
    ESP32_MODEM_CMD_GET_EVENT,
    ESP32_MODEM_CMD_WIFI_SCAN,
    ESP32_MODEM_CMD_WIFI_CONNECT,
    ESP32_MODEM_CMD_WIFI_DISCONNECT,
    ESP32_MODEM_CMD_MODEM_OPEN,
    ESP32_MODEM_CMD_MODEM_CLOSE,
    ESP32_MODEM_CMD_MODEM_CLOSE_ALL,
    ESP32_MODEM_CMD_MODEM_TRANSMIT,
    ESP32_MODEM_CMD_HTTP_REQUEST,
    ESP32_MODEM_CMD_HTTP_HANDLE_CLOSE,
    ESP32_MODEM_CMD_HTTP_HANDLE_READ,
    ESP32_MODEM_CMD_HTTP_HANDLE_GETC,
    ESP32_MODEM_CMD_HTTP_HANDLE_TELL,
    ESP32_MODEM_CMD_HTTP_HANDLE_SEEK,
    ESP32_MODEM_CMD_HTTP_HANDLE_EOF,
    ESP32_MODEM_CMD_HTTP_HANDLE_GETRESPONSECODE,
    ESP32_MODEM_CMD_HTTP_HANDLE_GETRESPONSEHEADER,
    ESP32_MODEM_CMD_WEBSOCKET_OPEN,
    ESP32_MODEM_CMD_WEBSOCKET_SEND,
    ESP32_MODEM_CMD_WEBSOCKET_GET_HEADERS,
    ESP32_MODEM_CMD_WEBSOCKET_CLOSE,
    ESP32_MODEM_CMD_GET_TIME,

    ESP32_MODEM_CMD_MAX
};

enum esp32_modem_event {
    ESP32_MODEM_EVENT_WIFI_SCAN_RESULTS = 0x80,
    ESP32_MODEM_EVENT_WIFI_CONNECTED,
    ESP32_MODEM_EVENT_WIFI_DISCONNECTED,
    ESP32_MODEM_EVENT_MODEM_MESSAGE,
    ESP32_MODEM_EVENT_HTTP_RESPONSE,
    ESP32_MODEM_EVENT_HTTP_FAILURE,
    ESP32_MODEM_EVENT_WEBSOCKET_CONNECTED,
    ESP32_MODEM_EVENT_WEBSOCKET_FAILURE,
    ESP32_MODEM_EVENT_WEBSOCKET_MESSAGE,
    ESP32_MODEM_EVENT_WEBSOCKET_CLOSED,
    ESP32_MODEM_EVENT_TIME_UPDATE,

    ESP32_MODEM_EVENT_MAX
};

enum esp32_modem_wifi_security {
    ESP32_MODEM_WIFI_SECURITY_OPEN,
    ESP32_MODEM_WIFI_SECURITY_WEP,
    ESP32_MODEM_WIFI_SECURITY_WPA_PERSONAL,
    ESP32_MODEM_WIFI_SECURITY_WPA2_PERSONAL,
    ESP32_MODEM_WIFI_SECURITY_WPA_WPA2_PERSONAL,
    ESP32_MODEM_WIFI_SECURITY_WPA2_ENTERPRISE,
    ESP32_MODEM_WIFI_SECURITY_WPA3_PERSONAL,
    ESP32_MODEM_WIFI_SECURITY_WPA2_WPA3_PERSONAL,
    ESP32_MODEM_WIFI_SECURITY_OPEN_SECURE,
    ESP32_MODEM_WIFI_SECURITY_WPA3_192BIT,
};

enum esp32_modem_http_methods {
    ESP32_MODEM_HTTP_METHOD_GET,
    ESP32_MODEM_HTTP_METHOD_POST,
    ESP32_MODEM_HTTP_METHOD_PUT,
    ESP32_MODEM_HTTP_METHOD_PATCH,
    ESP32_MODEM_HTTP_METHOD_DELETE,
    ESP32_MODEM_HTTP_METHOD_HEAD,
    ESP32_MODEM_HTTP_METHOD_OPTIONS,
    ESP32_MODEM_HTTP_METHOD_NOTIFY,
};

#define ESP32_MODEM_VERSION_MAJOR 2
#define ESP32_MODEM_VERSION_MINOR 2

/*

Every message consists of a command (or event) byte, then message ID byte, then
if the command has a payload, a 32-bit length; then in a new transaction, the
payload. Unrecognized messages trigger a hardware reset.

Commands are request-response from the host. Events are triggered with the IRQ
line and require a dummy transfer out of 6 bytes before receiving the two event
transfers (this clears the transaction queue on the modem).

The IRQ line is pulled down on the modem while idle. When an event is triggered,
the modem flips it to Hi-Z with a pull-up, raising the line high. The host
should then send a GET_EVENT command, which will be responded with the event
(note that the command field will be different!). The line will stay high while
there is an event waiting in the queue. The receiver may temporary pull the line
low in order to trigger another rise interrupt for itself.

Commands without a payload in the request:
- GET_VERSION
- STATUS
- GET_EVENT
- WIFI_SCAN_START
- WIFI_SCAN_END
- WIFI_DISCONNECT
- MODEM_CLOSE_ALL
- GET_TIME

Commands without a payload in the response (they still send cmd+id):
- WIFI_SCAN_START
- WIFI_SCAN_END,
- WIFI_CONNECT
- WIFI_DISCONNECT
- MODEM_OPEN
- MODEM_CLOSE
- MODEM_CLOSE_ALL
- MODEM_TRANSMIT
- HTTP_HANDLE_CLOSE
- HTTP_HANDLE_SEEK
- WEBSOCKET_SEND
- WEBSOCKET_CLOSE

Events without a payload:
- WIFI_CONNECTED
- WIFI_DISCONNECTED

*/

struct esp32_modem_cmd_response_get_version {
    uint8_t major;
    uint8_t minor;
};

struct esp32_modem_cmd_response_status {
    char ssid[33]; /* empty if disconnected */
    uint8_t bars;
    char mode; /* 'a', 'b', 'g', 'n', 'c', 'x', 'e' */
    uint8_t security;
};

struct esp32_modem_cmd_request_wifi_connect {
    char ssid[33];
    char password[33];
    char username[33];
};

struct esp32_modem_cmd_request_modem_open_close {
    uint16_t channel;
};

struct esp32_modem_cmd_request_modem_transmit {
    uint16_t channel;
    uint16_t replyChannel;
    uint32_t payload_size;
    uint8_t payload[]; /* encoded in Serialized Binary Table (SBT) format */
};

/*

HTTP request cannot be written as a struct: (all strings NUL-terminated)

struct esp32_modem_cmd_request_http_request {
    char url[];
    uint8_t num_headers;
    struct {
        char key[];
        char value[];
    } headers[]; // list of strings (length even)
    uint8_t redirect : 1, method : 3, timeout : 4;
    uint32_t body_len;
    uint8_t body[];
};

*/

struct esp32_modem_cmd_response_http_request_websocket_connect {
    uint32_t request_id;
};

struct esp32_modem_cmd_request_http_handle_noarg {
    uint32_t request_id;
};

struct esp32_modem_cmd_response_http_handle_getc {
    int16_t ch;
};

struct esp32_modem_cmd_response_http_handle_tell {
    uint32_t pos;
};

struct esp32_modem_cmd_response_http_handle_eof {
    uint8_t eof;
};

struct esp32_modem_cmd_response_http_handle_getResponseCode {
    uint16_t code;
};

struct esp32_modem_cmd_request_http_handle_read {
    uint32_t request_id;
    uint32_t size;
};

struct esp32_modem_cmd_response_http_handle_read {
    uint8_t err;
    uint8_t data[]; // size is from header - 1
};

struct esp32_modem_cmd_request_http_handle_seek {
    uint32_t request_id;
    int32_t offset;
    uint8_t origin;
};

struct esp32_modem_cmd_request_http_handle_getResponseHeader {
    uint32_t request_id;
    uint32_t last_header_id;
};

struct esp32_modem_cmd_response_get_time {
    int64_t timestamp;
};

/*

header response cannot be written as a struct: (all strings NUL-terminated)

struct esp32_modem_cmd_response_http_handle_getResponseHeader {
    uint32_t header_id;
    char key[];
    char value[];
};

*/

/*

WebSocket request cannot be written as a struct: (all strings NUL-terminated)

struct esp32_modem_cmd_request_websocket_connect {
    char url[];
    uint8_t num_headers;
    struct {
        char key[];
        char value[];
    } headers[]; // list of strings (length even)
    uint8_t timeout;
};

*/

struct esp32_modem_cmd_request_websocket_send {
    uint32_t binary : 1, socket_id;
    uint8_t payload[]; // length is from header - 4
};

struct esp32_modem_cmd_request_websocket_get_headers_close {
    uint32_t socket_id;
};

/* result is an array of these, length = payload size / 36 */
struct esp32_modem_event_wifi_scan_result {
    char ssid[33];
    uint8_t bars;
    uint8_t security;
    uint8_t padding;
};

struct esp32_modem_event_modem_message {
    uint16_t channel;
    uint16_t replyChannel;
    float distance;
    uint32_t payload_len;
    uint8_t payload[];
};

struct esp32_modem_event_http_response {
    uint32_t request_id;
    uint16_t status;
};

struct esp32_modem_event_http_websocket_failure {
    uint32_t request_id;
    char error[];
};

struct esp32_modem_event_websocket_connected {
    uint32_t socket_id;
};

struct esp32_modem_event_websocket_message {
    uint32_t binary : 1, socket_id;
    uint8_t payload[]; // size is from header - 4
};

struct esp32_modem_event_websocket_closed {
    uint32_t socket_id;
    uint16_t code;
    char reason[];
};

struct esp32_modem_event_time_update {
    int64_t timestamp;
};

#endif
