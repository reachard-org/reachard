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
#include <database/database.h>

#include <uv.h>

struct reachard_checker {
    struct reachard_checker_state state;
    // A hash table where `id` maps to `target`
    struct reachard_checker_target *targets;
};

int
reachard_checker_init(
    struct reachard_checker *checker,
    uv_loop_t *loop,
    struct reachard_db db
);

int
reachard_checker_start(struct reachard_checker *checker);

int
reachard_checker_add(
    struct reachard_checker *checker, int id
);

void
reachard_checker_delete(
    struct reachard_checker *checker, int id
);

void
reachard_checker_stop(struct reachard_checker *checker);

void
reachard_checker_deinit(struct reachard_checker *checker);
