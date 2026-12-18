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

#pragma once

#include <env/env.h>

#include <libpq-fe.h>
#include <uv.h>

struct reachard_db;

typedef void (*reachard_db_callback)(
    struct reachard_db *db,
    PGresult *res,
    void *data
);

struct reachard_db_query {
    char *statement;
    int nparams;
    char **params;
    reachard_db_callback callback;
    void *data;
    struct reachard_db_query *next;
};

struct reachard_db {
    PGconn *conn;
    char *connstring;
    uv_loop_t *loop;
    uv_poll_t poll;
    bool poll_initialized;
    bool stopping;
    struct reachard_db_query *queries_head;
    struct reachard_db_query *queries_tail;
    struct reachard_db_query *current;
};

void
reachard_db_init(
    struct reachard_db *db, uv_loop_t *loop, struct reachard_env *env
);

int
reachard_db_connect(struct reachard_db *db);

int
reachard_db_enable_async(struct reachard_db *db, uv_loop_t *loop);

int
reachard_db_query(
    struct reachard_db *db,
    const char *statement,
    int nparams, const char *const *params,
    reachard_db_callback callback, void *data
);

void
reachard_db_stop(struct reachard_db *db);

void
reachard_db_disconnect(struct reachard_db *db);
