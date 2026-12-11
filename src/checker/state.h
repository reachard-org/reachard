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

#include <database/database.h>

#include <curl/curl.h>
#include <uv.h>

struct reachard_checker_state {
    struct reachard_db *db;
    uv_loop_t *loop;
    CURLM *multi;
    uv_timer_t timer;
    int tasks;
    int handles;
    bool stopping;
};

struct reachard_checker_transfer {
    void (*complete)(struct reachard_checker_transfer *transfer);
    void *data;
    CURLMsg *message;
};

int
reachard_checker_state_init(
    struct reachard_checker_state *state,
    struct reachard_db *db,
    uv_loop_t *loop
);

void
reachard_checker_state_prepare(struct reachard_checker_state *state);

void
reachard_checker_state_plus_task(struct reachard_checker_state *state);

void
reachard_checker_state_minus_task(struct reachard_checker_state *state);

void
reachard_checker_state_plus_handle(struct reachard_checker_state *state);

void
reachard_checker_state_minus_handle(struct reachard_checker_state *state);

void
reachard_checker_state_stop(struct reachard_checker_state *state);

void
reachard_checker_state_deinit(struct reachard_checker_state *state);
