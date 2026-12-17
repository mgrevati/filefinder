#include "api.h"
#include "utils.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FmAppContext *g_app = NULL;

static void on_signal(int sig) {
    (void)sig;
    if (g_app) {
        g_app->running = false;
    }
}

static void print_usage(const char *prog) {
    printf("Usage: %s [--port PORT] [--db PATH] [--schema PATH] [--trash DIR] [--log FILE]\n", prog);
}

int main(int argc, char **argv) {
    int port = 8080;
    const char *db_path = "database/filemind.db";
    const char *schema_path = "database/schema.sql";
    const char *trash_dir = ".filemind_trash";
    const char *log_path = "logs/filemind.log";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--db") == 0 && i + 1 < argc) {
            db_path = argv[++i];
        } else if (strcmp(argv[i], "--schema") == 0 && i + 1 < argc) {
            schema_path = argv[++i];
        } else if (strcmp(argv[i], "--trash") == 0 && i + 1 < argc) {
            trash_dir = argv[++i];
        } else if (strcmp(argv[i], "--log") == 0 && i + 1 < argc) {
            log_path = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    fm_log_init(log_path, FM_LOG_INFO);

    FmAppContext app;
    if (!fm_app_init(&app, db_path, schema_path, trash_dir, port)) {
        fprintf(stderr, "Failed to initialize FileMind backend\n");
        fm_log_close();
        return 1;
    }

    g_app = &app;
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

    fm_api_server_run(&app);

    fm_app_destroy(&app);
    fm_log_close();
    return 0;
}
