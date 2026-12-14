/* Settings by name: one table drives feederd's settings file, the Python
 * binding and the tuner, so a setting has one name everywhere. */
#ifndef MIDAIR_SETTINGS_H
#define MIDAIR_SETTINGS_H

#include "md_types.h"

/* Set a field by name. Returns 0, or -1 for an unknown name or a value the
 * field cannot hold (NaN, out of range, non-integer for counters). Array
 * fields are named with their index: single_w0..single_w5,
 * single_phase_max_a0..2. */
int md_settings_set(md_settings *s, const char *name, double v);
int md_settings_get(const md_settings *s, const char *name, double *v);
/* Name of field i, or NULL past the end (for listing). */
const char *md_settings_name(unsigned i);

/* Apply a settings text for feeder n (1..8): "name value" lines, '#'
 * comments, mode by word (full, single, base_51, base_46bc), sections
 * [F1]..[F8] for one feeder. Returns 0, or -line of the first bad line
 * (nothing after it is applied). */
int md_settings_parse(md_settings *s, const char *text, int feeder);

#endif
