#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_tls_errors.h>
#include <esp_transport.h>
#include <esp_websocket_client.h>
#include <esp_log.h>
#include "http.h"
#include "esp32-modem.h"

ESP_EVENT_DEFINE_BASE(HTTP_PROCESS_EVENT);

static bool installed = false;

extern void queue_event(uint8_t * buf);

size_t F_http_handle_read(void * buf, size_t size, http_handle_t * _handle) {
    http_handle_t* handle = (http_handle_t*)_handle;
    if (handle->readPos >= handle->dataLength) return 0;
    if (size < 0) return (size_t)-1;
    else if (size == 0) return 0;
    if (size > handle->dataLength - handle->readPos) size = handle->dataLength - handle->readPos;
    memcpy(buf, handle->data + handle->readPos, size);
    handle->readPos += size;
    return size;
}

int F_http_handle_getc(http_handle_t * _handle) {
    http_handle_t* handle = (http_handle_t*)_handle;
    if (handle->readPos >= handle->dataLength) return EOF;
    return handle->data[handle->readPos++];
}

long F_http_handle_tell(http_handle_t * _handle) {
    return ((http_handle_t*)_handle)->readPos;
}

int F_http_handle_seek(http_handle_t * _handle, long offset, int origin) {
    http_handle_t* handle = (http_handle_t*)_handle;
    if (origin == SEEK_SET) {
        if (offset < 0) offset = 0;
        handle->readPos = offset;
    } else if (origin == SEEK_CUR) {
        if (-offset > handle->readPos) handle->readPos = 0;
        else handle->readPos += offset;
    } else if (origin == SEEK_END) {
        if (offset > handle->dataLength) offset = handle->dataLength;
        handle->readPos = handle->dataLength - offset;
    } else return -EINVAL;
    return 0;
}

int F_http_handle_eof(http_handle_t * _handle) {
    http_handle_t* handle = (http_handle_t*)_handle;
    return handle->readPos >= handle->dataLength;
}

int F_http_handle_getResponseCode(http_handle_t * _handle) {
    return esp_http_client_get_status_code(((http_handle_t*)_handle)->handle);
}

void F_http_handle_getResponseHeader(http_handle_t * _handle, http_header_t ** header) {
    if (*header == NULL) *header = (http_header_t*)((http_handle_t*)_handle)->headers;
    else *header = (http_header_t*)((http_header_t*)*header)->next;
}

int F_http_handle_close(http_handle_t * _handle) {
    http_handle_t* handle = (http_handle_t*)_handle;
    esp_http_client_cleanup(handle->handle);
    if (handle->data != NULL) free(handle->data);
    while (handle->headers) {
        http_handle_t* next = handle->headers->next;
        free(handle->headers);
        handle->headers = next;
    }
    free(handle);
    return 0;
}

static esp_err_t http_event(esp_http_client_event_t* event) {
    http_handle_t* handle = event->user_data;
    switch (event->event_id) {
        case HTTP_EVENT_ERROR: {
            esp_tls_error_handle_t err = event->data;
            const char * errstr = esp_err_to_name(err->last_error);
            uint8_t * buf = heap_caps_malloc(sizeof(struct esp32_modem_event_http_websocket_failure) + strlen(errstr) + 12, MALLOC_CAP_DMA);
            buf[0] = ESP32_MODEM_EVENT_HTTP_FAILURE;
            *(uint32_t*)(buf + 2) = sizeof(struct esp32_modem_event_http_websocket_failure) + strlen(errstr) + 1;
            struct esp32_modem_event_http_websocket_failure* msg = (struct esp32_modem_event_http_websocket_failure *)(buf + 8);
            msg->request_id = (uintptr_t)handle;
            strcpy(msg->error, errstr);
            queue_event(buf);
            F_http_handle_close((http_handle_t *)handle);
            break;
        } case HTTP_EVENT_ON_HEADER: {
            http_header_t* header = malloc(sizeof(http_header_t));
            header->key = malloc(strlen(event->header_key)+1);
            header->value = malloc(strlen(event->header_value)+1);
            strcpy(header->key, event->header_key);
            strcpy(header->value, event->header_value);
            header->next = NULL;
            if (handle->headers == NULL) handle->headers = header;
            else handle->headers_tail->next = header;
            handle->headers_tail = header;
            break;
        } case HTTP_EVENT_ON_DATA: {
            if (handle->data == NULL) {
                int64_t sz = esp_http_client_get_content_length(handle->handle);
                if (sz < 0) sz = event->data_len + 1024;
                handle->data = malloc(sz);
                handle->dataLength = 0;
                handle->dataSize = sz;
            } else if (handle->dataLength + event->data_len > handle->dataSize) {
                handle->data = realloc(handle->data, handle->dataSize + event->data_len + 1024);
                handle->dataSize += event->data_len + 1024;
            }
            memcpy(handle->data + handle->dataLength, event->data, event->data_len);
            handle->dataLength += event->data_len;
            break;
        } default: break;
    }
    return ESP_OK;
}

