/* Declarations for the syntax check only (unverified: docs pages not reachable;
 * argument list taken from usage in QNX 8.0 code). Include <sys/iofunc.h> first
 * so RESMGR_HANDLE_T is the program's attribute type. */
#ifndef APICHECK_SECPOL_SECPOL_H
#define APICHECK_SECPOL_SECPOL_H
#include <stdbool.h>
#include <sys/resmgr.h>
typedef struct secpol_file secpol_file_t;
int secpol_resmgr_attach(secpol_file_t *handle, dispatch_t *dpp, resmgr_attr_t *attr, const char *path,
                         enum _file_type file_type, unsigned flags, const resmgr_connect_funcs_t *connect_funcs,
                         const resmgr_io_funcs_t *io_funcs, RESMGR_HANDLE_T *handle_, bool *from_policy);
int secpol_transition_type(secpol_file_t *handle, const char *name, unsigned flags);
#endif
