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

#include "targets.h"

#include <database/database.h>
#include <database/parse.h>
#include <utils/constants.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libpq-fe.h>

static void
parse_target(struct reachard_db_target *s, PGresult *res, int row) {
    s->id = parse_number(res, row, 0);
    s->name = parse_string(res, row, 1);
    s->url = parse_string(res, row, 2);
    s->interval = parse_number(res, row, 3);
    s->up = parse_boolean(res, row, 4);
}

void
reachard_db_target_init(struct reachard_db_target *target) {
    memset(target, 0, sizeof(*target));
    target->interval = 5;
    target->up = true;
}

void
reachard_db_target_free(struct reachard_db_target *target) {
    free(target->name);
    free(target->url);
}

void
reachard_db_targets_free(struct reachard_db_target *targets, size_t count) {
    if (targets) {
        for (size_t i = 0; i < count; i++) {
            reachard_db_target_free(&targets[i]);
        }
        free(targets);
    }
}

struct reachard_db_targets_add_context {
    reachard_db_targets_add_callback callback;
    void *data;
};

static void
reachard_db_targets_add_complete(
    struct reachard_db *db, PGresult *res, void *data
) {
    struct reachard_db_targets_add_context *context = data;

    int error = 0;
    int id = 0;

    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        fputs(PQresultErrorMessage(res), stderr);
        fputs("failed to run the insert query\n", stderr);
        error = 1;
        goto done;
    }

    id = parse_number(res, 0, 0);

done:
    context->callback(context->data, error, id);

    free(context);
}

int
reachard_db_targets_add(
    struct reachard_db *db,
    struct reachard_db_target target,
    reachard_db_targets_add_callback callback,
    void *data
) {
    struct reachard_db_targets_add_context *context = malloc(sizeof(*context));
    if (!context) {
        fprintf(stderr, "failed to allocate the context\n");
        return 1;
    }

    context->callback = callback;
    context->data = data;

    char interval[REACHARD_INT_STR_LEN];
    snprintf(interval, sizeof(interval), "%d", target.interval);

    const char *params[] = {target.name, target.url, interval};
    const int nparams = sizeof(params) / sizeof(params[0]);

    if (
        reachard_db_query(
            db, "INSERT INTO targets\n"
                "VALUES (DEFAULT, $1, $2, $3, DEFAULT)\n"
                "RETURNING id",
            nparams, params,
            reachard_db_targets_add_complete, context
        )
    ) {
        fputs("failed to initiate an add query\n", stderr);
        free(context);
        return 1;
    }

    return 0;
}

struct reachard_handle_targets_delete_context {
    reachard_db_targets_delete_callback callback;
    void *data;
};

static void
reachard_handle_targets_delete_complete(
    struct reachard_db *db, PGresult *res, void *data
) {
    struct reachard_handle_targets_delete_context *context = data;

    enum reachard_db_targets_delete_result result;

    if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        fputs(PQresultErrorMessage(res), stderr);
        fputs("failed to run the delete query\n", stderr);
        result = REACHARD_DELETE_ERROR;
        goto done;
    }

    char *affected_rows_str = PQcmdTuples(res);
    int affected_rows = atoi(affected_rows_str);

    if (affected_rows) {
        result = REACHARD_DELETE_DELETED;
    } else {
        result = REACHARD_DELETE_NOT_FOUND;
    }

done:
    context->callback(context->data, result);
    free(context);
}

int
reachard_db_targets_delete(
    struct reachard_db *db,
    int id,
    reachard_db_targets_delete_callback callback,
    void *data
) {
    struct reachard_handle_targets_delete_context *context =
        malloc(sizeof(*context));
    if (!context) {
        fputs("failed to allocate the context\n", stderr);
        return 1;
    }

    context->callback = callback;
    context->data = data;

    char id_str[REACHARD_INT_STR_LEN];
    snprintf(id_str, sizeof(id_str), "%d", id);

    const char *params[] = {id_str};

    if (
        reachard_db_query(
            db, "DELETE FROM targets WHERE id = $1",
            1, params,
            reachard_handle_targets_delete_complete, context
        )
    ) {
        free(context);
        return 1;
    }

    return 0;
}

