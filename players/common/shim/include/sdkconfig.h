#pragma once
/*
 * The player's sdkconfig.h: the menuconfig values the firmware sources use,
 * taken from the run-time settings (config file / command line) instead.
 * Included first in every firmware source (-include sdkconfig.h).
 */
#include "player_config.h"

#define CONFIG_MAST_DISPLAY_ID          (g_cfg.id)
#define CONFIG_MAST_BOARD_NAME          (g_cfg.board)
#define CONFIG_MAST_SK_HOST             (g_cfg.sk_host)
#define CONFIG_MAST_SK_PORT             (g_cfg.sk_port)
#define CONFIG_MAST_SK_TLS              (g_cfg.sk_tls)
#define CONFIG_MAST_SK_TOKEN            (g_cfg.sk_token)
#define CONFIG_MAST_ROTATION_OFFSET     (g_cfg.rot_offset)
#define CONFIG_MAST_TOUCH               1
#define CONFIG_MAST_TOUCH_SWIPE_MIN_PX  (g_cfg.swipe_min_px)
#define CONFIG_MAST_TOUCH_LONG_MS       (g_cfg.long_ms)
#define MAST_FIXED_SERVER_TEXT          "player setting"
