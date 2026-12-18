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

#include <stddef.h>

struct reachard_db_target {
    int id;
    char *name;
    char *url;
    int interval;
    bool up;
};

struct reachard_db_target_mask {
    unsigned int name : 1;
    unsigned int url : 1;
    unsigned int interval : 1;
    unsigned int up : 1;
};

void
reachard_db_target_init(struct reachard_db_target *target);

void
reachard_db_target_free(struct reachard_db_target *target);

void
reachard_db_targets_free(struct reachard_db_target *targets, size_t count);

typedef void (*reachard_db_targets_add_callback)(
    void *data,
    int error,
    int id
);

int
reachard_db_targets_add(
    struct reachard_db *db,
    struct reachard_db_target target,
    reachard_db_targets_add_callback callback,
    void *data
);

enum reachard_db_targets_delete_result {
    REACHARD_DELETE_DELETED,
    REACHARD_DELETE_NOT_FOUND,
    REACHARD_DELETE_ERROR
};

typedef void (*reachard_db_targets_delete_callback)(
    void *data,
    enum reachard_db_targets_delete_result result
);

int
reachard_db_targets_delete(
    struct reachard_db *db,
    int id,
    reachard_db_targets_delete_callback callback,
    void *data
);

enum reachard_db_targets_get_result {
    REACHARD_GET_FOUND,
    REACHARD_GET_NOT_FOUND,
    REACHARD_GET_ERROR
};

typedef void (*reachard_db_targets_get_callback)(
    void *data,
    enum reachard_db_targets_get_result result,
    struct reachard_db_target *target
);

int
reachard_db_targets_get(
    struct reachard_db *db,
    int id,
    reachard_db_targets_get_callback callback,
    void *data
);

typedef void (*reachard_db_targets_get_all_callback)(
    void *data,
    int error,
    struct reachard_db_target *targets,
    size_t count
);

int
reachard_db_targets_get_all(
    struct reachard_db *db,
    reachard_db_targets_get_all_callback callback,
    void *data
);

enum reachard_db_targets_replace_result {
    REACHARD_REPLACE_INSERTED,
    REACHARD_REPLACE_REPLACED,
    REACHARD_REPLACE_ERROR
};

typedef void (*reachard_db_targets_replace_callback)(
    void *data,
    enum reachard_db_targets_replace_result result
);

int
reachard_db_targets_replace(
    struct reachard_db *db,
    struct reachard_db_target target,
    int id,
    reachard_db_targets_replace_callback callback,
    void *data
);

typedef void (*reachard_db_targets_update_callback)(
    void *data,
    int error
);

int
reachard_db_targets_update(
    struct reachard_db *db,
    struct reachard_db_target target,
    struct reachard_db_target_mask mask,
    int id,
    reachard_db_targets_update_callback callback,
    void *data
);
