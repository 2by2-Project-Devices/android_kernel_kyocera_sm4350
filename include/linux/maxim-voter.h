/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (c) 2016-2020 The Linux Foundation. All rights reserved.
 */
/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2022 KYOCERA Corporation
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */

#ifndef __MAXIM_VOTER_H
#define __MAXIM_VOTER_H

#include <linux/mutex.h>

struct maxim_votable;

enum maxim_votable_type {
	MAXIM_VOTE_MIN,
	MAXIM_VOTE_MAX,
	MAXIM_VOTE_SET_ANY,
	MAXIM_NUM_VOTABLE_TYPES,
};

bool maxim_is_client_vote_enabled(struct maxim_votable *votable, const char *client_str);
bool maxim_is_client_vote_enabled_locked(struct maxim_votable *votable,
							const char *client_str);
bool maxim_is_override_vote_enabled(struct maxim_votable *votable);
bool maxim_is_override_vote_enabled_locked(struct maxim_votable *votable);
int maxim_get_client_vote(struct maxim_votable *votable, const char *client_str);
int maxim_get_client_vote_locked(struct maxim_votable *votable, const char *client_str);
int maxim_get_effective_result(struct maxim_votable *votable);
int maxim_get_effective_result_locked(struct maxim_votable *votable);
const char *maxim_get_effective_client(struct maxim_votable *votable);
const char *maxim_get_effective_client_locked(struct maxim_votable *votable);
int maxim_vote(struct maxim_votable *votable, const char *client_str, bool state, int val);
int maxim_vote_override(struct maxim_votable *votable, const char *override_client,
		  bool state, int val);
int maxim_rerun_election(struct maxim_votable *votable);
struct maxim_votable *maxim_find_votable(const char *name);
struct maxim_votable *maxim_create_votable(const char *name,
				int votable_type,
				int (*callback)(struct maxim_votable *votable,
						void *data,
						int effective_result,
						const char *effective_client),
				void *data);
void maxim_destroy_votable(struct maxim_votable *votable);
void maxim_lock_votable(struct maxim_votable *votable);
void maxim_unlock_votable(struct maxim_votable *votable);

#endif /* __MAXIM_VOTER_H */
