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

#include "client.h"

#include <client/watcher.h>
#include <database/database.h>

#include <stdio.h>

#include <uv.h>

int
reachard_client_init(
    struct reachard_client *client, uv_loop_t *loop, struct reachard_db db
) {
    client->loop = loop;

    if (reachard_client_watcher_init(&client->watcher, db, client->loop)) {
        fprintf(stderr, "failed to initialize the watcher\n");
        return 1;
    }

    return 0;
}

int
reachard_client_start(struct reachard_client *client) {
    if (reachard_client_watcher_start(&client->watcher)) {
        fprintf(stderr, "failed to start the watcher\n");
        return 1;
    }

    return 0;
}

void
reachard_client_stop(struct reachard_client *client) {
    reachard_client_watcher_stop(&client->watcher);
}

void
reachard_client_deinit(struct reachard_client *client) {
    reachard_client_watcher_deinit(&client->watcher);
}
