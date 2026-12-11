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

#include "server.h"

#include <database/database.h>
#include <env/env.h>
#include <server/handle.h>

#include <stdio.h>
#include <unistd.h>

#include <microhttpd.h>
#include <uv.h>

static void
on_handle_close(uv_handle_t *handle) {
    struct reachard_server *server = handle->data;

    server->handles--;
}

static void
check_stopping(struct reachard_server *server) {
    if (!server->stopping) {
        return;
    }

    const union MHD_DaemonInfo *info =
        MHD_get_daemon_info(
            server->daemon, MHD_DAEMON_INFO_CURRENT_CONNECTIONS
        );
    if (!info) {
        fputs("failed to get the number of current connections\n", stderr);
        return;
    }
    if (info->num_connections) {
        return;
    }

    uv_poll_stop(&server->poll);
    uv_timer_stop(&server->timer);

    MHD_stop_daemon(server->daemon);

    uv_close((uv_handle_t *)&server->poll, on_handle_close);
    uv_close((uv_handle_t *)&server->timer, on_handle_close);

    server->stopping = false;
}

static void
update_timeout(struct reachard_server *server);

static void
on_timeout(uv_timer_t *timer) {
    struct reachard_server *server = timer->data;

    MHD_run(server->daemon);
    update_timeout(server);
    check_stopping(server);
}

static void
update_timeout(struct reachard_server *server) {
    int timeout_ms = MHD_get_timeout_i(server->daemon);
    if (timeout_ms >= 0) {
        uv_timer_start(&server->timer, on_timeout, timeout_ms, 0);
    } else {
        uv_timer_stop(&server->timer);
    }
}

static void
on_poll(uv_poll_t *poll, int status, int events) {
    struct reachard_server *server = poll->data;

    if (status < 0) {
        fputs(uv_strerror(status), stderr);
        fprintf(stderr, "failed to poll the server\n");
        return;
    }

    MHD_run(server->daemon);
    update_timeout(server);
    check_stopping(server);
}

int
reachard_server_init(
    struct reachard_server *server,
    uv_loop_t *loop,
    struct reachard_db *db,
    struct reachard_env *env
) {
    server->db = db;
    server->port = env->port;
    server->loop = loop;
    server->handles = 0;
    server->stopping = false;

    return 0;
}

int
reachard_server_start(struct reachard_server *server) {
    server->daemon = MHD_start_daemon(
        MHD_USE_EPOLL | MHD_ALLOW_SUSPEND_RESUME, server->port,
        0, 0,
        &reachard_handle, server->db,
        MHD_OPTION_NOTIFY_COMPLETED, &reachard_handle_complete, 0,
        MHD_OPTION_CONNECTION_TIMEOUT, 15,
        MHD_OPTION_END
    );
    if (!server->daemon) {
        perror(0);
        fprintf(stderr, "failed to start the daemon\n");
        return 1;
    }

    // MHD created the epoll socket for us and lets us drive it
    const union MHD_DaemonInfo *info =
        MHD_get_daemon_info(server->daemon, MHD_DAEMON_INFO_EPOLL_FD);
    if (!info) {
        fprintf(stderr, "failed to get the daemon's epoll descriptor\n");
        goto daemon;
    }

    // Through libuv, it's one epoll instance polling another. This way, we are
    // notified whenever the ready list of the MHD's epoll instance is
    // non-empty, and if it is, we notify the MHD's daemon about it by calling
    // `MHD_run`. MHD will then call `epoll_wait`, thus consuming events and
    // emptying the ready list.
    if (uv_poll_init(server->loop, &server->poll, info->epoll_fd)) {
        fprintf(stderr, "failed to initialize the server's poll handle\n");
        goto daemon;
    }
    server->handles++;
    server->poll.data = server;

    // The timer handles timeouts on connections
    if (uv_timer_init(server->loop, &server->timer)) {
        fprintf(stderr, "failed to initialize the server's timeout timer\n");
        goto poll;
    }
    server->handles++;
    server->timer.data = server;

    if (uv_poll_start(&server->poll, UV_READABLE, on_poll)) {
        fprintf(stderr, "failed to start the server's poll handle\n");
        goto timer;
    }

    update_timeout(server);

    return 0;

timer:
    uv_close((uv_handle_t *)&server->timer, on_handle_close);
poll:
    uv_close((uv_handle_t *)&server->poll, on_handle_close);
daemon:
    MHD_stop_daemon(server->daemon);
    while (server->handles) {
        uv_run(server->loop, UV_RUN_NOWAIT);
    }
    return 1;
}

void
reachard_server_stop(struct reachard_server *server) {
    MHD_socket listen_fd = MHD_quiesce_daemon(server->daemon);
    if (listen_fd != MHD_INVALID_SOCKET) {
        close(listen_fd);
    }

    server->stopping = true;
    check_stopping(server);

    while (server->stopping || server->handles) {
        uv_run(server->loop, UV_RUN_NOWAIT);
    }
}
