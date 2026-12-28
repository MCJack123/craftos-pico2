#include <board/defs.h>
#ifdef CRAFTOS_PICO2_MODEM_ESP32C6

#include <craftos.h>
#include <esp32-modem.h>
#include <string.h>
#include <stdlib.h>

extern size_t esp32c6_do_cmd(uint8_t cmd, uint8_t * out, size_t out_sz, uint8_t ** in);

struct handle_url {
    uint32_t id;
    char * url;
    handle_url * next;
} * handle_urls = NULL;

const char * esp32c6_get_url(uint32_t id) {
    for (handle_url * node = handle_urls; node != NULL; node = node->next)
        if (node->id == id) return node->url;
    return NULL;
}

int F_http_request(
    const char * url,
    const char * method,
    const unsigned char * body,
    size_t body_size,
    craftos_http_header_t * headers,
    int redirect,
    craftos_machine_t machine
) {
    int method_int = ESP32_MODEM_HTTP_METHOD_GET;
    if (method) {
        if (strcasecmp(method, "GET") == 0) method_int = ESP32_MODEM_HTTP_METHOD_GET;
        else if (strcasecmp(method, "POST") == 0) method_int = ESP32_MODEM_HTTP_METHOD_POST;
        else if (strcasecmp(method, "PUT") == 0) method_int = ESP32_MODEM_HTTP_METHOD_PUT;
        else if (strcasecmp(method, "DELETE") == 0) method_int = ESP32_MODEM_HTTP_METHOD_DELETE;
        else if (strcasecmp(method, "HEAD") == 0) method_int = ESP32_MODEM_HTTP_METHOD_HEAD;
        else if (strcasecmp(method, "OPTIONS") == 0) method_int = ESP32_MODEM_HTTP_METHOD_OPTIONS;
        else if (strcasecmp(method, "PATCH") == 0) method_int = ESP32_MODEM_HTTP_METHOD_PATCH;
        else if (strcasecmp(method, "NOTIFY") == 0) method_int = ESP32_MODEM_HTTP_METHOD_NOTIFY;
        else return -1;
    }
    size_t msg_len = 7 + body_size + strlen(url);
    uint8_t nheaders;
    for (nheaders = 0; headers[nheaders].key && headers[nheaders].value; nheaders++)
        msg_len += strlen(headers[nheaders].key) + strlen(headers[nheaders].value) + 2;
    char * buffer = (char*)malloc(msg_len);
    char * ptr = buffer;
    *ptr = 0;
    strcpy(ptr, url);
    ptr += strlen(url) + 1;
    *(uint8_t*)ptr++ = nheaders;
    for (int i = 0; i < nheaders; i++) {
        *ptr = 0;
        strcpy(ptr, headers[i].key);
        ptr += strlen(headers[i].key) + 1;
        *ptr = 0;
        strcpy(ptr, headers[i].value);
        ptr += strlen(headers[i].value) + 1;
    }
    *(uint8_t*)ptr++ = (redirect ? 0x80 : 0) | (method_int << 4) | (0);
    *(uint32_t*)ptr = body_size;
    ptr += 4;
    if (body) memcpy(ptr, body, body_size);
    uint32_t * res = NULL;
    size_t len = esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_REQUEST, (uint8_t*)buffer, msg_len, (uint8_t**)&res);
    free(buffer);
    if (len != 4 || *res == 0) {
        if (res) free(res);
        return -1;
    }
    handle_url * node = (handle_url*)malloc(sizeof(handle_url));
    node->id = *res;
    node->url = (char*)malloc(strlen(url)+1);
    strcpy(node->url, url);
    node->next = handle_urls;
    handle_urls = node;
    return 0;
}

int F_http_handle_close(craftos_http_handle_t handle, craftos_machine_t machine) {
    uint32_t id = (uint32_t)(uintptr_t)handle;
    int res = esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_HANDLE_CLOSE, (uint8_t*)&id, 4, NULL) != 4;
    for (handle_url** node = &handle_urls; *node != NULL; node = &(*node)->next) {
        if ((*node)->id == id) {
            free((*node)->url);
            handle_url * next = (*node)->next;
            free(*node);
            *node = next;
            break;
        }
    }
    return res;
}

size_t F_http_handle_read(void * buf, size_t size, size_t count, craftos_http_handle_t handle, craftos_machine_t machine) {
    struct esp32_modem_cmd_request_http_handle_read outbuf = {(uint32_t)(uintptr_t)handle, size * count};
    uint8_t * res = NULL;
    size_t len = esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_HANDLE_READ, (uint8_t*)&outbuf, 8, &res);
    if (len == (size_t)-1 || len == 0 || res[0]) {
        if (res) free(res);
        return (size_t)-1;
    }
    memcpy(buf, res + 1, len - 1);
    free(res);
    return len - 1;
}

int F_http_handle_getc(craftos_http_handle_t handle, craftos_machine_t machine) {
    uint32_t id = (uint32_t)(uintptr_t)handle;
    int16_t * res = NULL;
    size_t len = esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_HANDLE_GETC, (uint8_t*)&id, 4, (uint8_t**)&res);
    if (len != 2 || !res) {
        if (res) free(res);
        return EOF;
    }
    int16_t retval = *res;
    free(res);
    return retval;
}

long F_http_handle_tell(craftos_http_handle_t handle, craftos_machine_t machine) {
    uint32_t id = (uint32_t)(uintptr_t)handle;
    uint32_t * res = NULL;
    size_t len = esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_HANDLE_TELL, (uint8_t*)&id, 4, (uint8_t**)&res);
    if (len != 4 || !res) {
        if (res) free(res);
        return -1;
    }
    uint32_t retval = *res;
    free(res);
    return retval;
}

