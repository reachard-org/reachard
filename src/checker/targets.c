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

#include <checker/state.h>
#include <database/targets.h>

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <curl/curl.h>
#include <uv.h>

static void
on_db_update(void *data, int error) {
    struct reachard_checker_transfer *transfer =
        (struct reachard_checker_transfer *)data;
    struct reachard_checker_target *target =
        (struct reachard_checker_target *)transfer->data;

    if (error) {
        fputs("failed to update the status of a target\n", stderr);
    }

    reachard_checker_state_minus_task(target->state);
    free(transfer);
}

static void
on_transfer_complete(struct reachard_checker_transfer *transfer) {
    struct reachard_checker_target *target =
        (struct reachard_checker_target *)transfer->data;
    struct reachard_db *db = target->state->db;

    CURL *easy = transfer->message->easy_handle;

    char *url;
    curl_easy_getinfo(easy, CURLINFO_EFFECTIVE_URL, &url);

    long status;
    curl_easy_getinfo(easy, CURLINFO_RESPONSE_CODE, &status);

    time_t epoch;
    time(&epoch);

    bool up;
    CURLcode err = transfer->message->data.result;
    if (err) {
        fprintf(stderr, "%s --> ERROR %d at %jd\n", url, err, epoch);
        up = false;
    } else {
        fprintf(stderr, "%s --> %ld at %jd\n", url, status, epoch);
        up = (status >= 200 && status <= 299);
    }

    if (up != target->up) {
        fprintf(stderr, "status for %s changed to %d\n", url, up);
        target->up = up;

        struct reachard_db_target db_target = {0};
        struct reachard_db_target_mask db_target_mask = {0};

        db_target.up = up;
        db_target_mask.up = 1;

        if (
            reachard_db_targets_update(
                db, db_target, db_target_mask, target->id,
                on_db_update, transfer
            )
        ) {
            fputs("failed to update the status of a target\n", stderr);
            goto done;
        };

        return;
    }

done:
    reachard_checker_state_minus_task(target->state);
    free(transfer);
}

static void
on_db_get(
    void *data,
    enum reachard_db_targets_get_result result,
    struct reachard_db_target db_target
) {
    struct reachard_checker_target *target = data;
    struct reachard_checker_state *state = target->state;

    switch (result) {
    case REACHARD_GET_NOT_FOUND:
        fprintf(
            stderr,
            "tried to run the timer on a non-existing target with id %d\n",
            target->id
        );
        return;
    case REACHARD_GET_ERROR:
        fputs("failed to get the target from the database\n", stderr);
        return;
    case REACHARD_GET_FOUND:
    }

    struct reachard_checker_transfer *transfer =
        malloc(sizeof(struct reachard_checker_transfer));
    if (!transfer) {
        fputs("failed to allocate memory for a transfer\n", stderr);
        reachard_db_target_free(&db_target);
        return;
    }

    transfer->complete = on_transfer_complete;
    transfer->data = target;

    CURL *easy = curl_easy_init();
    curl_easy_setopt(easy, CURLOPT_URL, db_target.url);
    curl_easy_setopt(easy, CURLOPT_NOBODY, (long)1);
    curl_easy_setopt(easy, CURLOPT_PRIVATE, transfer);

    curl_multi_add_handle(state->multi, easy);

    reachard_db_target_free(&db_target);
}

static void
on_tick(uv_timer_t *timer) {
    struct reachard_checker_target *target =
        (struct reachard_checker_target *)timer;

    struct reachard_checker_state *state = target->state;

    if (
        reachard_db_targets_get(
            state->db, target->id,
            on_db_get, target
        )
    ) {
        fputs("failed to get the target from the database\n", stderr);
    }

    reachard_checker_state_plus_task(target->state);
}

int
reachard_checker_target_init(
    struct reachard_checker_state *state,
    struct reachard_checker_target **target,
    struct reachard_db_target *db_target
) {
    *target = malloc(sizeof(struct reachard_checker_target));
    if (!*target) {
        fprintf(stderr, "failed to allocate memory for a target\n");
        return 1;
    }

    (*target)->state = state;
    (*target)->id = db_target->id;
    (*target)->up = db_target->up;

    uv_timer_init(state->loop, &(*target)->timer);
    reachard_checker_state_plus_handle(state);
    (*target)->timer.data = state;

    int interval_ms = db_target->interval * 1000;
    uv_timer_start(&(*target)->timer, on_tick, 0, interval_ms);

    return 0;
}

static void
on_timer_close(uv_handle_t *handle) {
    struct reachard_checker_state *state = handle->data;

    reachard_checker_state_minus_handle(state);
}

void
reachard_checker_target_stop(struct reachard_checker_target *target) {
    uv_timer_stop(&target->timer);
    uv_close((uv_handle_t *)&target->timer, on_timer_close);
}

void
reachard_checker_target_deinit(struct reachard_checker_target *target) {
    free(target);
}
