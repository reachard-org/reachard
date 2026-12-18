/*
 * Reachard
 * Copyright 2026 Pavel Sobolev
 *
 * This file is part of the Reachard project, located at
 * <https://reachard.paveloom.dev/>.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <checker/checker.h>
#include <database/database.h>
#include <database/migrate.h>
#include <env/env.h>
#include <server/server.h>

#include <signal.h>
#include <stdio.h>

#include <uv.h>

struct reachard {
    uv_loop_t loop;
    struct reachard_env env;
    struct reachard_db db;
    struct reachard_checker checker;
    struct reachard_server server;
};

static void
interrupt(uv_signal_t *handle, int signum) {
    struct reachard *reachard = handle->data;

    printf("\rShutting down! [%d]\n", signum);
    uv_close((uv_handle_t *)handle, 0);
    uv_stop(&reachard->loop);
}

int
main() {
    int result = 1;

    struct reachard reachard = {0};

    if (uv_loop_init(&reachard.loop)) {
        fprintf(stderr, "failed to initialize the event loop");
        return 1;
    }

    if (reachard_env_init(&reachard.env)) {
        fprintf(stderr, "failed to initialize the environment");
        goto close_loop;
    }

    reachard_db_init(&reachard.db, &reachard.loop, &reachard.env);

    if (
        reachard_server_init(
            &reachard.server, &reachard.loop, &reachard.db, &reachard.env
        )
    ) {
        fprintf(stderr, "failed to initialize the server\n");
        goto close_loop;
    };

    if (
        reachard_checker_init(&reachard.checker, &reachard.loop, &reachard.db)
    ) {
        fprintf(stderr, "failed to initialize the checker\n");
        goto close_loop;
    };

    if (reachard_db_connect(&reachard.db)) {
        fprintf(stderr, "failed to connect to the database\n");
        goto deinit_checker;
    }

    if (reachard_db_migrate(&reachard.db)) {
        fprintf(stderr, "failed to apply migrations to the database\n");
        goto disconnect_db;
    }

    if (reachard_db_enable_async(&reachard.db, &reachard.loop)) {
        fputs("failed to enable async database mode\n", stderr);
        goto disconnect_db;
    }

    if (reachard_server_start(&reachard.server)) {
        fprintf(stderr, "failed to start the server\n");
        goto disconnect_db;
    };

    if (reachard_checker_start(&reachard.checker)) {
        fprintf(stderr, "failed to start the checker\n");
        goto stop_server;
    }

    uv_signal_t signal;
    if (uv_signal_init(&reachard.loop, &signal)) {
        fprintf(stderr, "failed to initialize a signal handler");
        goto stop_checker;
    }

    signal.data = &reachard;
    uv_signal_start_oneshot(&signal, interrupt, SIGINT);

    printf("Listening on :%d\n", reachard.env.port);
    uv_run(&reachard.loop, UV_RUN_DEFAULT);

    result = 0;

stop_checker:
    reachard_checker_stop(&reachard.checker);
stop_server:
    reachard_server_stop(&reachard.server);
disconnect_db:
    reachard_db_stop(&reachard.db);

    // Clean up everything now
    if (uv_loop_alive(&reachard.loop)) {
        uv_run(&reachard.loop, UV_RUN_DEFAULT);
    }

    reachard_db_disconnect(&reachard.db);
deinit_checker:
    reachard_checker_deinit(&reachard.checker);
close_loop:
    if (uv_loop_close(&reachard.loop)) {
        fprintf(stderr, "failed to close the event loop properly");
        result = 1;
    }
    return result;
}