static void http_process(void* handler_arg, esp_event_base_t base, int32_t id, void* data) {
    http_handle_t* handle = *(http_handle_t**)data;
    esp_err_t err;
    do {err = esp_http_client_perform(handle->handle); vPortYield();}
    while (err == ESP_ERR_HTTP_EAGAIN);
    handle->data = realloc(handle->data, handle->dataLength);
    handle->dataSize = handle->dataLength;
    uint8_t * buf = heap_caps_malloc(sizeof(struct esp32_modem_event_http_response) + 8, MALLOC_CAP_DMA);
    buf[0] = ESP32_MODEM_EVENT_HTTP_RESPONSE;
    *(uint32_t*)(buf + 2) = 6;
    struct esp32_modem_event_http_response* msg = (struct esp32_modem_event_http_response *)(buf + 8);
    msg->request_id = (uintptr_t)handle;
    msg->status = esp_http_client_get_status_code(handle->handle);
    ESP_LOGD("http", "Opened handle %p (status %d)", handle, msg->status);
    queue_event(buf);
    handle->url = NULL;
}

uintptr_t F_http_request(
    const char * url,
    int method,
    const unsigned char * body,
    size_t body_size,
    http_header_t * headers,
    int redirect
) {
    esp_http_client_config_t config = {};
    size_t sz = strlen(url);
    config.url = malloc(sz+1);
    memcpy((char*)config.url, url, sz);
    ((char*)config.url)[sz] = 0;
    config.method = method;
    if (method == ESP32_MODEM_HTTP_METHOD_OPTIONS) config.method = HTTP_METHOD_OPTIONS;
    else if (method == ESP32_MODEM_HTTP_METHOD_NOTIFY) config.method = HTTP_METHOD_NOTIFY;
    config.disable_auto_redirect = !redirect;
    config.max_redirection_count = 16;
    config.timeout_ms = 10000;
    // lua_getfield(L, 1, "timeout");
    // if (lua_isnumber(L, -1)) config.timeout_ms = lua_tointeger(L, -1) * 1000;
    // lua_pop(L, 1);
    config.buffer_size = 4096;
    config.buffer_size_tx = 2048;
    config.is_async = false;
    config.auth_type = HTTP_AUTH_TYPE_NONE;
    config.use_global_ca_store = true;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.common_name = NULL;
    config.keep_alive_enable = false;
    config.if_name = NULL;
    config.ds_data = NULL;
    config.event_handler = http_event;
    config.user_agent = "computercraft/1.109.2 CraftOS-ESP/1.0";

    http_handle_t* handle = malloc(sizeof(http_handle_t));
    config.user_data = handle;
    handle->handle = esp_http_client_init(&config);
    handle->url = (char*)config.url;
    handle->dataSize = handle->dataLength = handle->readPos = 0;
    handle->data = handle->headers = handle->headers_tail = NULL;
    if (headers)
        for (int i = 0; headers[i].key && headers[i].value; i++)
            esp_http_client_set_header(handle->handle, headers[i].key, headers[i].value);
    if (body) esp_http_client_set_post_field(handle->handle, body, body_size);
    if (!installed) {
        esp_event_handler_register(HTTP_PROCESS_EVENT, 0, http_process, NULL);
        installed = true;
    }
    esp_event_post(HTTP_PROCESS_EVENT, 0, &handle, sizeof(handle), portMAX_DELAY);
    return (uintptr_t)handle;
}

