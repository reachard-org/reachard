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

#include "checker.h"

#include <checker/state.h>
#include <checker/targets.h>
#include <database/database.h>
#include <database/targets.h>

#include <stdio.h>
#include <stdlib.h>

#include <uthash.h>
#include <uv.h>

int
reachard_checker_init(
    struct reachard_checker *checker,
    uv_loop_t *loop,
    struct reachard_db *db
) {
    checker->targets = 0;

    if (reachard_checker_state_init(&checker->state, db, loop)) {
        fprintf(stderr, "failed to initialize the state\n");
        return 1;
    }

    return 0;
}

static void
reachard_checker_start_complete(
    void *data,
    int error,
    struct reachard_db_target *db_targets,
    size_t count
) {
    struct reachard_checker *checker = data;

    if (error) {
        fputs("failed to get targets from the database\n", stderr);
        return;
    }

    struct reachard_checker_target *target;
    for (size_t i = 0; i < count; i++) {
        if (
            reachard_checker_target_init(
                &checker->state, &target, &db_targets[i]
            )
        ) {
            fputs("failed to initialize a target\n", stderr);
            break;
        }
        HASH_ADD_INT(checker->targets, id, target);
    }

    reachard_checker_state_minus_task(&checker->state);
    reachard_db_targets_free(db_targets, count);
}

int
reachard_checker_start(struct reachard_checker *checker) {
    reachard_checker_state_prepare(&checker->state);

    if (
        reachard_db_targets_get_all(
            checker->state.db,
            reachard_checker_start_complete, checker
        )
    ) {
        fputs("failed to get targets from the database\n", stderr);
        reachard_checker_state_stop(&checker->state);
        return 1;
    }

    reachard_checker_state_plus_task(&checker->state);
    return 0;
}

struct reachard_db_targets_add_context {
    struct reachard_checker *checker;
    int id;
};

static void
reachard_checker_add_complete(
    void *data,
    enum reachard_db_targets_get_result result,
    struct reachard_db_target db_target
) {
    struct reachard_db_targets_add_context *context = data;
    struct reachard_checker *checker = context->checker;

    switch (result) {
    case REACHARD_GET_NOT_FOUND:
        fprintf(
            stderr,
            "tried to add a non-existing target with id %d\n", context->id
        );
        goto context;
    case REACHARD_GET_ERROR:
        fputs("failed to get the target from the database\n", stderr);
        goto context;
    case REACHARD_GET_FOUND:
    }

    struct reachard_checker_target *target;
    if (
        reachard_checker_target_init(
            &checker->state, &target, &db_target
        )
    ) {
        fputs("failed to initialize a target\n", stderr);
        goto target;
    }

    HASH_ADD_INT(checker->targets, id, target);

target:
    reachard_checker_state_minus_task(&checker->state);
    reachard_db_target_free(&db_target);
context:
    free(context);
}

int
reachard_checker_add(
    struct reachard_checker *checker, int id
) {
    struct reachard_db_targets_add_context *context = malloc(sizeof(*context));
    if (!context) {
        fputs("failed to allocate the context\n", stderr);
        return 1;
    }

    context->checker = checker;
    context->id = id;

    if (
        reachard_db_targets_get(
            checker->state.db, id,
            reachard_checker_add_complete, context
        )
    ) {
        fputs("failed to get the target from the database\n", stderr);
        free(context);
        return 1;
    };

    reachard_checker_state_plus_task(&checker->state);
    return 0;
}

void
reachard_checker_delete(
    struct reachard_checker *checker, int id
) {
    struct reachard_checker_target *target = 0;

    HASH_FIND_INT(checker->targets, &id, target);
    if (target) {
        HASH_DEL(checker->targets, target);
        reachard_checker_target_deinit(target);
    }
}

void
reachard_checker_stop(struct reachard_checker *checker) {
    struct reachard_checker_target *target, *tmp;

    HASH_ITER(hh, checker->targets, target, tmp) {
        reachard_checker_target_stop(target);
    }

    reachard_checker_state_stop(&checker->state);
}

void
reachard_checker_deinit(struct reachard_checker *checker) {
    struct reachard_checker_target *target, *tmp;

    HASH_ITER(hh, checker->targets, target, tmp) {
        reachard_checker_target_deinit(target);
    }
    HASH_CLEAR(hh, checker->targets);

    reachard_checker_state_deinit(&checker->state);
}
