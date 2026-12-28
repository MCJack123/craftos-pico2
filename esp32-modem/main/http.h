#ifndef MODULE_HTTP_H
#define MODULE_HTTP_H

#include <stddef.h>
#include <esp_http_client.h>
#include <esp_websocket_client.h>

typedef struct http_header {
    char* key;
    char* value;
    struct http_header* next;
} http_header_t;

typedef struct {
    esp_http_client_handle_t handle;
    char* url;
    char* data;
    size_t dataSize;
    size_t dataLength;
    size_t readPos;
    http_header_t* headers;
    http_header_t* headers_tail;
} http_handle_t;

struct websocket_message {size_t sz; bool binary; char data[];};

typedef struct {
    esp_websocket_client_handle_t handle;
    char* url;
    bool connected;
    struct websocket_message* partial;
} ws_handle_t;

extern uintptr_t F_http_request(
    const char * url,
    int method,
    const unsigned char * body,
    size_t body_size,
    http_header_t * headers,
    int redirect
);
extern int F_http_handle_close(http_handle_t * handle);
extern size_t F_http_handle_read(void * buf, size_t size, http_handle_t * handle);
extern int F_http_handle_getc(http_handle_t * handle);
extern long F_http_handle_tell(http_handle_t * handle);
extern int F_http_handle_seek(http_handle_t * handle, long offset, int origin);
extern int F_http_handle_eof(http_handle_t * handle);
extern int F_http_handle_getResponseCode(http_handle_t * handle);
extern void F_http_handle_getResponseHeader(http_handle_t * handle, http_header_t ** header);
extern uintptr_t F_http_websocket(const char * url, http_header_t * headers);
extern void F_websocket_send(ws_handle_t * handle, size_t message_len, const unsigned char * message, int binary);
extern void F_websocket_close(ws_handle_t * handle);

#endif