struct reachard_db_targets_get_context {
    reachard_db_targets_get_callback callback;
    void *data;
};

static void
reachard_db_targets_get_complete(
    struct reachard_db *db, PGresult *res, void *data
) {
    struct reachard_db_targets_get_context *context = data;

    enum reachard_db_targets_get_result result;
    struct reachard_db_target *target = 0;

    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        fputs(PQresultErrorMessage(res), stderr);
        fputs("failed to run the select query\n", stderr);
        result = REACHARD_GET_ERROR;
        goto done;
    }

    const int ntargets = PQntuples(res);
    if (!ntargets) {
        result = REACHARD_GET_NOT_FOUND;
        goto done;
    }

    target = &(typeof(*target)){0};
    parse_target(target, res, 0);
    result = REACHARD_GET_FOUND;

done:
    context->callback(context->data, result, target);

    free(context);
}

int
reachard_db_targets_get(
    struct reachard_db *db,
    int id,
    reachard_db_targets_get_callback callback,
    void *data
) {
    struct reachard_db_targets_get_context *context = malloc(sizeof(*context));
    if (!context) {
        fputs("failed to allocate the context\n", stderr);
        return 1;
    }

    context->callback = callback;
    context->data = data;

    char id_str[REACHARD_INT_STR_LEN];
    snprintf(id_str, sizeof(id_str), "%d", id);

    const char *params[] = {id_str};

    if (
        reachard_db_query(
            db, "SELECT * FROM targets WHERE id = $1",
            1, params,
            reachard_db_targets_get_complete, context
        )
    ) {
        fputs("failed to initiate a get query\n", stderr);
        free(context);
        return 1;
    }

    return 0;
}

struct reachard_db_targets_get_all_context {
    reachard_db_targets_get_all_callback callback;
    void *data;
};

static void
reachard_db_targets_get_all_complete(
    struct reachard_db *db, PGresult *res, void *data
) {
    struct reachard_db_targets_get_all_context *context = data;

    int error = 0;
    struct reachard_db_target *targets = 0;
    size_t count = 0;

    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        fputs(PQresultErrorMessage(res), stderr);
        fputs("failed to run the select query\n", stderr);
        error = 1;
        goto done;
    }

    int ntargets = PQntuples(res);
    if (!ntargets) {
        goto done;
    }

    targets = calloc(ntargets, sizeof(struct reachard_db_target));
    if (!targets) {
        fputs("failed to allocate memory for targets\n", stderr);
        error = 1;
        goto done;
    }

    count = ntargets;
    for (int i = 0; i < ntargets; i++) {
        parse_target(&targets[i], res, i);
    }

done:
    context->callback(context->data, error, targets, count);

    free(context);
}

int
reachard_db_targets_get_all(
    struct reachard_db *db,
    reachard_db_targets_get_all_callback callback,
    void *data
) {
    struct reachard_db_targets_get_all_context *context =
        malloc(sizeof(*context));
    if (!context) {
        fputs("failed to allocate the context\n", stderr);
        return 1;
    }

    context->callback = callback;
    context->data = data;

    if (
        reachard_db_query(
            db, "SELECT * FROM targets ORDER BY id",
            0, 0,
            reachard_db_targets_get_all_complete, context
        )
    ) {
        fputs("failed to initiate a get all query\n", stderr);
        free(context);
        return 1;
    }

    return 0;
}

struct reachard_db_targets_replace_context {
    reachard_db_targets_replace_callback callback;
    void *data;
};

static void
reachard_db_targets_replace_complete(
    struct reachard_db *db, PGresult *res, void *data
) {
    struct reachard_db_targets_replace_context *context = data;

    enum reachard_db_targets_replace_result result;

    if (PQresultStatus(res) != PGRES_TUPLES_OK) {
        fputs(PQresultErrorMessage(res), stderr);
        fputs("failed to run the upsert query\n", stderr);
        result = REACHARD_REPLACE_ERROR;
        goto done;
    }

    bool inserted = parse_boolean(res, 0, 0);
    if (inserted) {
        result = REACHARD_REPLACE_INSERTED;
    } else {
        result = REACHARD_REPLACE_REPLACED;
    }

done:
    context->callback(context->data, result);

    free(context);
}

