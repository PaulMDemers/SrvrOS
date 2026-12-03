#ifndef LOCAL_AUTH_DESKTOP_LOGIN_H
#define LOCAL_AUTH_DESKTOP_LOGIN_H

#include "accounts.h"

enum local_desktop_prompt_result { LOCAL_PROMPT_FAILED, LOCAL_PROMPT_AUTHENTICATED, LOCAL_PROMPT_SWITCH };
enum local_desktop_prompt_result local_desktop_prompt(const char *status,const char *locked_name,
    struct local_session_identity *identity);
int local_desktop_enroll(void);
int local_desktop_manage_users(void);

#endif
