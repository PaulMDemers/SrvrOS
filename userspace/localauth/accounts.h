#ifndef LOCAL_AUTH_ACCOUNTS_H
#define LOCAL_AUTH_ACCOUNTS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define LOCAL_AUTH_NAME_MAX 31
#define LOCAL_AUTH_HOME_MAX 80
#define LOCAL_AUTH_PASSWORD_MAX 128
#define LOCAL_AUTH_PASSWORD_MIN 15
#define LOCAL_AUTH_ACCOUNT_LIMIT 64
struct local_session_identity {
    char home[LOCAL_AUTH_HOME_MAX + 1];
    uint32_t uid, gid;
    bool administrator;
};
struct local_account_summary {
    char name[LOCAL_AUTH_NAME_MAX + 1];
    uint32_t uid, gid;
    bool enabled, administrator, archived;
};
int local_account_parse_id(const char *text, uint32_t *id);
/* Read-only committed-store validation; does not resolve pending markers. */
int local_account_validate_store(void);
int local_account_start_attempts(void);
/* Privileged callers supply NULL for rejected input. Identity is cleared on failure. */
bool local_account_authenticate(const char *name, const char *password, size_t length,
                                struct local_session_identity *identity);
int local_account_add(const char *name, uint32_t uid, uint32_t gid, const char *password);
int local_account_clear_orphan(const char *name);
int local_account_archive(const char *name);
int local_account_add_owner(const char *name,const char *password);
int local_account_disable(const char *name);
int local_account_enable(const char *name);
int local_account_recover_store(bool clear);
int local_account_reset_password(const char *name, const char *password);
int local_account_set_administrator(const char *name, bool administrator);
int local_account_list(struct local_account_summary *accounts, size_t capacity);
#ifdef LOCAL_AUTH_ACCOUNT_VM_TEST
enum local_auth_account_phase {
    LOCAL_AUTH_ACCOUNT_BEFORE_RENAME,
    LOCAL_AUTH_ACCOUNT_AFTER_RENAME,
};
void local_auth_account_checkpoint(enum local_auth_account_phase phase);
#endif
#endif
