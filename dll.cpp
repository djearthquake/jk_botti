//
// JK_Botti - be more human!
//
// dll.cpp
//

#include <string.h>

#include <malloc.h>

#include <extdll.h>
#include <dllapi.h>
#include <h_export.h>
#include <meta_api.h>
#include <entity_state.h>
#include <pm_defs.h>
#include <time.h>

#include "bot.h"
#include "bot_func.h"
#include "waypoint.h"
#include "bot_skill.h"
#include "bot_weapons.h"
#include "bot_sound.h"
#include "player.h"
#include "bot_config_init.h"

#include "bot_query_hook.h"
#include "bot_trace.h"

extern enginefuncs_t g_engfuncs;
extern globalvars_t  *gpGlobals;
extern char g_argv[1024*3];
extern char g_arg1[1024];
extern char g_arg2[1024];
extern char g_arg3[1024];
extern qboolean g_waypoint_on;
extern qboolean g_auto_waypoint;
extern qboolean g_path_waypoint;
extern qboolean g_path_waypoint_enable;
extern qboolean g_waypoint_updated;
extern int num_waypoints;  // number of waypoints currently in use
extern WAYPOINT waypoints[MAX_WAYPOINTS];
extern float wp_display_time[MAX_WAYPOINTS];
extern bot_t bots[32];
extern qboolean b_observer_mode;
extern qboolean b_botdontshoot;
extern qboolean g_in_intermission;
extern BOOL wp_matrix_save_on_mapend;

extern char g_team_list[TEAMPLAY_TEAMLISTLENGTH];
extern char g_team_names[MAX_TEAMS][MAX_TEAMNAME_LENGTH];
extern int g_team_scores[MAX_TEAMS];
extern int g_num_teams;
extern qboolean g_team_limit;

int submod_id = SUBMOD_HLDM;
int submod_weaponflag = WEAPON_SUBMOD_HLDM;

int m_spriteTexture = 0;
int default_bot_skill = 2;
int bot_add_level_tag = 0;   // use [lvl%d] for bots (where %d is skill level of bot)
int bot_chat_percent = 10;   // percent of time to chat
int bot_taunt_percent = 20;  // percent of time to taunt after kill
int bot_whine_percent = 10;  // percent of time to whine after death
int bot_endgame_percent = 40; // percent of time to chat after endgame
int bot_logo_percent = 40;   // percent of time to spray logo after kill

int bot_chat_tag_percent = 80;   // percent of the time to drop clan tag
int bot_chat_drop_percent = 10;  // percent of the time to drop characters
int bot_chat_swap_percent = 10;  // percent of the time to swap characters
int bot_chat_lower_percent = 50; // percent of the time to lowercase chat

int team_balancetype = 1;
char *team_blockedlist;

float bot_think_spf = 1.0/30.0; // == 1 / (30 fps)

qboolean b_random_color = TRUE;
float bot_check_time = 60.0;
int min_bots = -1;
int max_bots = -1;

