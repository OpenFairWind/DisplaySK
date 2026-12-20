#pragma once
/* LV_ASSERT_HANDLER for the player: log and exit, so the service manager
   (systemd, launchd) starts a fresh player instead of a frozen screen. */
void player_assert_fail(const char *file, int line);
#undef LV_ASSERT_HANDLER
#define LV_ASSERT_HANDLER player_assert_fail(__FILE__, __LINE__);
