#include "api.h"
#include "json_utils.h"
#include "utils.h"
#include <microhttpd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef _WIN32
#include <unistd.h>
#else
#include <windows.h>
#endif

typedef struct {
    FmStrBuf body;
    bool     initialized;
} RequestCtx;

typedef struct {
    FmStrBuf qs;
} QueryCollectCtx;

static enum MHD_Result collect_query_kv(void *cls, enum MHD_ValueKind kind,
                                        const char *key, const char *value) {
    (void)kind;
    QueryCollectCtx *qc = (QueryCollectCtx *)cls;
    if (!key) return MHD_YES;
    if (qc->qs.len > 0) fm_strbuf_append_char(&qc->qs, '&');
    fm_strbuf_append(&qc->qs, key);
    if (value) {
        fm_strbuf_append_char(&qc->qs, '=');
        fm_strbuf_append(&qc->qs, value);
    }
    return MHD_YES;
}

static void request_completed_cb(void *cls, struct MHD_Connection *connection,
                                 void **con_cls, enum MHD_RequestTerminationCode toe) {
    (void)cls; (void)connection; (void)toe;
    if (!con_cls || !*con_cls) return;
    RequestCtx *rctx = (RequestCtx *)(*con_cls);
    fm_strbuf_free(&rctx->body);
    fm_free((void **)&rctx);
    *con_cls = NULL;
}

static enum MHD_Result access_handler(void *cls, struct MHD_Connection *connection,
                                      const char *url, const char *method,
                                      const char *version, const char *upload_data,
                                      size_t *upload_data_size, void **con_cls) {
    (void)version;
    FmAppContext *app = (FmAppContext *)cls;

    if (*con_cls == NULL) {
        RequestCtx *rctx = (RequestCtx *)fm_calloc(1, sizeof(RequestCtx));
        if (!rctx) return MHD_NO;
        fm_strbuf_init(&rctx->body, 256);
        rctx->initialized = true;
        *con_cls = rctx;
        return MHD_YES;
    }

    RequestCtx *rctx = (RequestCtx *)(*con_cls);
    if (*upload_data_size != 0) {
        if (rctx->body.len + *upload_data_size > 2 * 1024 * 1024) {
            return MHD_NO; /* Cap request body at 2 MB */
        }
        fm_strbuf_append_n(&rctx->body, upload_data, *upload_data_size);
        *upload_data_size = 0;
        return MHD_YES;
    }

    QueryCollectCtx qc;
    fm_strbuf_init(&qc.qs, 128);
    MHD_get_connection_values(connection, MHD_GET_ARGUMENT_KIND, collect_query_kv, &qc);

    FmApiResponse api_res = fm_api_dispatch(app, method, url, qc.qs.data, rctx->body.data);
    fm_strbuf_free(&qc.qs);

    const char *payload = api_res.json_body ? api_res.json_body : "{}";
    struct MHD_Response *response = MHD_create_response_from_buffer(
        strlen(payload), (void *)payload, MHD_RESPMEM_MUST_COPY);
    fm_free((void **)&api_res.json_body);

    if (!response) return MHD_NO;

    MHD_add_response_header(response, "Content-Type", "application/json; charset=utf-8");
    MHD_add_response_header(response, "Access-Control-Allow-Origin", "*");
    MHD_add_response_header(response, "Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS");
    MHD_add_response_header(response, "Access-Control-Allow-Headers", "Content-Type, Authorization");

    enum MHD_Result ret = MHD_queue_response(connection, (unsigned int)api_res.status_code, response);
    MHD_destroy_response(response);
    return ret;
}

bool fm_api_server_run(FmAppContext *app) {
    if (!app) return false;
    struct MHD_Daemon *daemon = MHD_start_daemon(
        MHD_USE_INTERNAL_POLLING_THREAD,
        (uint16_t)app->port,
        NULL, NULL,
        &access_handler, app,
        MHD_OPTION_NOTIFY_COMPLETED, request_completed_cb, NULL,
        MHD_OPTION_END);

    if (!daemon) {
        FM_LOGE("API", "Failed to start HTTP server on port %d", app->port);
        return false;
    }

    app->running = true;
    printf("FileMind REST API listening on http://127.0.0.1:%d\n", app->port);
    FM_LOGI("API", "HTTP server listening on port %d", app->port);

    while (app->running) {
#ifdef _WIN32
        Sleep(250);
#else
        usleep(250000);
#endif
    }

    MHD_stop_daemon(daemon);
    FM_LOGI("API", "HTTP server stopped");
    return true;
}
