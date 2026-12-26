/* What this version adds to the original game. The player can switch off each of them: see
   mods_window() in cgui/cgmenus.c. The settings file has them in this order, so new ones have
   to come at the end. */
enum {MOD_WINGS,           /* Wings break when they have to carry too much */
      MOD_FLAMES,          /* Of the engines, and nozzles that move */
      MOD_SMOKE,           /* Of the engines, and contrails */
      MOD_VAPOR,           /* White streaks behind the wing tips */
      MOD_PIECES,          /* An aircraft that crashes breaks */
      MOD_EXPLOSIONS,      /* With fire */
      MOD_OBSTACLES,       /* Buildings, the ship and the targets are solid */
      nmods};

extern bool mods[nmods];   /* In VERTIGO.C */
