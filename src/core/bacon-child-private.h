/*
 * Copyright (C) 2026
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#ifndef BACON_CHILD_PRIVATE_H
#define BACON_CHILD_PRIVATE_H

#include <glib.h>
#include "bacon-shell.h"

G_BEGIN_DECLS

/*
 * BaconChild:
 *
 * What a forked child does, decided before the fork.  In a process with
 * threads the child may hold copies of locks that nobody will release, of
 * malloc's and GLib's among them, so it may only make async-signal-safe
 * calls: bacon_child_redirect() and bacon_child_exec() make no others.
 */
typedef struct _BaconChild BaconChild;

/* Whether a fork of this process can only be followed by an exec. */
G_GNUC_INTERNAL gboolean bacon_child_must_exec (void);

/* pipe(), with ends that no other child inherits and that are not 0, 1 or 2. */
G_GNUC_INTERNAL gboolean bacon_child_pipe (int fds[2]);

G_GNUC_INTERNAL BaconChild *bacon_child_new (void);
G_GNUC_INTERNAL void        bacon_child_free (BaconChild *self);

/* First of all: what else is opened keeps clear of the descriptors named. */
G_GNUC_INTERNAL void bacon_child_set_redirections (BaconChild *self,
                                                   GPtrArray  *redirections);

/* @argv is borrowed.  Without @path the name is looked up where @shell
 * looks; without @shell too, where this process does. */
G_GNUC_INTERNAL void bacon_child_set_program (BaconChild  *self,
                                              BaconShell  *shell,
                                              const gchar *path,
                                              gchar      **argv);

/* Runs @program as a copy of the shell with the state in @fd, which is closed. */
G_GNUC_INTERNAL void bacon_child_set_subshell (BaconChild  *self,
                                               const gchar *program,
                                               int          fd);

/* The child prints @message, which is taken, and exits with @status. */
G_GNUC_INTERNAL void bacon_child_set_failure (BaconChild *self,
                                              gchar      *message,
                                              gint        status);

/* A descriptor to read @text from, or -1; not for a child. */
G_GNUC_INTERNAL int bacon_redirection_open_text (const gchar *text,
                                                 gboolean     newline);

/* In the child: */
G_GNUC_INTERNAL void     bacon_child_reset_signals (void);
G_GNUC_INTERNAL void     bacon_child_enter_background (gboolean own_group);
/* From here on ^C ends neither this process nor what it starts. */
G_GNUC_INTERNAL void     bacon_child_ignore_interrupts (void);
G_GNUC_INTERNAL gboolean bacon_child_redirect (BaconChild *self);
G_GNUC_INTERNAL void     bacon_child_exec (BaconChild *self) G_GNUC_NORETURN;

G_DEFINE_AUTOPTR_CLEANUP_FUNC(BaconChild, bacon_child_free)

G_END_DECLS

#endif /* BACON_CHILD_PRIVATE_H */
