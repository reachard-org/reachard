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

#include "state.h"

#include <database/database.h>

#include <stdio.h>
#include <stdlib.h>

// See the following documentation:
// - https://curl.se/libcurl/c/libcurl-multi.html
// - https://curl.se/libcurl/c/curl_multi_socket_action.html
// - https://curl.se/libcurl/c/CURLMOPT_SOCKETFUNCTION.html
// - https://curl.se/libcurl/c/CURLMOPT_TIMERFUNCTION.html
// - https://everything.curl.dev/transfers/drive/multi-socket.html

int
reachard_checker_state_init(
    struct reachard_checker_state *state,
    struct reachard_db *db,
    uv_loop_t *loop
) {
    state->db = db;
    state->loop = loop;
    state->stopping = false;
    state->tasks = 0;
    state->handles = 0;

    if (curl_global_init(CURL_GLOBAL_ALL)) {
        fputs("failed to initialize curl\n", stderr);
        return 1;
    }

    return 0;
}

static void
transfer_complete(struct reachard_checker_transfer *transfer) {
    transfer->complete(transfer);
}

static void
check_completed(struct reachard_checker_state *state) {
    CURLMsg *message;
    int pending;
    while ((message = curl_multi_info_read(state->multi, &pending))) {
        if (message->msg != CURLMSG_DONE) {
            continue;
        }

        struct reachard_checker_transfer *transfer;

        CURL *easy = message->easy_handle;
        curl_easy_getinfo(easy, CURLINFO_PRIVATE, &transfer);

        transfer->message = message;
        transfer_complete(transfer);

        curl_multi_remove_handle(state->multi, easy);
        curl_easy_cleanup(easy);
    }
}

static void
on_timer_close(uv_handle_t *handle) {
    struct reachard_checker_state *state = handle->data;

    reachard_checker_state_minus_handle(state);
}

static void
check_stopping(struct reachard_checker_state *state) {
    if (!state->stopping) {
        return;
    }

    if (state->tasks) {
        return;
    }

    // Note that the socket function is likely to be called during the
    // cleanup of the multi handle, allocating and immediately freeing up
    // sockets, adding work to the event loop
    curl_multi_cleanup(state->multi);

    uv_close((uv_handle_t *)&state->timer, on_timer_close);

    state->stopping = false;
}

// Used as a baton
struct socket {
    uv_poll_t poll;
    curl_socket_t s;
};

static void
socket_deinit(uv_handle_t *handle) {
    struct socket *socket = (struct socket *)handle;
    struct reachard_checker_state *state = socket->poll.data;

    reachard_checker_state_minus_handle(state);
    free(socket);
}

static void
on_poll(uv_poll_t *poll, int status, int events) {
    struct reachard_checker_state *state = poll->data;

    struct socket *socket = (struct socket *)poll;

    int ev_bitmask = 0;
    if (status) {
        ev_bitmask = CURL_CSELECT_ERR;
    } else {
        if (events & UV_READABLE) {
            ev_bitmask |= CURL_CSELECT_IN;
        }
        if (events & UV_WRITABLE) {
            ev_bitmask |= CURL_CSELECT_OUT;
        }
    }

    curl_multi_socket_action(state->multi, socket->s, ev_bitmask, 0);
    check_completed(state);
    check_stopping(state);
}

// Curl will inform this application about sockets to monitor via this
// function. Curl expects this application to then notify about changes
// on such sockets via calls to `curl_multi_socket_action`.
static int
socket_function(
    CURL *easy, curl_socket_t s, int what, void *statep, void *socketp
) {
    struct reachard_checker_state *state = statep;

    struct socket *socket;
    if (socketp) {
        socket = socketp;
    } else {
        socket = malloc(sizeof(struct socket));
        if (!socket) {
            fprintf(stderr, "failed to allocate memory for a socket\n");
            return -1;
        }

        uv_poll_init_socket(state->loop, &socket->poll, s);
        reachard_checker_state_plus_handle(state);
        socket->poll.data = state;
        socket->s = s;
        curl_multi_assign(state->multi, s, socket);
    }

    switch (what) {
    case CURL_POLL_IN:
        uv_poll_start(&socket->poll, UV_READABLE, on_poll);
        break;
    case CURL_POLL_OUT:
        uv_poll_start(&socket->poll, UV_WRITABLE, on_poll);
        break;
    case CURL_POLL_INOUT:
        uv_poll_start(&socket->poll, UV_READABLE | UV_WRITABLE, on_poll);
        break;
    case CURL_POLL_REMOVE:
        uv_poll_stop(&socket->poll);
        curl_multi_assign(state->multi, s, 0);

        // Note that this will run later, thus we free the socket later as well
        uv_close((uv_handle_t *)&socket->poll, socket_deinit);

        break;
    }

    return 0;
}

static void
on_timeout(uv_timer_t *timer) {
    struct reachard_checker_state *state = timer->data;

    curl_multi_socket_action(state->multi, CURL_SOCKET_TIMEOUT, 0, 0);
    check_completed(state);
    check_stopping(state);
}

// Curl will inform this application about timeouts on various activities
// via this function. These activities include socket timeouts, calling the
// progress callback, starting over a retry or failing a transfer that takes
// too long, etc. Note that there is a single timeout for one multi handle.
static int
timer_function(CURLM *multi, long timeout_ms, void *statep) {
    struct reachard_checker_state *state = statep;

    if (timeout_ms >= 0) {
        uv_timer_start(&state->timer, on_timeout, timeout_ms, 0);
    } else {
        uv_timer_stop(&state->timer);
    }

    return 0;
}

void
reachard_checker_state_prepare(struct reachard_checker_state *state) {
    uv_timer_init(state->loop, &state->timer);
    reachard_checker_state_plus_handle(state);
    state->timer.data = state;

    state->multi = curl_multi_init();
    curl_multi_setopt(state->multi, CURLMOPT_SOCKETFUNCTION, socket_function);
    curl_multi_setopt(state->multi, CURLMOPT_SOCKETDATA, state);
    curl_multi_setopt(state->multi, CURLMOPT_TIMERFUNCTION, timer_function);
    curl_multi_setopt(state->multi, CURLMOPT_TIMERDATA, state);

    // Prevent reuse of idle connections, forcing `libcurl` to do full TCP and
    // TLS handshakes (where appropriate) for each new connection
    curl_multi_setopt(state->multi, CURLMOPT_MAXCONNECTS, 0L);
}

void
reachard_checker_state_plus_task(struct reachard_checker_state *state) {
    state->tasks++;
}

void
reachard_checker_state_minus_task(struct reachard_checker_state *state) {
    state->tasks--;
}

void
reachard_checker_state_plus_handle(struct reachard_checker_state *state) {
    state->handles++;
}

void
reachard_checker_state_minus_handle(struct reachard_checker_state *state) {
    state->handles--;
}

void
reachard_checker_state_stop(struct reachard_checker_state *state) {
    state->stopping = true;
    check_completed(state);
    check_stopping(state);

    while (state->stopping || state->handles) {
        uv_run(state->loop, UV_RUN_NOWAIT);
    }
}

void
reachard_checker_state_deinit(struct reachard_checker_state *state) {
    curl_global_cleanup();
}