void F_websocket_send(ws_handle_t * handle, size_t message_len, const unsigned char * message, int binary) {
    ws_handle_t* ws = (ws_handle_t*)handle;
    if (!esp_websocket_client_is_connected(ws->handle)) return;
    (binary ? esp_websocket_client_send_bin : esp_websocket_client_send_text)(ws->handle, message, message_len, portMAX_DELAY);
}

void F_websocket_close(ws_handle_t * handle) {
    ws_handle_t* ws = (ws_handle_t*)handle;
    esp_websocket_client_close(ws->handle, portMAX_DELAY);
    esp_websocket_client_destroy(ws->handle);
    if (ws->url) free(ws->url);
    if (ws->partial) free(ws->partial);
    free(ws);
}

static void websocket_event_handler(void* handler_arg, esp_event_base_t base, int32_t id, void* data) {
    esp_websocket_event_data_t* event = data;
    ws_handle_t* ws = event->user_context;
    switch (id) {
        case WEBSOCKET_EVENT_CONNECTED: {
            ws->connected = true;
            uint8_t * buf = heap_caps_malloc(sizeof(struct esp32_modem_event_websocket_connected) + 8, MALLOC_CAP_DMA);
            buf[0] = ESP32_MODEM_EVENT_WEBSOCKET_CONNECTED;
            *(uint32_t*)(buf + 2) = sizeof(struct esp32_modem_event_websocket_connected);
            struct esp32_modem_event_websocket_connected* msg = (struct esp32_modem_event_websocket_connected *)(buf + 8);
            msg->socket_id = (uintptr_t)ws;
            queue_event(buf);
            break;
        } case WEBSOCKET_EVENT_DATA:
            if ((event->op_code & 0x0F) <= 2) {
                struct websocket_message* message;
                size_t offset = 0;
                if (ws->partial) {
                    offset = ws->partial->sz;
                    message = realloc(ws->partial, sizeof(struct websocket_message) + ws->partial->sz + event->data_len);
                    ws->partial = NULL;
                } else {
                    message = malloc(sizeof(struct websocket_message) + event->data_len);
                    message->sz = 0;
                    message->binary = (event->op_code & 0x0F) == 2;
                }
                memcpy(message->data + offset, event->data_ptr, event->data_len);
                message->sz += event->data_len;
                if (message->sz >= event->payload_len) {
                    uint8_t * buf = heap_caps_malloc(sizeof(struct esp32_modem_event_websocket_message) + message->sz + 11, MALLOC_CAP_DMA);
                    buf[0] = ESP32_MODEM_EVENT_WEBSOCKET_CONNECTED;
                    *(uint32_t*)(buf + 2) = 4 + message->sz;
                    struct esp32_modem_event_websocket_message* msg = (struct esp32_modem_event_websocket_message *)(buf + 8);
                    msg->socket_id = (uintptr_t)ws;
                    msg->binary = message->binary;
                    memcpy(msg->payload, message->data, message->sz);
                    queue_event(buf);
                    free(message);
                } else {
                    ws->partial = message;
                }
                break;
            } else if ((event->op_code & 0x0F) == 9) {
                esp_websocket_client_send_with_opcode(ws->handle, 10, (uint8_t*)event->data_ptr, event->data_len, portMAX_DELAY);
                break;
            } else break;
        case WEBSOCKET_EVENT_CLOSED:
        case WEBSOCKET_EVENT_DISCONNECTED:
        case WEBSOCKET_EVENT_ERROR: {
            if (!ws->url) break;
            const char * errstr = esp_err_to_name(event->error_handle.esp_tls_last_esp_err);
            if (ws->connected) {
                uint8_t * buf = heap_caps_malloc(sizeof(struct esp32_modem_event_websocket_closed) + strlen(errstr) + 12, MALLOC_CAP_DMA);
                buf[0] = ESP32_MODEM_EVENT_WEBSOCKET_CLOSED;
                *(uint32_t*)(buf + 2) = sizeof(struct esp32_modem_event_websocket_closed) + strlen(errstr) + 1;
                struct esp32_modem_event_websocket_closed* msg = (struct esp32_modem_event_websocket_closed *)(buf + 8);
                msg->socket_id = (uintptr_t)ws;
                msg->code = event->close_status_code;
                // TODO: I think this is wrong, where is the reason?
                strcpy(msg->reason, errstr);
                queue_event(buf);
            } else {
                uint8_t * buf = heap_caps_malloc(sizeof(struct esp32_modem_event_http_websocket_failure) + strlen(errstr) + 12, MALLOC_CAP_DMA);
                buf[0] = ESP32_MODEM_EVENT_WEBSOCKET_FAILURE;
                *(uint32_t*)(buf + 2) = sizeof(struct esp32_modem_event_http_websocket_failure) + strlen(errstr) + 1;
                struct esp32_modem_event_http_websocket_failure* msg = (struct esp32_modem_event_http_websocket_failure *)(buf + 8);
                msg->request_id = (uintptr_t)ws;
                strcpy(msg->error, errstr);
                queue_event(buf);
            }
            ws->url = NULL;
            break;
        } default: break;
    }
}

