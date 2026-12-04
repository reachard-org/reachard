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

#include <checker/state.h>
#include <database/targets.h>

#include <uthash.h>
#include <uv.h>

// Used as a baton
struct reachard_checker_target {
    uv_timer_t timer;
    struct reachard_checker_state *state;
    int id;
    bool up;
    UT_hash_handle hh;
};

int
reachard_checker_target_init(
    struct reachard_checker_state *state,
    struct reachard_checker_target **target,
    struct reachard_db_target *db_target
);

void
reachard_checker_target_stop(struct reachard_checker_target *target);

void
reachard_checker_target_deinit(struct reachard_checker_target *target);
