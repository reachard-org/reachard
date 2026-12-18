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

#include "database.h"

#include <env/env.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libpq-fe.h>
#include <uv.h>

static void
reachard_db_query_free(struct reachard_db_query *query) {
    free(query->statement);

    if (query->params) {
        for (int i = 0; i < query->nparams; i++) {
            if (query->params[i]) {
                free(query->params[i]);
            }
        }
        free(query->params);
    }

    free(query);
}

static int
reachard_db_query_new(
    struct reachard_db_query **out,
    const char *statement,
    int nparams, const char *const *params,
    reachard_db_callback callback, void *data
) {
    struct reachard_db_query *query = calloc(1, sizeof(*query));
    if (!query) {
        fputs("failed to allocate memory for the query\n", stderr);
        return 1;
    }

    query->statement = strdup(statement);
    if (!query->statement) {
        fputs("failed to allocate memory for the statement\n", stderr);
        goto failure;
    }

    query->nparams = nparams;
    if (nparams) {
        query->params = calloc(nparams, sizeof(char *));
        if (!query->params) {
            fputs("failed to allocate memory for the parameters\n", stderr);
            goto failure;
        }
    }

    for (int i = 0; i < nparams; i++) {
        if (!params[i]) {
            continue;
        }

        query->params[i] = strdup(params[i]);
        if (!query->params[i]) {
            fputs("failed to allocate memory for a parameter\n", stderr);
            goto failure;
        }
    }

    query->callback = callback;
    query->data = data;

    *out = query;
    return 0;

failure:
    reachard_db_query_free(query);
    return 1;
}

static void
reachard_db_enqueue(
    struct reachard_db *db,
    struct reachard_db_query *query
) {
    if (db->queries_tail) {
        db->queries_tail->next = query;
    } else {
        db->queries_head = query;
    }
    db->queries_tail = query;
}

static struct reachard_db_query *
reachard_db_dequeue(struct reachard_db *db) {
    struct reachard_db_query *query = db->queries_head;
    if (!query) {
        return 0;
    }

    db->queries_head = query->next;
    if (!db->queries_head) {
        db->queries_tail = 0;
    }
    query->next = 0;

    return query;
}

static void
reachard_db_flush(struct reachard_db *db) {
    if (PQflush(db->conn) == -1) {
        fputs(PQerrorMessage(db->conn), stderr);
        fputs("failed to flush a database query\n", stderr);
    }
}

static void
reachard_db_send(struct reachard_db *db) {
    struct reachard_db_query *query = db->current;

    const int nParams = query->nparams;
    const Oid *paramTypes = 0;
    const char *const *paramValues = (const char *const *)query->params;
    const int *paramLengths = 0;
    const int *paramFormats = 0;
    int resultFormat = 0;

    if (
        !PQsendQueryParams(
            db->conn, query->statement,
            nParams, paramTypes, paramValues, paramLengths, paramFormats,
            resultFormat
        )
    ) {
        fputs(PQerrorMessage(db->conn), stderr);
        fputs("failed to send a database query\n", stderr);
        return;
    }

    reachard_db_flush(db);
}

static void
reachard_db_close_poll(struct reachard_db *db) {
    uv_poll_stop(&db->poll);
    uv_close((uv_handle_t *)&db->poll, 0);
}

static void
reachard_db_next(struct reachard_db *db) {
    db->current = reachard_db_dequeue(db);
    if (db->current) {
        reachard_db_send(db);
    } else if (db->stopping) {
        reachard_db_close_poll(db);
    }
}

static void
reachard_db_process_results(struct reachard_db *db) {
    PGconn *conn = db->conn;
    PGresult *res = 0;

    while ((res = PQgetResult(conn))) {
        struct reachard_db_query *query = db->current;
        query->callback(db, res, query->data);
        PQclear(res);
    }

    struct reachard_db_query *query = db->current;
    db->current = 0;
    reachard_db_query_free(query);

    reachard_db_next(db);
}

static void
reachard_db_on_poll(uv_poll_t *poll, int status, int events) {
    struct reachard_db *db = poll->data;

    if (status < 0) {
        fputs(uv_strerror(status), stderr);
        fputs("failed to poll the database connection\n", stderr);
        return;
    }

    if (events & UV_DISCONNECT) {
        fputs("disconnected from the socket\n", stderr);
        return;
    }

    if (events & UV_READABLE) {
        if (!PQconsumeInput(db->conn)) {
            fputs(PQerrorMessage(db->conn), stderr);
            fputs("failed to consume database input\n", stderr);
            return;
        }

        if (!PQisBusy(db->conn)) {
            reachard_db_process_results(db);
        }

        return;
    }

    if (events & UV_WRITABLE) {
        if (db->current) {
            reachard_db_flush(db);
        } else {
            reachard_db_next(db);
        }
    }
}

void
reachard_db_init(
    struct reachard_db *db, uv_loop_t *loop, struct reachard_env *env
) {
    memset(db, 0, sizeof(*db));
    db->connstring = env->db_url;
    db->loop = loop;
}

// See https://www.postgresql.org/docs/current/libpq-connect.html
int
reachard_db_connect(struct reachard_db *db) {
    PGconn *conn = 0;
    PGresult *res = 0;

    conn = PQconnectdb(db->connstring);
    if (PQstatus(conn) != CONNECTION_OK) {
        fprintf(stderr, "%s", PQerrorMessage(conn));
        fprintf(stderr, "failed to establish a connection\n");
        goto failure;
    }

    res = PQexec(
        conn,
        "SELECT pg_catalog.set_config('search_path', 'reachard', false)"
    );
    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        fprintf(stderr, "%s", PQresultErrorMessage(res));
        fprintf(stderr, "failed to set the search path\n");
        goto failure;
    }
    PQclear(res);

    db->conn = conn;

    return 0;

failure:
    PQclear(res);
    PQfinish(conn);
    return 1;
}

int
reachard_db_enable_async(struct reachard_db *db, uv_loop_t *loop) {
    if (PQsetnonblocking(db->conn, 1)) {
        fputs(PQerrorMessage(db->conn), stderr);
        fputs("failed to enable non-blocking mode\n", stderr);
        return 1;
    }

    if (uv_poll_init_socket(loop, &db->poll, PQsocket(db->conn))) {
        fputs("failed to initialize the poll handle\n", stderr);
        PQsetnonblocking(db->conn, 0);
        return 1;
    }

    db->poll_initialized = true;
    db->poll.data = db;

    int events = UV_READABLE | UV_WRITABLE;
    if (uv_poll_start(&db->poll, events, reachard_db_on_poll)) {
        fputs("failed to start polling\n", stderr);
    }

    return 0;
}

int
reachard_db_query(
    struct reachard_db *db,
    const char *statement,
    int nparams, const char *const *params,
    reachard_db_callback callback, void *data
) {
    if (db->stopping) {
        fputs("cannot query the database while stopping\n", stderr);
        return 1;
    }

    struct reachard_db_query *query;
    if (
        reachard_db_query_new(
            &query, statement,
            nparams, params,
            callback, data
        )
    ) {
        fputs("failed to create a new database query\n", stderr);
        return 1;
    }

    reachard_db_enqueue(db, query);
    if (!db->current) {
        reachard_db_next(db);
    }

    return 0;
}

void
reachard_db_stop(struct reachard_db *db) {
    db->stopping = true;

    // All sources of database queries should be stopped at this point
    if (!db->current && !db->queries_head) {
        reachard_db_close_poll(db);
    }
}

void
reachard_db_disconnect(struct reachard_db *db) {
    PQfinish(db->conn);
}
