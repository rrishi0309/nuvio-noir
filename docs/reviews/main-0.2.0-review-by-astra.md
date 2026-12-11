# Independent review of Nuvio Noir 0.2.0

Reviewed source at `f3cdc962` against `c89f6667`. The release tag points to `0440027f`. Findings describe code paths or host-side observations. The C6 has not run this build.

## Must fix before the owner's TV session

1. **TV sign-out can sign the phone out too.** `src/core/nuvio.c:288` sends an unscoped logout. Even backing out of the sign-in profile chooser calls it through `src/screens/login.c:226`. With independent sessions for the same user, Supabase's HTTP handler defaults an absent scope to global and revokes the phone's refresh session as well. The phone can look healthy until its current access token expires. Send an explicitly local logout for the captured TV session. Cover Back and explicit sign-out with a request-construction test. This is inherited behavior on the fork's default sign-in path. [Supabase logout handler](https://github.com/supabase/auth/blob/master/internal/api/logout.go) · [Sign-out scopes](https://supabase.com/docs/guides/auth/signout)

2. **A late refresh can restore credentials after logout.** `src/core/nuvio.c:149` queues a refresh when the token has less than a minute left, including for logout itself. Logout clears the local account at line 289. A successful response then unconditionally calls `keep_tokens` at line 223, persists the old user and both tokens at line 216, and dispatches waiting requests. A subsequent sign-in that completes before that reply can also have its credentials replaced. Capture an auth-session generation on refreshes, invalidate it at logout/account replacement and drop callbacks and waiters from an old generation. Revoke the captured session directly without refreshing it into the live store.