cvar_t jk_botti_min_bots_cvar = { "min_bots", "-1", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
cvar_t jk_botti_max_bots_cvar = { "max_bots", "-1", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
cvar_t jk_botti_bot_join_after_player_cvar = { "bot_join_after_player", "0", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
int num_bots = 0;
int prev_num_bots = 0;;
edict_t *listenserver_edict = NULL;
float welcome_time = 0.0;
qboolean welcome_sent = FALSE;
int bot_stop = 0;
int frame_count = 0;
int randomize_bots_on_mapchange = 0;
int debug_minmax = 0;
int bot_shoot_breakables = 2; // 0=never, 1=always, 2=only path-blocking (default)
qboolean bot_join_after_player = FALSE;

qboolean is_team_play = FALSE;
qboolean checked_teamplay = FALSE;
qboolean g_is_ctf_map = FALSE;

FILE *bot_cfg_fp = NULL;
int bot_cfg_linenumber = 0;
qboolean need_to_open_cfg = TRUE;
float bot_cfg_pause_time = 0.0;
qboolean spawn_time_reset = FALSE;
float waypoint_time = 0.0;
player_t players[32];

// CTF / flag-runner (demo) state
int bot_ctf_flagrunner_mode = 0;
int bot_ctf_flagrunner_learn_captures = 3;
int bot_ctf_flagrunner_announce = 0;
int bot_ctf_max_flag_attackers = 2; // how many bots per team chase the enemy flag
int bot_ctf_navigation = 0; // 0 = waypoint+direct, 1 = direct only, 2 = waypoint only
int bot_ctf_tripmine = 1; // 1 = bots may lay trip mines while defending their base
float bot_wp_cell = 200.0f; // waypoint generator grid spacing
int bot_auto_gen_waypoints = 0; // 1 = generate waypoints at map start if none exist
static qboolean g_auto_gen_pending = FALSE;

static qboolean g_bot_ctf_map_learned = FALSE;
static int g_bot_ctf_map_bot_captures = 0;
static qboolean g_flagrunner_announced = FALSE;
static char g_ctf_learn_mapname[64] = {0};

cvar_t bot_ctf_flagrunner_mode_cvar = { "bot_ctf_flagrunner_mode", "0", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
cvar_t bot_ctf_flagrunner_learn_captures_cvar = { "bot_ctf_flagrunner_learn_captures", "3", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
// 0 = off, >0 = show demo banner once (mode 2)
cvar_t bot_ctf_flagrunner_announce_cvar = { "bot_ctf_flagrunner_announce", "0", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
// How many bots per team actively chase the enemy flag (rest defend/intercept)
cvar_t bot_ctf_max_flag_attackers_cvar = { "bot_ctf_max_flag_attackers", "2", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
cvar_t bot_ctf_navigation_cvar = { "bot_ctf_navigation", "0", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
cvar_t bot_ctf_tripmine_cvar = { "bot_ctf_tripmine", "1", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
cvar_t bot_wp_cell_cvar = { "jk_botti_wp_cell", "400", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
cvar_t bot_auto_gen_cvar = { "jk_botti_auto_gen_waypoints", "0", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};

// CTF team handling mode (as seen in prior builds/logs); 1 = alternating/balanced default
int jk_botti_ctf_team_mode = 1;
cvar_t jk_botti_ctf_team_mode_cvar = { "jk_botti_ctf_team_mode", "1", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};

static unsigned short FixedUnsigned16Local(float value, float scale)
{
   int output = (int)(value * scale);
   if (output < 0) output = 0;
   if (output > 0xFFFF) output = 0xFFFF;
   return (unsigned short)output;
}

static short FixedSigned16Local(float value, float scale)
{
   int output = (int)(value * scale);
   if (output > 32767) output = 32767;
   if (output < -32768) output = -32768;
   return (short)output;
}

qboolean BotCTFFlagRunnerActive(void)
{
   if (!g_is_ctf_map)
      return FALSE;
   switch (bot_ctf_flagrunner_mode)
   {
      case 2: return TRUE;
      case 1: return g_bot_ctf_map_learned ? TRUE : FALSE;
      default: return FALSE;
   }
}

qboolean BotCTFFlagRunnerDemoTruce(void)
{
   // mode 2 demo/truce flag for callers (keep simple)
   return (g_is_ctf_map && bot_ctf_flagrunner_mode == 2) ? TRUE : FALSE;
}

static void BotCTFSaveLearnState(void)
{
   if (!g_ctf_learn_mapname[0])
      return;
   char path[256];
   UTIL_BuildFileName_N(path, sizeof(path), "ctf_learn.ini", NULL);

   typedef struct { char map[64]; int cap; } ent_t;
   ent_t ents[128]; int n = 0;
   FILE *fp = fopen(path, "r");
   if (fp)
   {
      char line[256];
      while (fgets(line, sizeof(line), fp) && n < 128)
      {
         char m[64]; int c = 0;
         if (sscanf(line, "%63s %d", m, &c) == 2)
         {
            if (stricmp(m, g_ctf_learn_mapname) != 0)
            {
               safe_strcopy(ents[n].map, sizeof(ents[n].map), m);
               ents[n].cap = c;
               n++;
            }
         }
      }
      fclose(fp);
   }
   fp = fopen(path, "w");
   if (!fp) return;
   for (int i = 0; i < n; i++)
      fprintf(fp, "%s %d\n", ents[i].map, ents[i].cap);
   fprintf(fp, "%s %d\n", g_ctf_learn_mapname, g_bot_ctf_map_bot_captures);
   fclose(fp);
}

void BotOnBotCaptureFlag(bot_t &pBot)
{
   if (!g_is_ctf_map || !pBot.is_used)
      return;
   g_bot_ctf_map_bot_captures++;
   if (bot_ctf_flagrunner_learn_captures > 0 &&
       g_bot_ctf_map_bot_captures >= bot_ctf_flagrunner_learn_captures)
      g_bot_ctf_map_learned = TRUE;
   BotCTFSaveLearnState();
}

void BotHandleLoggedMessage(const char *msg)
{
   if (!msg || !g_is_ctf_map)
      return;
   // Detect flag capture from server log lines (at_logged).
   // Examples:
   //   "BotName<0><4294967295><Black Mesa>" triggered "CapturedFlag"
   //   "Player<1><STEAM_ID><Opposing Force>" triggered "CapturedFlag"
   // Ignore World-triggered lines.
   if (!strstr(msg, "CapturedFlag") && !strstr(msg, "captured the flag") && !strstr(msg, "Captured the flag"))
      return;
   if (strstr(msg, "World triggered") != NULL)
      return;

   // Attribute to a bot by matching quoted name prefix: "BotName<
   for (int i = 0; i < 32; i++)
   {
      bot_t &pBot = bots[i];
      if (!pBot.is_used || !pBot.pEdict)
         continue;
      if (pBot.name[0] == 0)
         continue;

      char needle[80];
      safevoid_snprintf(needle, sizeof(needle), "\"%s<", pBot.name);
      if (strstr(msg, needle) != NULL)
      {
         BotOnBotCaptureFlag(pBot);
         return;
      }

      // Fallback: some formats/logging differences, try unquoted name token
      if (strstr(msg, pBot.name) != NULL && strstr(msg, "triggered") != NULL)
      {
         BotOnBotCaptureFlag(pBot);
         return;
      }
   }
}

static void BotCTFFlagRunnerBroadcastText(void)
{
   // 2-color style (text + effect color), cycling text color like proxysnort example
   float t = gpGlobals->time;
   int phase = ((int)(t / 2.0f)) % 4;
   int r1 = 255, g1 = 200, b1 = 80;
   switch (phase)
   {
      case 0: r1 = 255; g1 = 200; b1 = 80;  break;
      case 1: r1 = 80;  g1 = 255; b1 = 140; break;
      case 2: r1 = 80;  g1 = 220; b1 = 255; break;
      default: r1 = 255; g1 = 120; b1 = 220; break;
   }

   const char *msg = "Flag Runner demo: bots run flags\nFlag Support was done by SPiNX\nhttps://github.com/djearthquake";

   MESSAGE_BEGIN(MSG_BROADCAST, SVC_TEMPENTITY);
   WRITE_BYTE(TE_TEXTMESSAGE);
   WRITE_BYTE(4);                              // channel
   WRITE_SHORT(FixedSigned16Local(-1.0f, 1<<13));  // x centered
   WRITE_SHORT(FixedSigned16Local(0.20f, 1<<13));  // y
   WRITE_BYTE(2);                              // effect: write out (2-color feel: text+effect)
   WRITE_BYTE(r1); WRITE_BYTE(g1); WRITE_BYTE(b1); WRITE_BYTE(255); // text color
   WRITE_BYTE(255); WRITE_BYTE(255); WRITE_BYTE(255); WRITE_BYTE(200); // effect color
   WRITE_SHORT(FixedUnsigned16Local(0.5f, 1<<8)); // fadein
   WRITE_SHORT(FixedUnsigned16Local(0.5f, 1<<8)); // fadeout
   WRITE_SHORT(FixedUnsigned16Local(8.0f, 1<<8)); // hold
   WRITE_SHORT(FixedUnsigned16Local(0.4f, 1<<8)); // scan/fxtime
   WRITE_STRING(msg);
   MESSAGE_END();

   UTIL_ConsolePrintf("%s\n", msg);
}

static void BotCTFFlagRunnerMaybeAnnounce(void)
{
   // Announce once when demo mode is active on a CTF map.
   qboolean active = (g_is_ctf_map && bot_ctf_flagrunner_mode == 2);
   if (!active)
   {
      if (g_flagrunner_announced)
         g_flagrunner_announced = FALSE;
      return;
   }
   if (g_flagrunner_announced)
      return;
   g_flagrunner_announced = TRUE;
   BotCTFFlagRunnerBroadcastText();
}

static void (*old_PM_PlaySound)(int channel, const char *sample, float volume, float attenuation, int fFlags, int pitch) = NULL;
static struct playermove_s *old_ppmove = NULL;

cvar_t jk_botti_version = { "jk_botti_version", "", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};


static int CheckSubMod(void)
{
   int submod = 0;

   // Check game directory first for mods that share description strings
   char game_dir[256];
   GetGameDir(game_dir);

   if(stricmp(game_dir, "arena") == 0)
      submod = SUBMOD_ARENA;
   else
   {

   // Check if Severians, XDM or Bubblemod
   const char * desc = MDLL_GetGameDescription();

   if(!strnicmp(desc, "Opposing", 8) || !strnicmp(desc, "OpFor", 5))
      submod = SUBMOD_OP4;
   else if(!strnicmp(desc, "Sev", 3))
      submod = SUBMOD_SEVS;
   else if(!strnicmp(desc, "XDM", 3))
      submod = SUBMOD_XDM;
   else if(CVAR_GET_POINTER("bm_ver") != NULL)
      submod = SUBMOD_BUBBLEMOD;
   else if(!strnicmp(desc, "HL Teamplay", 11))
   {
      // this is a bit of hack, sevs uses "HL Teamplay" string for teamplay so we need alternative way of detecting
      // Ofcourse all other submods with same problem will be detected as sevs now too, oh well.. got to live with it :S
      if(CVAR_GET_POINTER("mp_giveweapons") != NULL && CVAR_GET_POINTER("mp_giveammo") != NULL)
         submod = SUBMOD_SEVS;
      else
         submod = SUBMOD_HLDM;
   }
   else
      submod = SUBMOD_HLDM;

   } // end game_dir else

   switch(submod)
   {
   case SUBMOD_ARENA:
      UTIL_ConsolePrintf("Half-Life Arena MOD detected.");
      break;
   case SUBMOD_OP4:
      UTIL_ConsolePrintf("Opposing Force DM detected.");
      break;
   case SUBMOD_SEVS:
      UTIL_ConsolePrintf("Severians MOD detected.");
      break;
   case SUBMOD_XDM:
      UTIL_ConsolePrintf("Xtreme Deathmatch MOD detected.");
      break;
   case SUBMOD_BUBBLEMOD:
      UTIL_ConsolePrintf("BubbleMod MOD detected.");
      break;
   default:
      submod = SUBMOD_HLDM;
   case SUBMOD_HLDM:
      UTIL_ConsolePrintf("Standard HL1DM assumed.");
      break;
   }

   return(submod);
}


static FORCE_STACK_ALIGN void GameDLLInit( void )
{
   //before anything else detect submod
   submod_id = CheckSubMod();
   submod_weaponflag = SubmodToSubmodWeaponFlag(submod_id);

   memset(players, 0, sizeof(players));

   // initialize the bots array of structures...
   memset(bots, 0, sizeof(bots));

   //skill init
   ResetSkillsToDefault();

   //weapon init
   InitWeaponSelect(submod_id);

   BotNameInit();
   BotLogoInit();

   LoadBotChat();
   LoadBotModels();

   CVAR_REGISTER(&bot_ctf_flagrunner_mode_cvar);
   CVAR_REGISTER(&bot_ctf_flagrunner_learn_captures_cvar);
   CVAR_REGISTER(&bot_ctf_flagrunner_announce_cvar);
   CVAR_REGISTER(&bot_ctf_max_flag_attackers_cvar);
   CVAR_REGISTER(&bot_ctf_navigation_cvar);
   CVAR_REGISTER(&bot_ctf_tripmine_cvar);
   CVAR_REGISTER(&bot_wp_cell_cvar);
   CVAR_REGISTER(&bot_auto_gen_cvar);
   CVAR_REGISTER(&jk_botti_ctf_team_mode_cvar);
cvar_t jk_botti_follow_mode_cvar = { "jk_botti_follow_mode", "1", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
cvar_t jk_botti_waypoint_clear_cvar = { "jk_botti_waypoint_clear", "0", FCVAR_EXTDLL|FCVAR_SERVER, 0, NULL};
CVAR_REGISTER(&jk_botti_follow_mode_cvar);
CVAR_REGISTER(&jk_botti_waypoint_clear_cvar);
   CVAR_REGISTER(&jk_botti_min_bots_cvar);
   CVAR_REGISTER(&jk_botti_max_bots_cvar);
   CVAR_REGISTER(&jk_botti_bot_join_after_player_cvar);

   RETURN_META (MRES_IGNORED);
}


static float m_height = 0;
static float m_lip = 0;
static Vector m_origin;


static void SpawnInitWorld(void)
{
   // clear players array
   //  note: posdata clean up first to prevent mem-leaks.
   //  note2: WaypointInit (and maybe others) set different than zero init value for array object,
   //   memset players need to be before anything else (except posdata free)
   for(int i = 0; i < 32; i++)
      free_posdata_list(i);
   memset(players, 0, sizeof(players));

   // do level initialization stuff here...
   WaypointInit();
   WaypointLoad(NULL);

   // Auto waypoint generation: only when enabled and the map has NO waypoint file.
   // (an existing .wpt is always preferred - it is hand tuned and usually better)
   // automatic waypoint generation is started from the first frame after the map
   // loaded (server.cfg is executed after the level init, so the cvar is not
   // available yet here)
   g_auto_gen_pending = TRUE;

   // init sound system
   *pSoundEnt = CSoundEnt();
   pSoundEnt->Spawn();

   PRECACHE_SOUND("weapons/xbow_hit1.wav");      // waypoint add
   PRECACHE_SOUND("weapons/mine_activate.wav");  // waypoint delete
   PRECACHE_SOUND("common/wpn_hudoff.wav");      // path add/delete start
   PRECACHE_SOUND("common/wpn_hudon.wav");       // path add/delete done
   PRECACHE_SOUND("common/wpn_moveselect.wav");  // path add/delete cancel
   PRECACHE_SOUND("common/wpn_denyselect.wav");  // path add/delete error
   PRECACHE_SOUND("player/sprayer.wav");         // logo spray sound

   m_spriteTexture = PRECACHE_MODEL( "sprites/lgtning.spr");
   PRECACHE_MODEL( "models/w_chainammo.mdl");

   g_in_intermission = FALSE;

   is_team_play = FALSE;
   checked_teamplay = FALSE;
   g_is_ctf_map = FALSE;
   BotCTFResetFlagTeams();
   g_bot_ctf_map_learned = FALSE;
   g_bot_ctf_map_bot_captures = 0;
   g_flagrunner_announced = FALSE;
   g_ctf_learn_mapname[0] = 0;

   // load persisted Stage 3 learn state for this map (if any)
   {
      char mapname[64] = {0};
      safevoid_snprintf(mapname, sizeof(mapname), "%s", STRING(gpGlobals->mapname));
      safe_strcopy(g_ctf_learn_mapname, sizeof(g_ctf_learn_mapname), mapname);

      // Treat op4ctf_* maps as CTF even if flag/base entities aren't detected yet
      // (e.g. unusual/custom maps like op4ctf_generic).
      if (!strnicmp(mapname, "op4ctf_", 7))
         g_is_ctf_map = TRUE;
      char path[256];
      UTIL_BuildFileName_N(path, sizeof(path), "ctf_learn.ini", NULL);
      FILE *fp = fopen(path, "r");
      if (fp)
      {
         char line[256];
         while (fgets(line, sizeof(line), fp))
         {
            char m[64]; int c = 0;
            if (sscanf(line, "%63s %d", m, &c) == 2)
            {
               if (!stricmp(m, mapname))
               {
                  g_bot_ctf_map_bot_captures = c;
                  break;
               }
            }
         }
         fclose(fp);
      }
      if (bot_ctf_flagrunner_learn_captures > 0 &&
          g_bot_ctf_map_bot_captures >= bot_ctf_flagrunner_learn_captures)
         g_bot_ctf_map_learned = TRUE;
   }

   *g_team_list = 0;
   memset(g_team_names, 0, sizeof(g_team_names));
   memset(g_team_scores, 0, sizeof(g_team_scores));
   g_num_teams = 0;
   g_team_limit = FALSE;

   frame_count = 0;

   bot_cfg_pause_time = 0.0;
   waypoint_time = -1.0;
   spawn_time_reset = FALSE;

   for(int i = 0; i < 32; i++)
      bots[i].is_used = FALSE;

   num_bots = 0;
   need_to_open_cfg = TRUE;
   FreeCfgBotRecord();//reset on mapchange

   // Delay initial bot spawns to avoid phantom/early-join issues on map start/change.
   bot_check_time = gpGlobals->time + 15.0;
}


static FORCE_STACK_ALIGN int Spawn( edict_t *pent )
{
   if (gpGlobals->deathmatch)
   {
      if (FIsClassname(pent, "worldspawn"))
      {
         SpawnInitWorld();
      }
      else if(FIsClassname(pent, "func_plat") || FIsClassname(pent, "func_door"))
      {
         m_origin = pent->v.origin;
      }
   }

   RETURN_META_VALUE (MRES_IGNORED, 0);
}


static void SpawnPostHandlePlat(edict_t *pent)
{
   if(m_height == 0)
      m_height = pent->v.size.z + 8;

   Vector v_position1 = m_origin;
   Vector v_position2 = m_origin;
   v_position2.z -= m_height;

   Vector start, end;
   if(!FStringNull(pent->v.targetname))
   {
      start = v_position1;
      end = v_position2;
   }
   else
   {
      start = v_position2;
      end = v_position1;
   }

   WaypointAddLift(pent, start, end);
}


static void SpawnPostHandleDoor(edict_t *pent)
{
   const int SF_DOOR_START_OPEN = 1;

   Vector v_position1 = m_origin;
   // Subtract 2 from size because the engine expands bboxes by 1 in all directions making the size too big
   float travel = fabs( (double)pent->v.movedir.x * (pent->v.size.x-2) )
                + fabs( (double)pent->v.movedir.y * (pent->v.size.y-2) )
                + fabs( (double)pent->v.movedir.z * (pent->v.size.z-2) ) - m_lip;
   Vector v_position2 = m_origin + (pent->v.movedir * travel);

   if ( FBitSet (pent->v.spawnflags, SF_DOOR_START_OPEN) )
   {
      Vector swap = v_position1;
      v_position1 = v_position2;
      v_position2 = swap;
   }

   Vector start = v_position1;
   Vector end = v_position2;

   WaypointAddLift(pent, start, end);
}


static FORCE_STACK_ALIGN int Spawn_Post( edict_t *pent )
{
   if(!gpGlobals->deathmatch)
      RETURN_META_VALUE (MRES_IGNORED, 0);

   if (FIsClassname(pent, "worldspawn"))
   {
      // check for team play... gamedll check it in 'worldspawn' spawn and doesn't recheck
      BotCheckTeamplay();
   }
   else if(FIsClassname(pent, "func_plat"))
   {
      SpawnPostHandlePlat(pent);
   }
   else if(FIsClassname(pent, "func_door"))
   {
      SpawnPostHandleDoor(pent);
   }
   else
      CollectMapSpawnItems(pent);

   // CTF awareness by flag/base entities and models (not info_ctfdetect).
   if (!g_is_ctf_map && pent && !pent->free)
   {
      if (FIsClassname(pent, "item_ctfflag") || FIsClassname(pent, "item_ctfbase"))
         g_is_ctf_map = TRUE;
   }

   m_height = 0;
   m_lip = 0;

   RETURN_META_VALUE (MRES_IGNORED, 0);
}


static FORCE_STACK_ALIGN void DispatchKeyValue_Post( edict_t *pentKeyvalue, KeyValueData *pkvd )
{
   if(!gpGlobals->deathmatch)
      RETURN_META (MRES_IGNORED);

   if(pkvd && pkvd->szKeyName && pkvd->szValue)
   {
      if(FIsClassname(pentKeyvalue, "func_breakable") && !(pentKeyvalue->v.spawnflags & SF_BREAK_TRIGGER_ONLY))
          UTIL_UpdateFuncBreakable(pentKeyvalue, pkvd->szKeyName, pkvd->szValue);

      else if(FIsClassname(pentKeyvalue, "func_pushable") && pentKeyvalue->v.spawnflags & SF_PUSH_BREAKABLE && !(pentKeyvalue->v.spawnflags & SF_BREAK_TRIGGER_ONLY))
         UTIL_UpdateFuncBreakable(pentKeyvalue, pkvd->szKeyName, pkvd->szValue);

      else if(FIsClassname(pentKeyvalue, "func_plat"))
      {
         // save height?
         if(FStrEq(pkvd->szKeyName, "height"))
            m_height = atof(pkvd->szValue);
      }
      else if(FIsClassname(pentKeyvalue, "func_door"))
      {
         // save lip?
         if (FStrEq(pkvd->szKeyName, "lip"))
            m_lip = atof(pkvd->szValue);
      }
   }

   RETURN_META (MRES_HANDLED);
}


FORCE_STACK_ALIGN BOOL jkbotti_ClientConnect( edict_t *pEntity, const char *pszName, const char *pszAddress, char szRejectReason[ 128 ] )
{
   if (!gpGlobals->deathmatch)
      RETURN_META_VALUE (MRES_IGNORED, 0);

   // check if this client is the listen server client
   if (strcmp(pszAddress, "loopback") == 0)
   {
      // save the edict of the listen server client...
      listenserver_edict = pEntity;
   }
   else if(strcmp(pszAddress, "::::local:jk_botti") == 0)
   {
      // don't try to add bots for 1 second, give client time to get added
      bot_check_time = gpGlobals->time + 1.0;
   }
   else if(strcmp(pszAddress, "::::local:other_bot") == 0)
   {
      // don't try to add bots for 1 second, give client time to get added
      bot_check_time = gpGlobals->time + 1.0;
   }

   RETURN_META_VALUE (MRES_IGNORED, 0);
}


FORCE_STACK_ALIGN void jkbotti_ClientPutInServer( edict_t *pEntity )
{
   if (!gpGlobals->deathmatch)
      RETURN_META (MRES_IGNORED);

   int idx = ENTINDEX(pEntity) - 1;

   if (idx < gpGlobals->maxClients && idx >= 0)
      players[idx].pEdict = pEntity;  // store this clients edict in the player array
   else
   {
      UTIL_ConsolePrintf("Error! ClientPutInServer pEntity invalid!");
      RETURN_META (MRES_IGNORED);
   }

   RETURN_META (MRES_IGNORED);
}


static FORCE_STACK_ALIGN void CmdStart( const edict_t *player, const struct usercmd_s *cmd, unsigned int random_seed )
{
   // check if is our bot
   int bot_index = UTIL_GetBotIndex(player);

   if(bot_index != -1)
   {
      if(bots[bot_index].name[0] == 0)  // name filled in yet?
         safe_strcopy(bots[bot_index].name, sizeof(bots[bot_index].name), STRING(bots[bot_index].pEdict->v.netname));

      if(bots[bot_index].userid <= 0)  // user id filled in yet?
         bots[bot_index].userid = GETPLAYERUSERID(bots[bot_index].pEdict);

      JKASSERT(bots[bot_index].name[0] == 0);
      JKASSERT(bots[bot_index].userid <= 0);

      RETURN_META (MRES_IGNORED);
   }

   // This is to detect other third party bots

   // check if connected
   for(int i = 0; i < gpGlobals->maxClients; i++)
   {
      if(player == players[i].pEdict)
         RETURN_META (MRES_IGNORED);
   }

   char szRejectReason[ 128 ];

   memset(szRejectReason, 0, sizeof(szRejectReason));

   jkbotti_ClientConnect((edict_t*)player, STRING(player->v.netname), "::::local:other_bot", szRejectReason);
   jkbotti_ClientPutInServer( (edict_t*)player );

   RETURN_META (MRES_IGNORED);
}


static FORCE_STACK_ALIGN void ClientDisconnect( edict_t *pEntity )
{
   if (gpGlobals->deathmatch)
   {
      int i;
      int idx = ENTINDEX(pEntity) - 1;

      if (idx < gpGlobals->maxClients && idx >= 0)
         players[idx].pEdict = NULL;

      for (i=0; i < 32; i++)
      {
         if (bots[i].pEdict == pEntity)
         {
            // someone kicked this bot off of the server...

            bots[i].is_used = FALSE;  // this slot is now free to use
            bots[i].f_kick_time = gpGlobals->time;  // save the kicked time
            bots[i].userid = 0;

            break;
         }
      }
   }

   RETURN_META (MRES_IGNORED);
}


static FORCE_STACK_ALIGN void ServerDeactivate(void)
{
   if(!gpGlobals->deathmatch)
      RETURN_META (MRES_IGNORED);

   // automatic saving in autowaypoint mode, only if there are changes!
   if(g_auto_waypoint && g_waypoint_updated)
      WaypointSave();
   if(wp_matrix_save_on_mapend)
   {
      WaypointSaveFloydsMatrix();
      wp_matrix_save_on_mapend = FALSE;
   }

   UTIL_FreeFuncBreakables();

   // Start the next map with a freshly shuffled name bag and a new seed.
   BotNameBagReset();

   RETURN_META (MRES_HANDLED);
}


static FORCE_STACK_ALIGN void PlayerPostThink_Post( edict_t *pEdict )
{
   if (!gpGlobals->deathmatch)
      RETURN_META(MRES_IGNORED);

   //check if player is facing wall
   CheckPlayerChatProtection(pEdict);

   //Gather player positions for ping prediction
   GatherPlayerData(pEdict);

   //Store check IsAlive
   SaveAliveStatus(pEdict);

   RETURN_META (MRES_HANDLED);
}


FORCE_STACK_ALIGN void new_PM_PlaySound(int channel, const char *sample, float volume, float attenuation, int fFlags, int pitch)
{
   if (gpGlobals->deathmatch)
   {
      edict_t * pPlayer;
      int idx;

      idx = ENGINE_CURRENT_PLAYER();

      if(idx >= 0 && idx < gpGlobals->maxClients)
      {
         pPlayer = INDEXENT(idx+1);

         if(!FNullEnt(pPlayer))
         {
            int ivolume = (int)(1000*volume + 0.5f);
            SaveSound(pPlayer, pPlayer->v.origin, ivolume, channel, 5.0f);
         }
      }
   }

   (*old_PM_PlaySound)(channel, sample, volume, attenuation, fFlags, pitch);
}

static FORCE_STACK_ALIGN void PM_Move(struct playermove_s *ppmove, qboolean server)
{
   if (!gpGlobals->deathmatch)
      RETURN_META(MRES_IGNORED);

   //
   if(ppmove)
   {
      //hook footstep sound function
      if(ppmove->PM_PlaySound != &new_PM_PlaySound)
      {
         old_PM_PlaySound = ppmove->PM_PlaySound;
         ppmove->PM_PlaySound = &new_PM_PlaySound;
         old_ppmove = ppmove;
      }
   }

   RETURN_META (MRES_HANDLED);
}

static void BotCTFHandleJoin(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;
   if (!pEdict || pEdict->free)
      return;

   // OP4 CTF maps and other OP4 team-based modes (e.g. CP maps like op4cp_park)
   // require team/class selection. Allow join handling for OP4 generally.
   if (!g_is_ctf_map && submod_id != SUBMOD_OP4)
      return;

   // Only attempt periodically to avoid spamming commands every frame.
   if (pBot.ctf_join_retry_time > 0.0f && pBot.ctf_join_retry_time > gpGlobals->time)
      return;

   // Determine current team (OP4).
   int cur_team = (int)pEdict->v.team;
   char teamstr[32] = {0};
   UTIL_GetTeam(pEdict, teamstr, sizeof(teamstr));
   qboolean on_team = (cur_team == 1 || cur_team == 2 ||
                       !stricmp(teamstr, "black mesa") || !stricmp(teamstr, "opposing force"));

   // STEP 1: pick the team (mod opens the character menu afterwards)
   if (!pBot.ctf_team_sent)
   {
      // If already on a valid team, don't force a rejoin (avoids spawn/model churn),
      // but still ensure class/model selection is completed.
      if (on_team)
      {
         if (cur_team == 1 || cur_team == 2)
            pBot.ctf_desired_team = cur_team;
         pBot.ctf_team_sent = TRUE;
         if (pBot.ctf_desired_class < 1 || pBot.ctf_desired_class > 7)
            pBot.ctf_desired_class = RANDOM_LONG2(1, 7);
         pBot.ctf_join_retry_time = 0.0f;
         // fall through to class/model handling
      }
      else
      {
         // Balance teams at join time when in CTF/team-balance mode.
         if (jk_botti_ctf_team_mode == 1)
         {
            int t1 = 0, t2 = 0;
            for (int i = 0; i < gpGlobals->maxClients; i++)
            {
               edict_t *cl = INDEXENT(i + 1);
               if (FNullEnt(cl) || cl->free || !(cl->v.flags & FL_CLIENT))
                  continue;

               int ct = (int)cl->v.team;
               if (ct != 1 && ct != 2)
               {
                  char tname[32] = {0};
                  UTIL_GetTeam(cl, tname, sizeof(tname));
                  if (!stricmp(tname, "black mesa")) ct = 1;
                  else if (!stricmp(tname, "opposing force")) ct = 2;
               }
               if (ct == 1) t1++;
               else if (ct == 2) t2++;
            }

            if (t1 < t2) pBot.ctf_desired_team = 1;
            else if (t2 < t1) pBot.ctf_desired_team = 2;
            else pBot.ctf_desired_team = (RANDOM_LONG2(1,100) <= 50) ? 1 : 2;
         }
         else if (pBot.ctf_desired_team < 1 || pBot.ctf_desired_team > 2)
         {
            pBot.ctf_desired_team = (RANDOM_LONG2(1,100) <= 50) ? 1 : 2;
         }

         char tbuf[8];
         safevoid_snprintf(tbuf, sizeof(tbuf), "%d", pBot.ctf_desired_team);
         FakeClientCommand(pEdict, "jointeam", tbuf, NULL);
         if (debug_minmax)
            UTIL_ConsolePrintf("jk_botti: OP4 team menu, sending jointeam %s to bot \"%s\"", tbuf, pBot.name);
         pBot.ctf_team_sent = TRUE;
         pBot.ctf_class_sent = FALSE;
         pBot.ctf_class_retries = 0;
         pBot.ctf_join_retry_time = gpGlobals->time + 0.8f;
         return;
      }
   }

   // STEP 2: pick the character (mod shows the char menu after jointeam).
   // Do not require v.team/team string to be detectable yet; menu flow timing varies.
   if (pBot.ctf_team_sent && !pBot.ctf_class_sent)
   {
      // If team is known, keep desired team in sync; otherwise keep chosen desired team.
      if (cur_team == 1 || cur_team == 2)
         pBot.ctf_desired_team = cur_team;

      if (pBot.ctf_desired_class < 1 || pBot.ctf_desired_class > 7)
         pBot.ctf_desired_class = RANDOM_LONG2(1, 7);
      char cbuf[8];
      safevoid_snprintf(cbuf, sizeof(cbuf), "%d", pBot.ctf_desired_class);
      FakeClientCommand(pEdict, "menuselect", cbuf, NULL);
      if (debug_minmax)
         UTIL_ConsolePrintf("jk_botti: OP4 class menu, sending menuselect %s to bot \"%s\"", cbuf, pBot.name);
      pBot.ctf_class_sent = TRUE;
      pBot.ctf_class_retries = 0;
      pBot.ctf_join_retry_time = gpGlobals->time + 0.8f;
      return;
   }

   // STEP 3: one fallback attempt if model/class didn't apply (keeps spam low).
   if (pBot.ctf_class_sent && pBot.ctf_class_retries < 1)
   {
      const char *mdl = STRING(pEdict->v.model);
      if (mdl && (!strstr(mdl, "ctf_") && !strstr(mdl, "mil_") && !strstr(mdl, "civ_") &&
                  !strstr(mdl, "barney") && !strstr(mdl, "gina") && !strstr(mdl, "scientist") &&
                  !strstr(mdl, "gordon") && !strstr(mdl, "grunt") && !strstr(mdl, "beret") &&
                  !strstr(mdl, "recruit") && !strstr(mdl, "shephard") && !strstr(mdl, "tower") &&
                  !strstr(mdl, "otis") && !strstr(mdl, "cl_suit") && !strstr(mdl, "drill")))
      {
         pBot.ctf_class_retries++;
         char cbuf[8];
         safevoid_snprintf(cbuf, sizeof(cbuf), "%d", pBot.ctf_desired_class);
         FakeClientCommand(pEdict, "selectchar", cbuf, NULL);
         pBot.ctf_join_retry_time = gpGlobals->time + 1.0f;
         return;
      }
   }

   // STEP 4: maintain 2-team balance (CTF breaks if lopsided). If this bot is on the
   // larger team and imbalance >= 2, move it to the smaller team.
   // Only auto-rebalance on CTF maps.
   if (on_team && g_is_ctf_map && jk_botti_ctf_team_mode == 1)
   {
      int my_team = cur_team;
      if (my_team != 1 && my_team != 2)
      {
         if (!stricmp(teamstr, "black mesa")) my_team = 1;
         else if (!stricmp(teamstr, "opposing force")) my_team = 2;
      }

      if (my_team == 1 || my_team == 2)
      {
         int t1 = 0, t2 = 0;
         for (int i = 0; i < gpGlobals->maxClients; i++)
         {
            edict_t *cl = INDEXENT(i + 1);
            if (FNullEnt(cl) || cl->free || !(cl->v.flags & FL_CLIENT))
               continue;

            int ct = (int)cl->v.team;
            if (ct != 1 && ct != 2)
            {
               char tname[32] = {0};
               UTIL_GetTeam(cl, tname, sizeof(tname));
               if (!stricmp(tname, "black mesa")) ct = 1;
               else if (!stricmp(tname, "opposing force")) ct = 2;
            }
            if (ct == 1) t1++;
            else if (ct == 2) t2++;
         }

         int larger = 0, smaller = 0, lt = 0, st = 0;
         if (t1 >= t2) { larger = t1; smaller = t2; lt = 1; st = 2; }
         else          { larger = t2; smaller = t1; lt = 2; st = 1; }

         static float g_ctf_last_rebalance = 0.0f;
         // Rebalance slowly: only one bot switch at a time with cooldown to avoid thrashing.
         if (larger - smaller >= 2 && my_team == lt &&
             gpGlobals->time - g_ctf_last_rebalance > 8.0f)
         {
            g_ctf_last_rebalance = gpGlobals->time;
            pBot.ctf_desired_team = st;
            pBot.ctf_team_sent = FALSE;
            pBot.ctf_class_sent = FALSE;
            pBot.ctf_class_retries = 0;
            pBot.ctf_join_retry_time = gpGlobals->time + (1.0f + (RANDOM_LONG2(0, 20) * 0.1f));
            return;
         }
      }

      pBot.ctf_join_retry_time = gpGlobals->time + 3.0f;
      return;
   }

   // If not on a team yet, wait and re-check. Allow a single full retry if join
   // appears to have failed/timed out, but avoid continuous spam.
   {
      static float s_last_join_restart[32];
      int bi = -1;
      for (int i = 0; i < 32; i++) { if (bots[i].pEdict == pEdict) { bi = i; break; } }

      if (!on_team)
      {
         if (bi >= 0)
         {
            if (s_last_join_restart[bi] <= 0.0f)
               s_last_join_restart[bi] = gpGlobals->time;
            // if still not on team after a while, retry join flow once
            if (gpGlobals->time - s_last_join_restart[bi] > 8.0f)
            {
               s_last_join_restart[bi] = gpGlobals->time;
               pBot.ctf_team_sent = FALSE;
               pBot.ctf_class_sent = FALSE;
               pBot.ctf_class_retries = 0;
               pBot.ctf_join_retry_time = gpGlobals->time + 1.0f;
               return;
            }
         }
         pBot.ctf_join_retry_time = gpGlobals->time + 2.0f;
         return;
      }
      else if (bi >= 0)
      {
         s_last_join_restart[bi] = 0.0f;
      }
   }

   // On team and class/model appears set; check again occasionally (for rebalance/edge cases).
   pBot.ctf_join_retry_time = gpGlobals->time + 2.0f;
}

static void StartFrameUpdateBots(void)
{
   static float last_frame_time = 0.0;
   static qboolean first_frame = TRUE;

   float frame_delta = 0.0;

   if (first_frame)
   {
      first_frame = FALSE;
      last_frame_time = gpGlobals->time;
   }

   frame_delta = gpGlobals->time - last_frame_time;

   // Prevent it going negative (in case gpGlobals->time is non-monotonic).
   frame_delta = fmaxf(frame_delta, 0.0f);

   // Never let it run at < 4fps. Prevents stalls if frame_delta gets large.
   // This could also be done by limiting the inner BotThink() loop and letting
   // the time accumulate, but this is realistically rare, so choose the simpler
   // option.
   frame_delta = fminf(frame_delta, 0.25f);

   last_frame_time = gpGlobals->time;

   int count = 0;


#define BOT_DEBUG_TICK 0

#if BOT_DEBUG_TICK
   if(gpGlobals->maxClients > 0) {
      UTIL_ConsolePrintf("----StartFrameUpdateBots----\\n");
      UTIL_ConsolePrintf("  frame_delta     = %f\\n", frame_delta);
      UTIL_ConsolePrintf("  gpGlobals->time = %f\\n", gpGlobals->time);
   }
#endif

   for (int bot_index = 0; bot_index < gpGlobals->maxClients; bot_index++)
   {
      bot_t& bot = bots[bot_index];

      if (bot.is_used)
      {
         // Handle OP4 team/class join menus (CTF and other OP4 team modes)
         if (g_is_ctf_map || submod_id == SUBMOD_OP4)
            BotCTFHandleJoin(bot);

         qboolean did_tick = FALSE;

         bot.f_frame_accumulator += frame_delta;

         while (bot.f_frame_accumulator >= bot_think_spf)
         {
#if BOT_DEBUG_TICK
            //if (bot_index == 0)
            {
               UTIL_ConsolePrintf("  tick bot %d, accumulator = %f, msecval = %f\\n", bot_index, bot.f_frame_accumulator, bot.msecval);
            }
#endif
            BotThink(bot);
            bot.f_frame_accumulator -= bot_think_spf;
            did_tick = TRUE;
         }

         if (did_tick)
         {
            // randomness prevents all bots to run on same frame -> less laggy server
            bot.f_frame_accumulator -= bot_think_spf * RANDOM_FLOAT2(-0.05f, 0.05f);
         }

         count++;
      }
   }

   if (count > num_bots)
      num_bots = count;
}


static void StartFrameProcessAutowaypointing(void)
{
   int waypoint_player_count = 0;
   int waypoint_player_index = 1;

   WaypointAddSpawnObjects();

   // 10 times / sec, note: this is extremely slow, do checking only for max 4 players on one frame
   waypoint_time = gpGlobals->time + (1.0/10.0);

   while(waypoint_player_index <= gpGlobals->maxClients)
   {
      edict_t *pPlayer = INDEXENT(waypoint_player_index++);

      if (pPlayer && !pPlayer->free && !FBitSet(pPlayer->v.flags, FL_PROXY))
      {
         // Is player alive?
         if(!IsAlive(pPlayer))
            continue;

         if (FBitSet(pPlayer->v.flags, FL_CLIENT) && !FBitSet(pPlayer->v.flags, FL_PROXY))
         {
            // Include bots (fake clients) here: they must be able to trigger
            // autowaypointing, otherwise maps that only bots play never get waypoints.
            WaypointThink(pPlayer);

            if(++waypoint_player_count >= 4)
               break;
         }
      }
   }
}


static void StartFrameOpenConfigFile(void)
{
   char filename[256];
   char mapname[64];

   need_to_open_cfg = FALSE;  // only do this once!!!

   // Clear custom team model mapping before re-reading config
   UTIL_ClearTeamModelMapping();

   // check if jk_botti_mapname.cfg file exists...
   if(stricmp(STRING(gpGlobals->mapname), "logo") == 0)
      safe_strcopy(mapname, sizeof(mapname), "_jk_botti_logo.cfg");
   else
      safevoid_snprintf(mapname, sizeof(mapname), "jk_botti_%s.cfg", STRING(gpGlobals->mapname));

   UTIL_BuildFileName_N(filename, sizeof(filename), "addons/jk_botti", mapname);

   if ((bot_cfg_fp = fopen(filename, "r")) != NULL)
   {
      UTIL_ConsolePrintf("Executing %s\n", filename);
      bot_cfg_linenumber = 0;
   }
   else
   {
      UTIL_BuildFileName_N(filename, sizeof(filename), "addons/jk_botti/jk_botti.cfg", NULL);

      if ((bot_cfg_fp = fopen(filename, "r")) != NULL)
      {
         UTIL_ConsolePrintf("Executing %s\n", filename);
         bot_cfg_linenumber = 0;
      }
      else
      {
         UTIL_ConsolePrintf("jk_botti.cfg file not found\n" );
      }
   }

   bot_cfg_pause_time = gpGlobals->time + 0.1;
   // Keep a startup grace period after config is opened.
   bot_check_time = gpGlobals->time + 12.0;
}


static void StartFrameManageBotCount(void)
{
   int client_count = UTIL_GetClientCount();
   int bot_count = UTIL_GetBotCount();

   if(debug_minmax)
   {
      UTIL_ConsolePrintf("client count: %d, bot count: %d, max_bots: %d, min_bots: %d\n",
         client_count, bot_count, max_bots, min_bots);

      UTIL_ConsolePrintf("client_count < max_bots: %s", client_count < max_bots ? "TRUE":"FALSE");
      UTIL_ConsolePrintf("client_count > max_bots: %s", client_count > max_bots ? "TRUE":"FALSE");
      UTIL_ConsolePrintf("bot_count < min_bots: %s", bot_count < min_bots ? "TRUE":"FALSE");
      UTIL_ConsolePrintf("bot_count > min_bots: %s", bot_count > min_bots ? "TRUE":"FALSE");

      UTIL_ConsolePrintf("Should add bot: %s", (client_count < gpGlobals->maxClients && (client_count < max_bots || bot_count < min_bots)) ? "TRUE":"FALSE");
      UTIL_ConsolePrintf("Should remove bot: %s", (client_count > max_bots && bot_count > min_bots) ? "TRUE":"FALSE");

      if(client_count > max_bots && bot_count > min_bots)
         UTIL_ConsolePrintf("Test UTIL_PickRandomBot(), return value: %d", UTIL_PickRandomBot());
   }

   qboolean b_join_after = bot_join_after_player || (CVAR_GET_FLOAT("bot_join_after_player") > 0.0f);
   if (b_join_after)
   {
      int human_count = client_count - bot_count;
      if (human_count == 0)
      {
         if (bot_count > 0)
         {
            int pick = UTIL_PickRandomBot();
            if (pick != -1)
               BotKick(bots[pick]);
         }
         bot_check_time = gpGlobals->time + 0.5;
         return;
      }
   }

   // need more clients
   if(client_count < gpGlobals->maxClients && (client_count < max_bots || bot_count < min_bots))
   {
      // Defer auto-adds while config is still being read (settings like bot_join_after_player/min/max may not be applied yet)
      if (bot_cfg_fp)
      {
         bot_check_time = gpGlobals->time + 0.5;
         return;
      }

      if (b_join_after)
      {
         int human_count = client_count - bot_count;
         if (human_count == 0)
         {
            bot_check_time = gpGlobals->time + 0.5;
            return;
         }
      }
      const cfg_bot_record_t * record = GetUnusedCfgBotRecord();

      if(record)
         BotCreate( record->skin, record->name, record->skill, record->top_color, record->bottom_color, record->index );
      else
         BotCreate( NULL, NULL, -1, -1, -1, -1 );

      // slow reinforcements (Sven-like pacing) to reduce churn/crashes
      bot_check_time = gpGlobals->time + 8.0;
   }
   // more than minimum count of bots and need to lower client count
   else if(client_count > max_bots && bot_count > min_bots)
   {
      int pick = UTIL_PickRandomBot();

      if(is_team_play && team_balancetype >= 1 && g_team_limit)
      {
         char balanceskin[MAX_TEAMNAME_LENGTH];

         // get largest team, count by all players
         if( GetSpecificTeam(balanceskin, sizeof(balanceskin), FALSE, TRUE, FALSE) ||
         // get largest team, count by bots only
             GetSpecificTeam(balanceskin, sizeof(balanceskin), FALSE, TRUE, TRUE) )
         {
            for(int i = 0; i < 32; i++)
            {
               char teamstr[MAX_TEAMNAME_LENGTH];

               if(bots[i].is_used)
               {
                  if(!stricmp(UTIL_GetTeam(bots[i].pEdict, teamstr, sizeof(teamstr)), balanceskin))
                  {
                     pick = i;

                     if(debug_minmax)
                        UTIL_ConsolePrintf("Teambalance override, kicking from team: %s", balanceskin);

                     break;
                  }
               }
            }
         }
      }

      if(pick != -1)
         BotKick(bots[pick]);

      bot_check_time = gpGlobals->time + 1.0;
   }
   else
      bot_check_time = gpGlobals->time + ((!!debug_minmax) ? 5.0 : 2.0);
}


static FORCE_STACK_ALIGN void StartFrame( void )
{
   double begin_time;
   int count;

   if (!gpGlobals->deathmatch)
      RETURN_META (MRES_IGNORED);

   begin_time = UTIL_GetSecs();

   // update trace logging cache once per frame
   BotTraceUpdateCache();

   // sound system
   if (pSoundEnt->m_nextthink <= gpGlobals->time)
      pSoundEnt->Think();

   // sync cvars (runtime changes via amx_cvar/rcon/console/config)
   {
      static int last_synced_min = -9999;
      static int last_synced_max = -9999;
      int v;
      v = (int)CVAR_GET_FLOAT("bot_ctf_flagrunner_mode");
      bot_ctf_flagrunner_mode = (v < 0) ? 0 : (v > 2 ? 2 : v);
      v = (int)CVAR_GET_FLOAT("bot_ctf_flagrunner_learn_captures");
      bot_ctf_flagrunner_learn_captures = (v < 1) ? 1 : v;
      v = (int)CVAR_GET_FLOAT("bot_ctf_flagrunner_announce");
      // 0 = off, >0 = show demo banner once
      bot_ctf_flagrunner_announce = (v <= 0) ? 0 : v;
      v = (int)CVAR_GET_FLOAT("bot_ctf_max_flag_attackers");
      bot_ctf_max_flag_attackers = (v < 1) ? 1 : (v > 16 ? 16 : v);
      v = (int)CVAR_GET_FLOAT("bot_ctf_navigation");
      bot_ctf_navigation = (v < 0) ? 0 : (v > 2 ? 2 : v);
      bot_ctf_tripmine = (CVAR_GET_FLOAT("bot_ctf_tripmine") > 0.0f) ? 1 : 0;
      bot_auto_gen_waypoints = (CVAR_GET_FLOAT("jk_botti_auto_gen_waypoints") > 0.0f) ? 1 : 0;
      bot_wp_cell = (float)CVAR_GET_FLOAT("jk_botti_wp_cell");
      if (bot_wp_cell < 64.0f) bot_wp_cell = 64.0f;
      if (bot_wp_cell > 400.0f) bot_wp_cell = 400.0f;
      WaypointSetCellSize(bot_wp_cell);
      if (bot_ctf_flagrunner_learn_captures > 0 &&
          g_bot_ctf_map_bot_captures >= bot_ctf_flagrunner_learn_captures)
         g_bot_ctf_map_learned = TRUE;

      v = (int)CVAR_GET_FLOAT("jk_botti_ctf_team_mode");
      jk_botti_ctf_team_mode = v;

      v = (int)CVAR_GET_FLOAT("min_bots");
      min_bots = ((v < 0) || (v > 31)) ? -1 : v;
      v = (int)CVAR_GET_FLOAT("max_bots");
      max_bots = ((v < 0) || (v > 31)) ? -1 : v;

      bot_join_after_player = CVAR_GET_FLOAT("bot_join_after_player") > 0.0f ? TRUE : FALSE;

      if (min_bots != last_synced_min) {
         UTIL_ConsolePrintf("jk_botti: min_bots cvar sync -> %d", min_bots);
         last_synced_min = min_bots;
      }
      if (max_bots != last_synced_max) {
         UTIL_ConsolePrintf("jk_botti: max_bots cvar sync -> %d", max_bots);
         last_synced_max = max_bots;
      }
   }

   BotCTFFlagRunnerMaybeAnnounce();

   // bot system
   if (bot_stop == 0)
      StartFrameUpdateBots();

   // Autowaypointing engine
   if (gpGlobals->time >= waypoint_time)
      StartFrameProcessAutowaypointing();

   // Grid based waypoint generator (runs a few cells per frame, never stalls the host)
   WaypointGenerateThink();

   // start automatic generation on the first frames after a map load (server.cfg
   // has been executed by then, so the cvar is known)
   if (g_auto_gen_pending && !WaypointGenerateActive())
   {
      static int auto_gen_frames = 0;
      if (auto_gen_frames < 30)   // give the map a moment to fully load
      {
         auto_gen_frames++;
      }
      else
      {
         g_auto_gen_pending = FALSE;
         auto_gen_frames = 0;
         if (CVAR_GET_FLOAT("jk_botti_auto_gen_waypoints") > 0.0f && !WaypointFileExists())
         {
            if (WaypointGenerateStart())
               UTIL_ConsolePrintf("jk_botti: no waypoint file for this map, generating one automatically\n");
         }
      }
   }

   if (need_to_open_cfg)  // have we open jk_botti.cfg file yet?
      StartFrameOpenConfigFile();

   if ((bot_cfg_fp) &&
       (bot_cfg_pause_time > 0.0f) && (bot_cfg_pause_time <= gpGlobals->time))
   {
      // process jk_botti.cfg file options...
      ProcessBotCfgFile();

      // Stagger initial joins after config; avoid spawning in a burst.
      if (bot_check_time < gpGlobals->time + 10.0)
         bot_check_time = gpGlobals->time + 10.0;
   }

   // check if time to see if a bot needs to be created...
   // If bot_join_after_player is active and no humans are present, enforce immediately
   // (prevents bots joining/spawning on first frames before bot_check_time expires).
   if (min_bots != -1 && max_bots != -1 && min_bots <= max_bots)
   {
      qboolean b_join_after = bot_join_after_player || (CVAR_GET_FLOAT("bot_join_after_player") > 0.0f);
      qboolean force_check = FALSE;
      if (b_join_after)
      {
         int client_count = UTIL_GetClientCount();
         int bot_count = UTIL_GetBotCount();
         int human_count = client_count - bot_count;
         if (human_count == 0)
            force_check = TRUE;
      }
      if (force_check || bot_check_time < gpGlobals->time)
         StartFrameManageBotCount();
   }

   // -- Run Floyds for creating waypoint path matrix
   //
   //    keep going for 10ms (hlds sleeps 10ms after every frame on win32, thus 10ms+10ms = 20ms -> 50fps
   if(WaypointSlowFloydsState() != -1)
   {
      count=0;
      while(begin_time + 0.010 >= UTIL_GetSecs())
      {
         count++;
         if(WaypointSlowFloyds() == -1)
            break;
      }
   }

   RETURN_META (MRES_HANDLED);
}


C_DLLEXPORT FORCE_STACK_ALIGN int GetEntityAPI2 (DLL_FUNCTIONS *pFunctionTable, int *interfaceVersion)
{
   memset(pFunctionTable, 0, sizeof (DLL_FUNCTIONS));

   pFunctionTable->pfnGameInit = GameDLLInit;
   pFunctionTable->pfnSpawn = Spawn;
   pFunctionTable->pfnClientConnect = jkbotti_ClientConnect;
   pFunctionTable->pfnClientPutInServer = jkbotti_ClientPutInServer;
   pFunctionTable->pfnClientDisconnect = ClientDisconnect;
   pFunctionTable->pfnClientCommand = ClientCommand;
   pFunctionTable->pfnStartFrame = StartFrame;
   pFunctionTable->pfnServerDeactivate = ServerDeactivate;
   pFunctionTable->pfnPM_Move = PM_Move;
   pFunctionTable->pfnCmdStart = CmdStart;

   return (TRUE);
}

C_DLLEXPORT FORCE_STACK_ALIGN int GetEntityAPI2_POST (DLL_FUNCTIONS *pFunctionTable, int *interfaceVersion)
{
   memset(pFunctionTable, 0, sizeof (DLL_FUNCTIONS));

   pFunctionTable->pfnSpawn = Spawn_Post;
   pFunctionTable->pfnPlayerPostThink = PlayerPostThink_Post;
   pFunctionTable->pfnKeyValue = DispatchKeyValue_Post;

   return (TRUE);
}

// engine.cpp:
C_DLLEXPORT int GetEngineFunctions_POST (enginefuncs_t *pengfuncsFromEngine, int *interfaceVersion);

gamedll_funcs_t *gpGamedllFuncs;
mutil_funcs_t *gpMetaUtilFuncs;
meta_globals_t *gpMetaGlobals;

META_FUNCTIONS gMetaFunctionTable =
{
   NULL, // pfnGetEntityAPI()
   NULL, // pfnGetEntityAPI_Post()
   GetEntityAPI2, // pfnGetEntityAPI2()
   GetEntityAPI2_POST, // pfnGetEntityAPI2_Post()
   NULL, // pfnGetNewDLLFunctions()
   NULL, // pfnGetNewDLLFunctions_Post()
   GetEngineFunctions, // pfnGetEngineFunctions()
   GetEngineFunctions_POST, // pfnGetEngineFunctions_Post()
};


static char plugver[128];
plugin_info_t Plugin_info = {
   META_INTERFACE_VERSION, // interface version
   "JK_Botti", // plugin name
   "", // plugin version
   __DATE__, // date of creation
   "Jussi Kivilinna", // plugin author
   "https://github.com/Bots-United/jk_botti", // plugin URL
   "JK_BOTTI", // plugin logtag
   PT_STARTUP, // when loadable
   PT_ANYTIME, // when unloadable
};


C_DLLEXPORT FORCE_STACK_ALIGN int Meta_Query (char *ifvers, plugin_info_t **pPlugInfo, mutil_funcs_t *pMetaUtilFuncs)
{
   // this function is the first function ever called by metamod in the plugin DLL. Its purpose
   // is for metamod to retrieve basic information about the plugin, such as its meta-interface
   // version, for ensuring compatibility with the current version of the running metamod.

   // keep track of the pointers to metamod function tables metamod gives us
   gpMetaUtilFuncs = pMetaUtilFuncs;
   *pPlugInfo = &Plugin_info;

#ifndef VARIANT_VERSION_SUFFIX
#define VARIANT_VERSION_SUFFIX ""
#endif
   safevoid_snprintf(plugver, sizeof(plugver), "%d.%02d%s" VARIANT_VERSION_SUFFIX,
                     VER_MAJOR, VER_MINOR, VER_NOTE);
   Plugin_info.version = plugver;

   // check for interface version compatibility
   if (strcmp (ifvers, Plugin_info.ifvers) != 0)
   {
      int mmajor = 0, mminor = 0, pmajor = 0, pminor = 0;

      //LOG_CONSOLE (PLID, "%s: meta-interface version mismatch (metamod: %s, %s: %s)", Plugin_info.name, ifvers, Plugin_info.name, Plugin_info.ifvers);
      //LOG_MESSAGE (PLID, "%s: meta-interface version mismatch (metamod: %s, %s: %s)", Plugin_info.name, ifvers, Plugin_info.name, Plugin_info.ifvers);

      // if plugin has later interface version, it's incompatible (update metamod)
      sscanf (ifvers, "%d:%d", &mmajor, &mminor);
      sscanf (META_INTERFACE_VERSION, "%d:%d", &pmajor, &pminor);

      if ((pmajor > mmajor) || ((pmajor == mmajor) && (pminor > mminor)))
      {
         LOG_CONSOLE (PLID, "%s", "metamod version is too old for this plugin; update metamod");
         LOG_ERROR (PLID, "%s", "metamod version is too old for this plugin; update metamod");
         return (FALSE);
      }

      // if plugin has older major interface version, it's incompatible (update plugin)
      else if (pmajor < mmajor)
      {
         LOG_CONSOLE (PLID, "%s", "metamod version is incompatible with this plugin; please find a newer version of this plugin");
         LOG_ERROR (PLID, "%s", "metamod version is incompatible with this plugin; please find a newer version of this plugin");
         return (FALSE);
      }
   }

   return (TRUE); // tell metamod this plugin looks safe
}


// ---------------------------------------------------------------------------
// Client command hook.
// jk_botti normally runs as a metamod plugin, and metamod plugins do NOT get
// the game's ClientCommand callback - only the game DLL does. That means our
// chat commands ("follow me"), the bot menu and the waypoint commands would
// never run. We wrap the game DLL's pfnClientCommand so our own handling
// runs first and the mod still gets the command afterwards.
// ---------------------------------------------------------------------------
static void (*pfnOrigGameClientCommand)(edict_t *pEdict) = NULL;

static void BotClientCommand_Hook(edict_t *pEdict)
{
   // our own handling (chat follow, botmenu, waypoint commands, ...)
   ClientCommand(pEdict);

   // then let the game mod (e.g. Opposing Force) handle it as usual
   if (pfnOrigGameClientCommand)
      pfnOrigGameClientCommand(pEdict);
}

C_DLLEXPORT FORCE_STACK_ALIGN int Meta_Attach (PLUG_LOADTIME now, META_FUNCTIONS *pFunctionTable, meta_globals_t *pMGlobals, gamedll_funcs_t *pGamedllFuncs)
{
   // this function is called when metamod attempts to load the plugin. Since it's the place
   // where we can tell if the plugin will be allowed to run or not, we wait until here to make
   // our initialization stuff, like registering CVARs and dedicated server commands.

   // are we allowed to load this plugin now ?
   if (now > Plugin_info.loadable)
   {
      LOG_CONSOLE (PLID, "%s: plugin NOT attaching (can't load plugin right now)", Plugin_info.name);
      LOG_ERROR (PLID, "%s: plugin NOT attaching (can't load plugin right now)", Plugin_info.name);
      return (FALSE); // returning FALSE prevents metamod from attaching this plugin
   }

   // keep track of the pointers to engine function tables metamod gives us
   gpMetaGlobals = pMGlobals;
   memcpy (pFunctionTable, &gMetaFunctionTable, sizeof (META_FUNCTIONS));
   gpGamedllFuncs = pGamedllFuncs;

   // hook the game dll's ClientCommand so our chat/menu/waypoint commands work
   if (gpGamedllFuncs && gpGamedllFuncs->dllapi_table)
   {
      if (!pfnOrigGameClientCommand)
      {
         pfnOrigGameClientCommand = gpGamedllFuncs->dllapi_table->pfnClientCommand;
         gpGamedllFuncs->dllapi_table->pfnClientCommand = BotClientCommand_Hook;
         LOG_CONSOLE (PLID, "%s: hooked game ClientCommand (chat/menu/waypoint commands enabled)", Plugin_info.name);
      }
   }

   // print a message to notify about plugin attaching
   LOG_CONSOLE (PLID, "%s: plugin attaching", Plugin_info.name);
   LOG_MESSAGE (PLID, "%s: plugin attaching", Plugin_info.name);

   // ask the engine to register the server commands this plugin uses
   REG_SVR_COMMAND ("jk_botti", jk_botti_ServerCommand);

   // init random
   fast_random_seed(time(0) ^ (unsigned long)&bots[0] ^ sizeof(bots));

   CVAR_REGISTER(&jk_botti_version);
   CVAR_SET_STRING("jk_botti_version", Plugin_info.version);

   BotTraceRegisterCvar();

   return (TRUE); // returning TRUE enables metamod to attach this plugin
}


C_DLLEXPORT FORCE_STACK_ALIGN int Meta_Detach (PLUG_LOADTIME now, PL_UNLOAD_REASON reason)
{
   // this function is called when metamod unloads the plugin. A basic check is made in order
   // to prevent unloading the plugin if its processing should not be interrupted.

   // is metamod allowed to unload the plugin ?
   if ((now > Plugin_info.unloadable) && (reason != PNL_CMD_FORCED))
   {
      LOG_CONSOLE (PLID, "%s: plugin NOT detaching (can't unload plugin right now)", Plugin_info.name);
      LOG_ERROR (PLID, "%s: plugin NOT detaching (can't unload plugin right now)", Plugin_info.name);
      return (FALSE); // returning FALSE prevents metamod from unloading this plugin
   }

   // kick any bot off of the server after time/frag limit...
   for (int index = 0; index < 32; index++)
      if (bots[index].is_used)  // is this slot used?
         BotKick(bots[index]);

   // free memory
   WaypointInit();
   for(int i = 0; i < 32; i++)
      free_posdata_list(i);
   UTIL_FreeFuncBreakables();
   FreeCfgBotRecord();

   // remove pm_move hook
   if(old_ppmove)
      old_ppmove->PM_PlaySound = old_PM_PlaySound;

   // try remove hook
   if(!unhook_sendto_function())
      return(FALSE);

   return (TRUE); // returning TRUE enables metamod to unload this plugin
}