int
reachard_db_targets_replace(
    struct reachard_db *db,
    struct reachard_db_target target,
    int id,
    reachard_db_targets_replace_callback callback,
    void *data
) {
    struct reachard_db_targets_replace_context *context =
        malloc(sizeof(*context));
    if (!context) {
        fputs("failed to allocate the context\n", stderr);
        return 1;
    }

    context->callback = callback;
    context->data = data;

    char id_str[REACHARD_INT_STR_LEN];
    snprintf(id_str, sizeof(id_str), "%d", id);

    char interval_str[REACHARD_INT_STR_LEN];
    snprintf(interval_str, sizeof(interval_str), "%d", target.interval);

    char *up_str = target.up ? "t" : "f";

    const char *params[] = {
        id_str, target.name, target.url, interval_str, up_str
    };
    const int nparams = sizeof(params) / sizeof(params[0]);

    if (
        reachard_db_query(
            db, "INSERT INTO targets\n"
                "VALUES ($1, $2, $3, $4, $5)\n"
                "ON CONFLICT (id)\n"
                "DO UPDATE SET\n"
                "    name = EXCLUDED.name,\n"
                "    url = EXCLUDED.url,\n"
                "    interval = EXCLUDED.interval,\n"
                "    up = EXCLUDED.up\n"
                "RETURNING (xmax = 0)",
            nparams, params,
            reachard_db_targets_replace_complete, context
        )
    ) {
        free(context);
        return 1;
    }

    return 0;
}

struct reachard_db_targets_update_context {
    reachard_db_targets_update_callback callback;
    void *data;
};

static void
reachard_db_targets_update_complete(
    struct reachard_db *db, PGresult *res, void *data
) {
    struct reachard_db_targets_update_context *context = data;

    int error = 0;

    if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        fputs(PQresultErrorMessage(res), stderr);
        fputs("failed to run the update query\n", stderr);
        error = 1;
    }

    context->callback(context->data, error);

    free(context);
}

int
reachard_db_targets_update(
    struct reachard_db *db,
    struct reachard_db_target target,
    struct reachard_db_target_mask target_mask,
    int id,
    reachard_db_targets_update_callback callback,
    void *data
) {
    struct reachard_db_targets_update_context *context =
        malloc(sizeof(*context));
    if (!context) {
        fputs("failed to allocate the context\n", stderr);
        return 1;
    }

    context->callback = callback;
    context->data = data;

    char id_str[REACHARD_INT_STR_LEN];
    snprintf(id_str, sizeof(id_str), "%d", id);

    char *name_str = 0;
    if (target_mask.name) {
        name_str = target.name;
    }

    char *url_str = 0;
    if (target_mask.url) {
        url_str = target.url;
    }

    char *interval_str = 0;
    if (target_mask.interval) {
        char buffer[REACHARD_INT_STR_LEN];
        snprintf(buffer, sizeof(buffer), "%d", target.interval);
        interval_str = buffer;
    }

    char *up_str = 0;
    if (target_mask.up) {
        up_str = target.up ? "t" : "f";
    }

    const char *params[] = {
        id_str, name_str, url_str, interval_str, up_str
    };
    const int nparams = sizeof(params) / sizeof(params[0]);

    if (
        reachard_db_query(
            db, "UPDATE targets SET\n"
                "    name = COALESCE($2, name),\n"
                "    url = COALESCE($3, url),\n"
                "    interval = COALESCE($4, interval),\n"
                "    up = COALESCE($5, up)\n"
                "WHERE id = $1",
            nparams, params,
            reachard_db_targets_update_complete, context
        )
    ) {
        free(context);
        return 1;
    }

    return 0;
}