int F_http_handle_seek(craftos_http_handle_t handle, long offset, int origin, craftos_machine_t machine) {
    struct esp32_modem_cmd_request_http_handle_seek buf = {(uint32_t)(uintptr_t)handle, offset, origin};
    return esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_HANDLE_SEEK, (uint8_t*)&buf, 9, NULL) == (size_t)-1;
}

int F_http_handle_eof(craftos_http_handle_t handle, craftos_machine_t machine) {
    uint32_t id = (uint32_t)(uintptr_t)handle;
    uint8_t * res = NULL;
    size_t len = esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_HANDLE_EOF, (uint8_t*)&id, 4, &res);
    if (len != 1 || !res) {
        if (res) free(res);
        return -1;
    }
    uint8_t retval = *res;
    free(res);
    return retval;
}

int F_http_handle_getResponseCode(craftos_http_handle_t handle, craftos_machine_t machine) {
    uint32_t id = (uint32_t)(uintptr_t)handle;
    uint16_t * res = NULL;
    size_t len = esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_HANDLE_GETRESPONSECODE, (uint8_t*)&id, 4, (uint8_t**)&res);
    if (len != 2 || !res) {
        if (res) free(res);
        return -1;
    }
    uint16_t retval = *res;
    free(res);
    return retval;
}

struct esp32_modem_http_header {
    char * key;
    char * value;
    uint32_t id;
};

void F_http_handle_getResponseHeader(craftos_http_handle_t handle, craftos_http_header_t ** header, craftos_machine_t machine) {
    if (*header == NULL) {
        *header = (craftos_http_header_t*)malloc(sizeof(esp32_modem_http_header));
        (*header)->key = NULL;
        (*header)->value = NULL;
        ((esp32_modem_http_header*)*header)->id = 0;
    } else {
        if ((*header)->key) free((char*)(*header)->key);
        if ((*header)->value) free((char*)(*header)->value);
    }
    struct esp32_modem_cmd_request_http_handle_getResponseHeader buf = {(uint32_t)(uintptr_t)handle, ((esp32_modem_http_header*)*header)->id};
    char * res = NULL;
    size_t len = esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_HANDLE_GETRESPONSEHEADER, (uint8_t*)&buf, 8, (uint8_t**)&res);
    if (len == (size_t)-1 || len < 4 || !res || *(uint32_t*)res == 0) {
        if (res) free(res);
        free(*header);
        *header = NULL;
        return;
    }
    struct esp32_modem_http_header * h = (struct esp32_modem_http_header*)*header;
    h->key = (char*)malloc(strlen(res + 4)+1);
    strcpy(h->key, res + 4);
    h->value = (char*)malloc(strlen(res + strlen(h->key) + 5)+1);
    strcpy(h->value, res + strlen(h->key) + 5);
    h->id = *(uint32_t*)res;
    free(res);
}

int F_http_websocket(const char * url, craftos_http_header_t * headers, craftos_machine_t machine) {
    size_t msg_len = 3 + strlen(url);
    uint8_t nheaders;
    for (nheaders = 0; headers[nheaders].key && headers[nheaders].value; nheaders++)
        msg_len += strlen(headers[nheaders].key) + strlen(headers[nheaders].value) + 2;
    char * buffer = (char*)malloc(msg_len);
    char * ptr = buffer;
    *ptr = 0;
    strcpy(ptr, url);
    ptr += strlen(url) + 1;
    *(uint8_t*)ptr++ = nheaders;
    for (int i = 0; i < nheaders; i++) {
        *ptr = 0;
        strcpy(ptr, headers[i].key);
        ptr += strlen(headers[i].key) + 1;
        *ptr = 0;
        strcpy(ptr, headers[i].value);
        ptr += strlen(headers[i].value) + 1;
    }
    *(uint8_t*)ptr++ = 0;
    uint32_t * res = NULL;
    size_t len = esp32c6_do_cmd(ESP32_MODEM_CMD_HTTP_REQUEST, (uint8_t*)buffer, msg_len, (uint8_t**)&res);
    free(buffer);
    if (len != 4 || *res == 0) {
        if (res) free(res);
        return -1;
    }
    handle_url * node = (handle_url*)malloc(sizeof(handle_url));
    node->id = *res;
    node->url = (char*)malloc(strlen(url)+1);
    strcpy(node->url, url);
    node->next = handle_urls;
    handle_urls = node;
    return 0;
}

void F_websocket_send(craftos_http_websocket_t handle, size_t message_len, const unsigned char * message, int binary, craftos_machine_t machine) {
    uint8_t * buf = (uint8_t*)malloc(message_len + 4);
    *(uint32_t*)buf = (uint32_t)(uintptr_t)handle | (binary ? 0x80000000 : 0);
    memcpy(buf + 4, message, message_len);
    esp32c6_do_cmd(ESP32_MODEM_CMD_WEBSOCKET_SEND, buf, message_len + 4, NULL);
}

void F_websocket_close(craftos_http_websocket_t handle, craftos_machine_t machine) {
    uint32_t id = (uint32_t)(uintptr_t)handle;
    esp32c6_do_cmd(ESP32_MODEM_CMD_WEBSOCKET_CLOSE, (uint8_t*)&id, 4, NULL);
    for (handle_url** node = &handle_urls; *node != NULL; node = &(*node)->next) {
        if ((*node)->id == id) {
            free((*node)->url);
            handle_url * next = (*node)->next;
            free(*node);
            *node = next;
            break;
        }
    }
}

#endif