uintptr_t F_http_websocket(const char * url, http_header_t * headers) {
    size_t sz = strlen(url);
    ws_handle_t* handle = malloc(sizeof(ws_handle_t));
    if (handle == NULL) return 0;
    esp_websocket_client_config_t config = {
        .uri = url,
        .buffer_size = 131072,
        .use_global_ca_store = true,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .network_timeout_ms = 5000,
        .disable_auto_reconnect = true,
        .reconnect_timeout_ms = 10000,
        .user_agent = "computercraft/1.109.2 CraftOS-ESP/1.0",
        .task_name = "websocket",
        .task_stack = 4096,
        .task_prio = tskIDLE_PRIORITY,
        .user_context = handle,
    };
    handle->handle = esp_websocket_client_init(&config);
    if (handle->handle == NULL) {
        free(handle);
        return 0;
    }
    handle->url = malloc(sz+1);
    if (handle->url == NULL) {
        esp_websocket_client_destroy(handle->handle);
        free(handle);
        return 0;
    }
    memcpy(handle->url, url, sz);
    handle->url[sz] = 0;
    handle->connected = false;
    handle->partial = NULL;
    if (headers) {
        for (int i = 0; headers[i].key && headers[i].value; i++) {
            esp_websocket_client_append_header(handle->handle, headers[i].key, headers[i].value);
        }
    }
    esp_websocket_register_events(handle->handle, WEBSOCKET_EVENT_CONNECTED, websocket_event_handler, NULL);
    esp_websocket_register_events(handle->handle, WEBSOCKET_EVENT_DISCONNECTED, websocket_event_handler, NULL);
    esp_websocket_register_events(handle->handle, WEBSOCKET_EVENT_CLOSED, websocket_event_handler, NULL);
    esp_websocket_register_events(handle->handle, WEBSOCKET_EVENT_DATA, websocket_event_handler, NULL);
    esp_websocket_register_events(handle->handle, WEBSOCKET_EVENT_ERROR, websocket_event_handler, NULL);
    esp_websocket_client_start(handle->handle);
    return (uintptr_t)handle;
}
