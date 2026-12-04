//
// JK_Botti - be more human!
//
// bot.cpp
//

#include <string.h>

#include <malloc.h>

#include <extdll.h>
#include <dllapi.h>
#include <h_export.h>
#include <meta_api.h>

#include "bot.h"
#include "bot_func.h"
#include "waypoint.h"
#include "bot_weapons.h"
#include "bot_skill.h"
#include "bot_config_init.h"
#include "bot_name_sanitize.h"
#include "bot_trace.h"

#include <sys/types.h>
#include <sys/stat.h>


extern WAYPOINT waypoints[MAX_WAYPOINTS];
extern int num_waypoints;  // number of waypoints currently in use
extern int default_bot_skill;
extern int bot_add_level_tag;
extern int bot_chat_percent;
extern int bot_taunt_percent;
extern int bot_whine_percent;
extern int bot_endgame_percent;
extern int bot_logo_percent;
extern int bot_chat_tag_percent;
extern int bot_chat_drop_percent;
extern int bot_chat_swap_percent;
extern int bot_chat_lower_percent;
extern qboolean b_random_color;
extern qboolean debug_minmax;

extern qboolean g_in_intermission;

extern bot_chat_t bot_chat[MAX_BOT_CHAT];
extern bot_chat_t bot_whine[MAX_BOT_CHAT];
extern int bot_chat_count;
extern int bot_whine_count;
extern int recent_bot_chat[];
extern int recent_bot_whine[];
extern qboolean checked_teamplay;
extern qboolean is_team_play;
extern float bot_think_spf;
extern int team_balancetype;
extern char *team_blockedlist;

extern char g_team_list[TEAMPLAY_TEAMLISTLENGTH];
extern char g_team_names[MAX_TEAMS][MAX_TEAMNAME_LENGTH];

const char *BotPersonalityName(int personality)
{
   switch (personality)
   {
      case PERSONALITY_CAMPER:     return "camper";
      case PERSONALITY_SNIPER:     return "sniper";
      case PERSONALITY_FOLLOWER:   return "follower";
      case PERSONALITY_CHATTERBOX: return "chatterbox";
      case PERSONALITY_NORMAL:
      default:                     return "normal";
   }
}
extern int g_team_scores[MAX_TEAMS];
extern int g_num_teams;
extern qboolean g_team_limit;

extern int number_skins;
extern skin_t bot_skins[MAX_SKINS];

bot_t bots[32];   // max of 32 bots in a game
qboolean b_observer_mode = FALSE;
qboolean b_botdontshoot = FALSE;


//
static qboolean BotLowHealth( bot_t &pBot )
{
   return(pBot.pEdict->v.health + 0.8f * pBot.pEdict->v.armorvalue < VALVE_MAX_NORMAL_HEALTH * 0.5f);
}


//
void BotKick(bot_t &pBot)
{
   char cmd[64];

   if(pBot.userid <= 0)  // user id filled in yet?
      pBot.userid = GETPLAYERUSERID(pBot.pEdict);

   JKASSERT(pBot.is_used == FALSE);
   JKASSERT(FNullEnt(pBot.pEdict));
   JKASSERT(pBot.userid <= 0);

   safevoid_snprintf(cmd, sizeof(cmd), "kick # %d\n", pBot.userid);

   SERVER_COMMAND(cmd);  // kick the bot using 'kick # <userid>'
   SERVER_EXECUTE();
}


//
static void BotSpawnInit_TimersAndPhysics( bot_t &pBot )
{
   pBot.f_recoil = 0;

   pBot.v_prev_origin = Vector(9999.0, 9999.0, 9999.0);
   pBot.f_speed_check_time = gpGlobals->time;

   pBot.waypoint_origin = Vector(0, 0, 0);
   pBot.f_waypoint_time = 0.0;
   pBot.curr_waypoint_index = -1;
   pBot.prev_waypoint_index[0] = -1;
   pBot.prev_waypoint_index[1] = -1;
   pBot.prev_waypoint_index[2] = -1;
   pBot.prev_waypoint_index[3] = -1;
   pBot.prev_waypoint_index[4] = -1;

   pBot.f_random_waypoint_time = gpGlobals->time;
   pBot.waypoint_goal = -1;
   pBot.wpt_goal_type = WPT_GOAL_NONE;
   pBot.trace_last_stuck_wpt = -2;
   pBot.b_narrow_path = FALSE;
   pBot.v_prev_waypoint_origin = Vector(0, 0, 0);
   pBot.f_waypoint_goal_time = 0.0;
   pBot.prev_waypoint_distance = 0.0;
   pBot.f_last_item_found = 0.0;
   for (int _bli = 0; _bli < 4; _bli++) { pBot.bad_ladder_wpt[_bli] = -1; pBot.f_bad_ladder_wpt_until[_bli] = 0.0f; }
   pBot.ladder_approach_wpt = -1;
   pBot.f_ladder_approach_start = 0.0f;

   pBot.pTrackSoundEdict = NULL;
   pBot.f_track_sound_time = 0.0;

   memset(pBot.exclude_points, -1, sizeof(pBot.exclude_points));

   pBot.b_on_ground = 0;
   pBot.b_on_ladder = 0;
   pBot.b_in_water = 0;
   pBot.b_ducking = 0;
   pBot.b_has_enough_ammo_for_good_weapon = 0;
   pBot.b_only_has_weak_weapons = 0;
   pBot.b_low_health = 0;

   pBot.f_frame_accumulator = bot_think_spf;
}


static void BotSpawnInit_CombatState( bot_t &pBot )
{
   pBot.f_last_time_attacked = 0;

   pBot.eagle_secondary_state = 0;

   pBot.pBotEnemy = NULL;
   pBot.f_bot_see_enemy_time = gpGlobals->time;
   pBot.v_bot_see_enemy_origin = Vector(-99999,-99999,-99999);
   pBot.f_next_find_visible_sound_enemy_time = 0.0f;

   pBot.f_duck_time = 0.0;

   // delay random movement/jumping at spawn to prevent jitter and focus on objectives
   pBot.f_random_jump_time = gpGlobals->time + 5.0f;
   pBot.f_random_jump_duck_time = 0.0;
   pBot.f_random_jump_duck_end = 0.0;
   pBot.f_random_duck_time = gpGlobals->time + 5.0f;
   pBot.prev_random_type = 0;

   pBot.f_sniper_aim_time = 0.0;

   pBot.f_shoot_time = gpGlobals->time;
   pBot.f_primary_charging = -1.0;
   pBot.f_secondary_charging = -1.0;
   pBot.f_satchel_detonate_time = 0;
   pBot.f_satchel_check_time = 0;
   pBot.b_satchel_detonating = FALSE;
   pBot.i_satchel_retry_count = 0;
   pBot.charging_weapon_id = 0;
   pBot.f_grenade_search_time = 0.0;
   pBot.f_grenade_found_time = 0.0;
   pBot.current_weapon_index = -1;
   pBot.current_opt_distance = 99999.0;

   pBot.f_pause_time = 0.0;
   pBot.f_sound_update_time = 0.0;
}


static void BotSpawnInit_SpecialAbilities( bot_t &pBot )
{
   pBot.b_longjump_do_jump = FALSE;
   pBot.b_longjump = FALSE;
   pBot.f_combat_longjump = gpGlobals->time + 5.0f;
   pBot.f_longjump_time = 0.0;
   pBot.b_combat_longjump = FALSE;

   pBot.b_see_tripmine = FALSE;
   pBot.b_shoot_tripmine = FALSE;
   pBot.v_tripmine = Vector(0,0,0);
   pBot.tripmine_edict = NULL;

   pBot.i_tripmine_deployed = 0;
   pBot.f_tripmine_time = gpGlobals->time + 5.0f;
   pBot.f_tripmine_pickup_time = 0.0f;
   pBot.i_tripmine_state = 0;
   pBot.f_tripmine_state_time = 0.0f;
   pBot.pTripminePickup = NULL;

   pBot.b_use_health_station = FALSE;
   pBot.f_use_health_time = 0.0;
   pBot.b_use_HEV_station = FALSE;
   pBot.f_use_HEV_time = 0.0;

   pBot.b_use_button = FALSE;
   pBot.f_use_button_time = 0;
   pBot.b_lift_moving = FALSE;

   pBot.v_use_target = Vector(0,0,0);

   // CTF powerups reset on spawn
   pBot.ctf_powerup = BOT_CTF_POWERUP_NONE;
   pBot.f_ctf_powerup_time = 0.0f;
   pBot.f_ctf_last_cap_time = 0.0f;
   pBot.b_was_carrying_enemy_flag = FALSE;
   pBot.ctf_path_len = 0;
   pBot.f_ctf_stuck_time = 0.0f;

   // Reset per-spawn CTF join/menu state only if not already properly on a team.
   // Avoid re-sending join/class commands on every respawn (causes join/role spam).
   {
      qboolean on_team = FALSE;
      edict_t *pEd = pBot.pEdict;
      if (pEd && !FNullEnt(pEd))
      {
         int ct = (int)pEd->v.team;
         if (ct == 1 || ct == 2)
            on_team = TRUE;
         else
         {
            char tname[32] = {0};
            UTIL_GetTeam(pEd, tname, sizeof(tname));
            if (!stricmp(tname, "black mesa") || !stricmp(tname, "opposing force"))
               on_team = TRUE;
         }
      }
      if (!on_team)
      {
         pBot.ctf_team_sent = FALSE;
         pBot.ctf_class_sent = FALSE;
         pBot.ctf_class_retries = 0;
      }
      else
      {
         // Keep desired team in sync and avoid re-issuing join/class commands.
         if (pEd && ((int)pEd->v.team == 1 || (int)pEd->v.team == 2))
            pBot.ctf_desired_team = (int)pEd->v.team;
         pBot.ctf_team_sent = TRUE;
         pBot.ctf_class_sent = TRUE;
         pBot.ctf_class_retries = 3; // don't trigger extra selectchar retries
      }
   }
   pBot.ctf_join_retry_time = 0.0f;
   pBot.pFollowTarget = NULL;
   pBot.b_following = FALSE;
   pBot.f_follow_command_time = 0.0f;
   pBot.b_direct_move = FALSE;
   pBot.v_direct_move_goal = Vector(0,0,0);
   pBot.f_direct_move_block_time = 0.0f;
   // assign CTF role if unset (strongly favor attackers/flag runners)
   if (pBot.ctf_role != 0 && pBot.ctf_role != 1)
      pBot.ctf_role = 0;
}


static void BotSpawnInit_BehaviorAndInventory( bot_t &pBot )
{
   pBot.blinded_time = 0.0;
   pBot.f_max_speed = CVAR_GET_FLOAT("sv_maxspeed");
   pBot.f_prev_speed = 0.0;  // fake "paused" since bot is NOT stuck
   pBot.f_find_item = 0.0;
   pBot.b_not_maxspeed = FALSE;

   pBot.ladder_dir = LADDER_UNKNOWN;
   pBot.f_start_use_ladder_time = 0.0;
   pBot.f_end_use_ladder_time = 0.0;
   pBot.waypoint_top_of_ladder = FALSE;

   pBot.f_wall_check_time = 0.0;
   pBot.f_wall_on_right = 0.0;
   pBot.f_wall_on_left = 0.0;
   pBot.f_dont_avoid_wall_time = 0.0;
   pBot.f_look_for_waypoint_time = 0.0;
   pBot.f_jump_time = 0.0;
   pBot.f_drop_check_time = 0.0;

   // pick a wander direction (50% of the time to the left, 50% to the right)
   pBot.wander_dir = (RANDOM_LONG2(1, 100) <= 50) ? WANDER_LEFT : WANDER_RIGHT;

   pBot.f_move_direction = 1;

   pBot.f_exit_water_time = 0.0;

   pBot.b_spray_logo = FALSE;

   pBot.f_reaction_target_time = 0.0;

   pBot.b_set_special_shoot_angle = FALSE;
   pBot.f_special_shoot_angle = 0.0;

   pBot.f_weaponchange_time = 0.0;

   pBot.f_pause_look_time = 0.0;

   pBot.f_current_hearing_sensitivity = -1;

   memset(&(pBot.current_weapon), 0, sizeof(pBot.current_weapon));
   memset(&(pBot.m_rgAmmo), 0, sizeof(pBot.m_rgAmmo));

   // Give bots an immediate objective on spawn to break "butter churn"/idle circling.
   // Head toward own flag/base first (then normal CTF logic takes over).
   if (g_is_ctf_map && pBot.pEdict && !FNullEnt(pBot.pEdict))
   {
      edict_t *best = NULL;
      float best_d = 999999.0f;
      edict_t *p = NULL;
      int my_team = 0;
      char tname[32] = {0};
      UTIL_GetTeam(pBot.pEdict, tname, sizeof(tname));
      if (!stricmp(tname, "black mesa")) my_team = 1;
      else if (!stricmp(tname, "opposing force")) my_team = 2;
      else my_team = (int)pBot.pEdict->v.team;

      // Prefer own team's flag/base to get out of spawn and into play.
      while ((p = UTIL_FindEntityByClassname(p, "item_ctfflag")) != NULL)
      {
         int ft = 0;
         // Try to infer flag team by base proximity/team info if available
         ft = (int)p->v.team;
         // fallback: detect by nearest base team? skip complex detection, just consider all flags but prefer closer
         float d = (p->v.origin - pBot.pEdict->v.origin).Length();
         // if we can identify team, prefer own flag strongly
         if (my_team != 0 && ft == my_team)
            d *= 0.25f;
         if (d < best_d) { best_d = d; best = p; }
      }
      // try bases as well
      p = NULL;
      while ((p = UTIL_FindEntityByClassname(p, "item_ctfbase")) != NULL)
      {
         int bt = (int)p->v.team;
         float d = (p->v.origin - pBot.pEdict->v.origin).Length();
         if (my_team != 0 && bt == my_team)
            d *= 0.25f;
         if (d < best_d) { best_d = d; best = p; }
      }
      if (best)
      {
         pBot.b_direct_move = TRUE;
         pBot.v_direct_move_goal = best->v.origin;
         pBot.waypoint_goal = -1;
         pBot.wpt_goal_type = WPT_GOAL_LOCATION;
      }
   }
}


static void BotSpawnInit( bot_t &pBot )
{
   BotSpawnInit_TimersAndPhysics(pBot);
   BotSpawnInit_CombatState(pBot);
   BotSpawnInit_SpecialAbilities(pBot);
   BotSpawnInit_BehaviorAndInventory(pBot);
}


static void BotPickLogo(bot_t &pBot)
{
   qboolean used;
   int logo_index;
   int check_count;
   int index;

   pBot.logo_name[0] = 0;

   if (num_logos == 0)
      return;

   logo_index = RANDOM_LONG2(1, num_logos) - 1;  // zero based

   // check make sure this name isn't used
   used = TRUE;
   check_count = 0;

   while ((used) && (check_count < MAX_BOT_LOGOS))
   {
      used = FALSE;

      for (index=0; index < 32; index++)
      {
         if (bots[index].is_used)
         {
            if (strcmp(bots[index].logo_name, bot_logos[logo_index]) == 0)
            {
               used = TRUE;
            }
         }
      }

      if (used)
         logo_index++;

      if (logo_index >= num_logos)
         logo_index = 0;

      check_count++;
   }

   safe_strcopy(pBot.logo_name, sizeof(pBot.logo_name), bot_logos[logo_index]);
}


static void BotSprayLogo(bot_t &pBot)
{
   edict_t * pEntity = pBot.pEdict;
   char *logo_name = pBot.logo_name;

   int index;
   TraceResult pTrace;
   Vector v_src, v_dest;

   v_src = pEntity->v.origin + pEntity->v.view_ofs;
   v_dest = v_src + UTIL_AnglesToForward(pEntity->v.v_angle) * 80;
   UTIL_TraceMove( v_src, v_dest, ignore_monsters, pEntity->v.pContainingEntity, &pTrace );

   index = DECAL_INDEX(logo_name);

   if (index < 0)
      return;

   if ((pTrace.pHit) && (pTrace.flFraction < 1.0f))
   {
      if (pTrace.pHit->v.solid != SOLID_BSP)
         return;

      MESSAGE_BEGIN( MSG_BROADCAST, SVC_TEMPENTITY );

      if (index > 255)
      {
         WRITE_BYTE( TE_WORLDDECALHIGH);
         index -= 256;
      }
      else
         WRITE_BYTE( TE_WORLDDECAL );

      WRITE_COORD( pTrace.vecEndPos.x );
      WRITE_COORD( pTrace.vecEndPos.y );
      WRITE_COORD( pTrace.vecEndPos.z );
      WRITE_BYTE( index );

      MESSAGE_END();

      EMIT_SOUND_DYN2(pEntity, CHAN_VOICE, "player/sprayer.wav", 1.0, ATTN_NORM, 0, 100);
   }
}


// Shuffled name bag: every configured name is used once before any name can
// repeat.  A dedicated RNG is reseeded for each map so the first names on a
// new map are not a continuation (or repeat) of the previous map's order.
static int bot_name_bag[MAX_BOT_NAMES];
static int bot_name_bag_count = 0;
static int bot_name_bag_pos = 0;
static int bot_name_bag_total = -1;
static unsigned int bot_name_rng_state = 0;
static unsigned int bot_name_bag_generation = 0;
static int bot_name_seed_pending = 1;

static unsigned int BotNameHashString(const char *text)
{
   unsigned int hash = 2166136261u;

   if (text == NULL)
      return hash;

   while (*text)
   {
      hash ^= (unsigned char)*text++;
      hash *= 16777619u;
   }

   return hash;
}

static unsigned int BotNameRand(void)
{
   // xorshift32; state is kept non-zero by BotNameSeedRandom()
   unsigned int x = bot_name_rng_state;

   x ^= x << 13;
   x ^= x >> 17;
   x ^= x << 5;
   bot_name_rng_state = x;

   return x;
}

static int BotNameRandomLong(int low, int high)
{
   if (low >= high)
      return low;

   return low + (int)(BotNameRand() % (unsigned int)(high - low + 1));
}

static void BotNameSeedRandom(void)
{
   const char *mapname = STRING(gpGlobals->mapname);
   double now = UTIL_GetSecs();
   unsigned int seed;

   // Map name, wall clock, generation counter, and this process's address
   // space all contribute.  A fast map restart still changes the order.
   seed = BotNameHashString(mapname);
   // Go through 64-bit microseconds: converting the full double straight to
   // 32-bit unsigned is undefined once the value exceeds UINT_MAX (the wall
   // clock in seconds is already far beyond that when scaled by 1e6).
   unsigned long long now_us = (unsigned long long)(now * 1000000.0);
   seed ^= (unsigned int)now_us;
   seed ^= (unsigned int)(now_us >> 32);
   seed ^= bot_name_bag_generation * 2654435761u;
   seed ^= (unsigned int)(size_t)&bot_name_bag;

   if (seed == 0)
      seed = 0x9E3779B9u;

   bot_name_rng_state = seed;

   // Warm up so the first few draws are already well mixed.
   BotNameRand();
   BotNameRand();
   BotNameRand();
   BotNameRand();
}

void BotNameBagReset(void)
{
   bot_name_bag_count = 0;
   bot_name_bag_pos = 0;
   bot_name_bag_total = -1;
   bot_name_bag_generation++;
   bot_name_seed_pending = 1;
}

static void BotNameBagRefill(void)
{
   int i;

   if (bot_name_seed_pending)
   {
      BotNameSeedRandom();
      bot_name_seed_pending = 0;
   }

   bot_name_bag_total = number_names;
   bot_name_bag_count = number_names;
   bot_name_bag_pos = 0;

   for (i = 0; i < number_names; i++)
      bot_name_bag[i] = i;

   // Fisher-Yates shuffle
   for (i = number_names - 1; i > 0; i--)
   {
      int j = BotNameRandomLong(0, i);
      int tmp = bot_name_bag[i];
      bot_name_bag[i] = bot_name_bag[j];
      bot_name_bag[j] = tmp;
   }
}

static qboolean BotNameIsUsed(int name_index)
{
   int index;
   edict_t *pPlayer;

   for (index = 1; index <= gpGlobals->maxClients; index++)
   {
      pPlayer = INDEXENT(index);

      if (pPlayer && !pPlayer->free && !FBitSet(pPlayer->v.flags, FL_PROXY))
      {
         const char * netname = STRING(pPlayer->v.netname);

         //check if bot name is [lvlX]name format...
         if (strncmp(netname, "[lvl", 4) == 0 && netname[4] >= '1' && netname[4] <= '5' && netname[5] == ']')
            netname += 6;

         if (strcmp(bot_names[name_index], netname) == 0)
            return TRUE;
      }
   }

   return FALSE;
}

static void BotPickName( char *name_buffer, int sizeof_name_buffer )
{
   int name_index = -1;
   int fallback = -1;
   int remaining;

   if (number_names == 0)
   {
      safe_strcopy(name_buffer, sizeof_name_buffer, "Bot");
      return;
   }

   if (bot_name_bag_total != number_names || bot_name_bag_pos >= bot_name_bag_count)
      BotNameBagRefill();

   // Draw from the shuffled bag.  If a name is currently held by a human or
   // another bot, skip it and keep drawing so we don't hand out duplicates.
   // A refill mid-search can redraw names already checked, so remember which
   // ones were seen and stop after every configured name has been tried once.
   static unsigned char tried[(MAX_BOT_NAMES + 7) / 8];
   memset(tried, 0, (number_names + 7) / 8);
   remaining = number_names;

   while (remaining > 0)
   {
      if (bot_name_bag_pos >= bot_name_bag_count)
         BotNameBagRefill();

      name_index = bot_name_bag[bot_name_bag_pos++];

      unsigned char bit = (unsigned char)(1u << (name_index & 7));
      if (tried[name_index >> 3] & bit)
         continue;

      tried[name_index >> 3] |= bit;
      remaining--;

      if (!BotNameIsUsed(name_index))
         break;

      if (fallback < 0)
         fallback = name_index;

      name_index = -1;
   }

   // Every configured name is in use; fall back to a random one.
   if (name_index < 0)
      name_index = (fallback >= 0) ? fallback : RANDOM_LONG2(0, number_names - 1);

   safe_strcopy(name_buffer, sizeof_name_buffer, bot_names[name_index]);
}


//
static qboolean TeamInTeamBlockList(const char * teamname)
{
   if(!team_blockedlist)
      team_blockedlist = strdup("");

   // make a copy because strtok is destructive
   int slen = strlen(team_blockedlist);
   if (slen > 4096)
      slen = 4096;
   char * blocklist = (char*)alloca(slen+1);
   memcpy(blocklist, team_blockedlist, slen);
   blocklist[slen] = '\0';

   char *pName = strtok( blocklist, ";" );
   while ( pName != NULL && *pName)
   {
      if(!stricmp(teamname, pName))
      {
         //UTIL_ConsolePrintf("in block list: %s", pName);
         return(TRUE);
      }

      pName = strtok( NULL, ";" );
   }

   return(FALSE);
}


//
static int GetSpecificTeam_CountTeamMembers(int team_index, qboolean only_count_bots)
{
   int count = 0;
   char teamname[MAX_TEAMNAME_LENGTH];

   // collect player counts for team
   for(int j = 1; j <= gpGlobals->maxClients; j++)
   {
      edict_t * pClient = INDEXENT(j);

      // skip unactive clients
      if(!pClient || pClient->free || FNullEnt(pClient) || GETPLAYERUSERID(pClient) <= 0 || STRING(pClient->v.netname)[0] == 0)
         continue;

      // only count bots? skip non-bots
      if(only_count_bots && UTIL_GetBotIndex(pClient) == -1)
         continue;

      // match team
      if(!stricmp(UTIL_GetTeam(pClient, teamname, sizeof(teamname)), g_team_names[team_index]))
      {
         count++;
      }
   }

   return count;
}


//
static void GetSpecificTeam_CompareAndTrack(int count, int i, qboolean get_smallest, int &find_count, int &find_index)
{
   if(get_smallest)
   {
      // smaller?
      if(count < find_count)
      {
         find_count = count;
         find_index = i;
      }
   }
   else
   {
      // larger?
      if(count > find_count)
      {
         find_count = count;
         find_index = i;
      }
   }
}


//
char * GetSpecificTeam(char * teamstr, size_t slen, qboolean get_smallest, qboolean get_largest, qboolean only_count_bots)
{
   if(!!get_smallest + !!get_largest != 1)
      return(NULL);

   // get team
   int find_index = -1;
   int find_count = get_smallest ? 9999 : -1;

   for(int i = 0; i < MAX_TEAMS; i++)
   {
      if(*g_team_names[i] && !TeamInTeamBlockList(g_team_names[i]))
      {
         int count = GetSpecificTeam_CountTeamMembers(i, only_count_bots);

         GetSpecificTeam_CompareAndTrack(count, i, get_smallest, find_count, find_index);
      }
   }

   // got it?
   if(find_index != -1)
   {
      if(get_largest && find_count == 0)
         return(NULL);

      safe_strcopy(teamstr, slen, g_team_names[find_index]);
      return(teamstr);
   }

   return(NULL);
}


//
static int GetTeamIndex( const char *pTeamName )
{
   if ( pTeamName && *pTeamName != 0 )
   {
      // try to find existing team
      for ( int tm = 0; tm < g_num_teams; tm++ )
      {
         if ( !stricmp( g_team_names[tm], pTeamName ) )
            return tm;
      }
   }

   return -1;   // No match
}


//
static void RecountTeams(void)
{
   if(!is_team_play)
      return;

   // Construct teams list
   char teamlist[TEAMPLAY_TEAMLISTLENGTH];
   char *pName;

   // loop through all teams, recounting everything
   g_num_teams = 0;

   // Copy all of the teams from the teamlist
   // make a copy because strtok is destructive
   safe_strcopy(teamlist, sizeof(teamlist), g_team_list);

   pName = teamlist;
   pName = strtok( pName, ";" );
   while ( pName != NULL && *pName )
   {
      if ( GetTeamIndex( pName ) < 0 )
      {
         safe_strcopy(g_team_names[g_num_teams], sizeof(g_team_names[g_num_teams]), pName);
         g_num_teams++;

         if(g_num_teams == MAX_TEAMS)
            break;
      }

      pName = strtok( NULL, ";" );
   }

   if ( g_num_teams < 2 )
   {
      g_num_teams = 0;
      g_team_limit = FALSE;
   }

   // Sanity check
   memset( g_team_scores, 0, sizeof(g_team_scores) );

   // loop through all clients
   for ( int i = 1; i <= gpGlobals->maxClients; i++ )
   {
      edict_t * plr = INDEXENT(i);

      if(!plr || plr->free || FNullEnt(plr) || GETPLAYERUSERID(plr) <= 0 || STRING(plr->v.netname)[0] == 0)
         continue;

      char teamname[MAX_TEAMNAME_LENGTH];
      const char *pTeamName;

      pTeamName = UTIL_GetTeam(plr, teamname, sizeof(teamname));

      // try add to existing team
      int tm = GetTeamIndex( pTeamName );

      if ( tm < 0 ) // no team match found
      {
         if ( !g_team_limit && g_num_teams < MAX_TEAMS)
         {
            // add to new team
            tm = g_num_teams;
            g_num_teams++;
            g_team_scores[tm] = 0;
            safe_strcopy(g_team_names[tm], sizeof(g_team_names[tm]), pTeamName);
         }
      }

      if ( tm >= 0 )
      {
         g_team_scores[tm] += (int)plr->v.frags;
      }
   }
}


//
void BotCheckTeamplay(void)
{
   float f_team_play = CVAR_GET_FLOAT("mp_teamplay");  // teamplay enabled?

   if (f_team_play > 0.0f)
      is_team_play = TRUE;
   else
      is_team_play = FALSE;

   checked_teamplay = TRUE;

   // get team list, exactly as in teamplay_gamerules.cpp
   if(is_team_play)
   {
      safe_strcopy(g_team_list, sizeof(g_team_list), CVAR_GET_STRING("mp_teamlist"));

      edict_t *pWorld = INDEXENT(0);
      if ( pWorld && pWorld->v.team )
      {
         if ( CVAR_GET_FLOAT("mp_teamoverride") != 0.0f )
         {
            const char *pTeamList = STRING(pWorld->v.team);
            if ( pTeamList && *pTeamList )
            {
               safe_strcopy(g_team_list, sizeof(g_team_list), pTeamList);
            }
         }
      }

      // Has the server set teams
      g_team_limit = ( *g_team_list != 0 );

      RecountTeams();
   }
   else
   {
      g_team_list[0] = 0;
      g_team_limit = FALSE;

      memset(g_team_names, 0, sizeof(g_team_names));
   }
}


static void BotCreate_SelectSkin(const char *skin, char *c_skin, int sizeof_c_skin)
{
   char balanceskin[MAX_TEAMNAME_LENGTH];
   int max_skin_index = number_skins;

   // balance teams, ignore input skin
   if(is_team_play && team_balancetype >= 1 && g_team_limit)
   {
      RecountTeams();

      // get smallest team
      if(GetSpecificTeam(balanceskin, sizeof(balanceskin), TRUE, FALSE, FALSE))
      {
         if (skin != NULL && skin[0] != '\0')
            UTIL_ConsolePrintf("[warning] Teambalance overriding input model '%s' with '%s'", skin, balanceskin);

         skin = balanceskin;
      }
   }

   if (skin == NULL || skin[0] == '\0')
   {
      int index = RANDOM_LONG2(0, number_skins-1);

      // check if this skin has already been used...
      while (bot_skins[index].skin_used == TRUE)
      {
         index++;

         if (index == max_skin_index)
            index = 0;
      }

      bot_skins[index].skin_used = TRUE;

      // check if all skins are now used...
      int i;
      for (i = 0; i < max_skin_index; i++)
      {
         if (bot_skins[i].skin_used == FALSE)
            break;
      }

      // if all skins are used, reset used to FALSE for next selection
      if (i == max_skin_index)
      {
         for (i = 0; i < max_skin_index; i++)
            bot_skins[i].skin_used = FALSE;
      }

      safe_strcopy(c_skin, sizeof_c_skin, bot_skins[index].model_name);
   }
   else
   {
      safe_strcopy(c_skin, sizeof_c_skin, skin);
   }

   for (int i = 0; c_skin[i] != 0; i++)
      c_skin[i] = tolower( c_skin[i] );  // convert to all lowercase
}


static qboolean BotCreate_ValidateModelFile(const char *c_skin)
{
   // check existance of player model file only on listenserver, dedicated server doesn't _need_ model.
   if(!IS_DEDICATED_SERVER())
   {
      int max_skin_index = number_skins;
      qboolean found = FALSE;
      int index = 0;

      while ((!found) && (index < max_skin_index))
      {
         if (strcmp(c_skin, bot_skins[index].model_name) == 0)
            found = TRUE;
         else
            index++;
      }

      if (found == FALSE)
      {
         char dir_name[128];
         char filename[256];

         struct stat stat_str;

         GetGameDir(dir_name);

         safevoid_snprintf(filename, sizeof(filename), "%s/models/player/%s", dir_name, c_skin);

         if (stat(filename, &stat_str) != 0)
         {
            safevoid_snprintf(filename, sizeof(filename), "valve/models/player/%s", c_skin);

            if (stat(filename, &stat_str) != 0)
            {
               UTIL_ConsolePrintf("model \"%s\" is unknown.\n", c_skin );
               UTIL_ConsolePrintf("use barney, gina, gman, gordon, helmet, hgrunt,\n");
               UTIL_ConsolePrintf("    recon, robo, scientist, or zombie\n");
               return FALSE;
            }
         }
      }
   }

   return TRUE;
}


static void BotCreate_SelectName(const char *name, const char *c_skin,
   char *c_name, int sizeof_c_name)
{
   if ((name != NULL) && (*name != 0))
   {
      safe_strcopy(c_name, sizeof_c_name, name);
   }
   else
   {
      if (number_names > 0)
         BotPickName( c_name, sizeof_c_name );
      else
      {
         // copy the name of the model to the bot's name...
         safe_strcopy(c_name, sizeof_c_name, c_skin);
      }
   }
}


static void BotCreate_ProcessSkillAndColors(int &skill, int &top_color,
   int &bottom_color, qboolean &got_skill_arg, char *c_topcolor,
   int sizeof_topcolor, char *c_bottomcolor, int sizeof_bottomcolor)
{
   if (skill >= 1 && skill <= 5)
   {
      got_skill_arg = TRUE;
   }
   if (skill < 1 || skill > 5)
   {
      skill = default_bot_skill;
      got_skill_arg = FALSE;
   }

   if ((top_color < 0) || (top_color > 255))
      top_color = RANDOM_LONG2(0, 255);
   if ((bottom_color < 0) || (bottom_color > 255))
      bottom_color = RANDOM_LONG2(0, 255);

   safevoid_snprintf(c_topcolor, sizeof_topcolor, "%d", top_color);
   safevoid_snprintf(c_bottomcolor, sizeof_bottomcolor, "%d", bottom_color);
}


static void BotCreate_SanitizeNameAndTags(char *c_name, int sizeof_c_name,
   int &skill, qboolean got_skill_arg)
{
   // remove any illegal characters from name...
   bot_name_sanitize(c_name);

   // Bug fix: remove "(1)" tags from name, HLDS adds "(1)" on duplicated names (and "(2), (3), ...")
   bot_name_strip_hlds_tag(c_name);

   // Bug fix: remove [lvlX] tags always
   {
      int tag_skill = 0;
      bot_name_strip_skill_tag(c_name, got_skill_arg ? NULL : &tag_skill);
      if(tag_skill)
         skill = tag_skill;
   }

   //
   if(bot_add_level_tag)
   {
      char tmp[BOT_NAME_LEN];

      safevoid_snprintf(tmp, sizeof(tmp), "[lvl%d]%s", skill, c_name);
      tmp[sizeof(tmp)-1] = 0;  // make sure c_name is null terminated
      safe_strcopy(c_name, sizeof_c_name, tmp);
      c_name[sizeof_c_name-1] = 0;  // make sure c_name is null terminated
   }
}


static int BotCreate_CreateFakeClient(char *c_name, char *c_skin,
   char *c_topcolor, char *c_bottomcolor, int top_color,
   int bottom_color, edict_t *&BotEnt)
{
   if(UTIL_GetBotCount() < 32)
      BotEnt = (*g_engfuncs.pfnCreateFakeClient)( c_name );
   else
      BotEnt = NULL;

   if (FNullEnt( BotEnt ))
   {
      UTIL_ConsolePrintf("%s\n", "Max. Players reached. Can't create bot!");
      return -1;
   }

   char ptr[128];  // allocate space for message from ClientConnect
   char *infobuffer;
   int clientIndex;

   int index = 0;
   while ((index < 32) && (bots[index].is_used))
      index++;

   if (index == 32)
   {
      UTIL_ConsolePrintf("Can't create bot!\n");
      return -1;
   }

   UTIL_ConsolePrintf("jk_botti: adding bot...\n");

   // create the player entity by calling MOD's player function
   // (from LINK_ENTITY_TO_CLASS for player object)

   CALL_GAME_ENTITY (PLID, "player", VARS(BotEnt));

   infobuffer = GET_INFOKEYBUFFER( BotEnt );
   clientIndex = ENTINDEX( BotEnt );

   // is this a MOD that supports model colors AND it's not teamplay?
   SET_CLIENT_KEYVALUE( clientIndex, infobuffer, "model", c_skin );

   if (top_color != -1)
      SET_CLIENT_KEYVALUE( clientIndex, infobuffer, "topcolor", c_topcolor );

   if (bottom_color != -1)
      SET_CLIENT_KEYVALUE( clientIndex, infobuffer, "bottomcolor", c_bottomcolor );

   // JK_Botti fix, call our own ClientConnect first.
   jkbotti_ClientConnect( BotEnt, c_name, "::::local:jk_botti", ptr );
   MDLL_ClientConnect( BotEnt, c_name, "127.0.0.1", ptr );

   // JK_Botti fix, call our own ClientPutInServer first.
   jkbotti_ClientPutInServer( BotEnt );
   MDLL_ClientPutInServer( BotEnt );

   BotEnt->v.flags |= FL_THIRDPARTYBOT | FL_FAKECLIENT;

   return index;
}


static void BotCreate_InitializeState(int index, edict_t *BotEnt,
   const char *c_skin, int top_color, int bottom_color, int cfg_bot_index,
   int skill)
{
   // initialize all the variables for this bot...

   bot_t &pBot = bots[index];
   memset(&pBot, 0, sizeof(pBot));

   pBot.is_used = TRUE;
   pBot.userid = 0;
   pBot.cfg_bot_index = cfg_bot_index;
   pBot.f_create_time = gpGlobals->time;
   pBot.name[0] = 0;  // name not set by server yet

   safe_strcopy(pBot.skin, sizeof(pBot.skin), c_skin);

   pBot.top_color = top_color;
   pBot.bottom_color = bottom_color;

   pBot.pEdict = BotEnt;

   BotPickLogo(pBot);

   BotSpawnInit(pBot);

   pBot.need_to_initialize = FALSE;  // don't need to initialize yet

   BotEnt->v.idealpitch = BotEnt->v.v_angle.x;
   BotEnt->v.ideal_yaw = BotEnt->v.v_angle.y;

   // these should REALLY be MOD dependant...
   BotEnt->v.pitch_speed = 270;  // slightly faster than HLDM of 225
   BotEnt->v.yaw_speed = 250; // slightly faster than HLDM of 210

   pBot.idle_angle = 0.0;
   pBot.idle_angle_time = 0.0;

   pBot.chat_percent = bot_chat_percent;
   pBot.taunt_percent = bot_taunt_percent;
   pBot.whine_percent = bot_whine_percent;
   pBot.endgame_percent = bot_endgame_percent;
   pBot.chat_tag_percent = bot_chat_tag_percent;
   pBot.chat_drop_percent = bot_chat_drop_percent;
   pBot.chat_swap_percent = bot_chat_swap_percent;
   pBot.chat_lower_percent = bot_chat_lower_percent;
   pBot.logo_percent = bot_logo_percent;
   pBot.f_strafe_direction = 0.0;  // not strafing
   pBot.f_strafe_time = 0.0;

   pBot.bot_skill = skill - 1;  // 0 based for array indexes
   pBot.weapon_skill = skill;

   pBot.b_bot_say = FALSE;
   pBot.f_bot_say = 0.0;
   pBot.bot_say_msg[0] = 0;
   pBot.f_bot_chat_time = gpGlobals->time;
   pBot.b_bot_endgame = FALSE;

   // Personality: randomize on (re)create for variety (avoid "all normal").
   pBot.personality = RANDOM_LONG2(0, PERSONALITY_COUNT - 1);
   pBot.pFollowTarget = NULL;
   pBot.b_following = FALSE;
   pBot.f_follow_command_time = 0.0f;
   pBot.b_direct_move = FALSE;
   pBot.v_direct_move_goal = Vector(0,0,0);
   pBot.f_direct_move_block_time = 0.0f;
   // Initial creation: join/class not sent yet (BotSpawnInit may adjust if already on team)
   pBot.ctf_team_sent = FALSE;
   pBot.ctf_class_sent = FALSE;
   pBot.ctf_class_retries = 0;
   pBot.ctf_join_retry_time = 0.0f;
   if (pBot.ctf_desired_team == 0)
   {
      int t1 = 0, t2 = 0;
      if (g_is_ctf_map)
      {
         for (int ci = 1; ci <= gpGlobals->maxClients; ci++)
         {
            edict_t *cl = INDEXENT(ci);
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
      else
      {
         pBot.ctf_desired_team = (RANDOM_LONG2(1,100) <= 50) ? 1 : 2;
      }
   }
   pBot.ctf_role = 0; // 0=attacker, 1=defender (favor roaming/attacking over camping)
   if (pBot.ctf_desired_class == 0)
      pBot.ctf_desired_class = RANDOM_LONG2(1, 7);

   // use system wide timer for connection times
   // bot will stay 30-160 minutes
   pBot.stay_time = 60 * (double)RANDOM_FLOAT2(30, 160);
   // bot has been already here for 10%-50% of the total stay time
   pBot.connect_time = UTIL_GetSecs() - pBot.stay_time * (double)RANDOM_FLOAT2(0.2, 0.8);
}


//
void BotCreate( const char *skin, const char *name, int skill, int top_color, int bottom_color, int cfg_bot_index )
{
   char c_skin[BOT_SKIN_LEN];
   char c_name[BOT_NAME_LEN];
   qboolean got_skill_arg = FALSE;
   char c_topcolor[4], c_bottomcolor[4];

   // On CTF maps, use OP4 CTF character models (ctf_barney, ctf_gina, etc.) so the game
   // engine associates the model with the team properly after jointeam/selectchar.
   if (g_is_ctf_map && (skin == NULL || skin[0] == '\0'))
   {
      static int next_ctf_team = 1;
      int ctf_team = next_ctf_team;
      next_ctf_team = (next_ctf_team == 1) ? 2 : 1;

      if (ctf_team == 2)
         skin = "ctf_gina";   // Opposing Force
      else
         skin = "ctf_barney"; // Black Mesa
   }

   BotCreate_SelectSkin(skin, c_skin, sizeof(c_skin));

   if (!BotCreate_ValidateModelFile(c_skin))
      return;

   BotCreate_SelectName(name, c_skin, c_name, sizeof(c_name));

   BotCreate_ProcessSkillAndColors(skill, top_color, bottom_color, got_skill_arg,
      c_topcolor, sizeof(c_topcolor), c_bottomcolor, sizeof(c_bottomcolor));

   BotCreate_SanitizeNameAndTags(c_name, sizeof(c_name), skill, got_skill_arg);

   edict_t *BotEnt;
   int index = BotCreate_CreateFakeClient(c_name, c_skin, c_topcolor, c_bottomcolor,
      top_color, bottom_color, BotEnt);
   if (index < 0)
      return;

   BotCreate_InitializeState(index, BotEnt, c_skin, top_color, bottom_color, cfg_bot_index, skill);

   // Ensure at least one active bot is a follower (dedicated human escort/squad).
   {
      int followers = 0;
      int used_count = 0;
      for (int bi = 0; bi < 32; bi++)
      {
         if (!bots[bi].is_used)
            continue;
         used_count++;
         if (bots[bi].personality == PERSONALITY_FOLLOWER)
            followers++;
      }
      if (used_count > 0 && followers == 0)
         bots[index].personality = PERSONALITY_FOLLOWER;
   }

   UTIL_ConsolePrintf("jk_botti: bot \"%s\" personality: %s", c_name, BotPersonalityName(bots[index].personality));
}


//
void BotReplaceConnectionTime(const char * name, float * timeslot)
{
   for(int i = 0; i < 32; i++)
   {
      bot_t &pBot = bots[i];

      // find bot by name
      if(strcmp(pBot.name, name) != 0)
         continue;

      double current_time = UTIL_GetSecs();

      // check if stay time has been exceeded
      if(current_time - pBot.connect_time > pBot.stay_time || current_time - pBot.connect_time <= 0)
      {
         // use system wide timer for connection times
         // bot will stay 30-160 minutes
         pBot.stay_time = 60 * (double)RANDOM_FLOAT2(30, 160);
         // bot has been already here for 20%-80% of the total stay time
         pBot.connect_time = current_time - pBot.stay_time * (double)RANDOM_FLOAT2(0.2, 0.8);
      }

      *timeslot = (float)(current_time - pBot.connect_time);

      break;
   }
}


//
static int BotInFieldOfView(bot_t &pBot, const Vector & dest)
{
   // find angles from source to destination...
   Vector entity_angles = UTIL_VecToAngles( dest );

   // make yaw angle 0 to 360 degrees if negative...
   if (entity_angles.y < 0)
      entity_angles.y += 360;

   // get bot's current view angle...
   float view_angle = pBot.pEdict->v.v_angle.y;

   // make view angle 0 to 360 degrees if negative...
   if (view_angle < 0)
      view_angle += 360;

   // return the absolute value of angle to destination entity
   // zero degrees means straight ahead,  45 degrees to the left or
   // 45 degrees to the right is the limit of the normal view angle

   // rsm - START angle bug fix
   int angle = abs((int)view_angle - (int)entity_angles.y);

   if (angle > 180)
      angle = 360 - angle;

   return angle;
   // rsm - END
}


static qboolean BotEntityIsVisible( bot_t &pBot, const Vector & dest )
{
   TraceResult tr;

   // trace a line from bot's eyes to destination...
   UTIL_TraceLine( pBot.pEdict->v.origin + pBot.pEdict->v.view_ofs,
                   dest, ignore_monsters,
                   pBot.pEdict->v.pContainingEntity, &tr );

   // check if line of sight to object is not blocked (i.e. visible)
   if (tr.flFraction > 0.999999f)
      return TRUE;
   else
      return FALSE;
}


static qboolean BotFindItemCheckExpiry(bot_t &pBot)
{
   // forget about our item if it's been five seconds
   if (pBot.f_last_item_found > 0 && pBot.f_last_item_found + 5.0 < gpGlobals->time)
   {
      pBot.f_find_item = gpGlobals->time + 2.0;
      pBot.f_last_item_found = -1;
      pBot.pBotPickupItem = NULL;
   }

   // forget about item if it we picked it up
   if (pBot.pBotPickupItem && ((pBot.pBotPickupItem->v.effects & EF_NODRAW) ||
      !BotEntityIsVisible(pBot, UTIL_GetOriginWithExtent(pBot, pBot.pBotPickupItem))))
   {
      pBot.f_last_item_found = -1;
      pBot.pBotPickupItem = NULL;
   }

   // halt the rest of the function
   if (pBot.f_find_item > gpGlobals->time || pBot.pBotPickupItem)
      return TRUE;

   return FALSE;
}


static qboolean BotFindItemCheckFuncLadder(bot_t &pBot, edict_t *pent,
                                            Vector &entity_origin, const Vector &vecStart)
{
   edict_t *pEdict = pBot.pEdict;
   TraceResult tr;

   // force ladder origin to same z coordinate as bot since
   // the VecBModelOrigin is the center of the ladder.  For
   // LONG ladders, the center MAY be hundreds of units above
   // the bot.  Fake an origin at the same level as the bot...

   entity_origin.z = pEdict->v.origin.z;
   Vector vecEnd = entity_origin;

   // trace a line from bot's eyes to func_ladder entity...
   UTIL_TraceMove( vecStart, vecEnd, dont_ignore_monsters,
                   pEdict->v.pContainingEntity, &tr);

   // check if traced all the way up to the entity (didn't hit wall)
   if (tr.flFraction > 0.999999f)
   {
      // find distance to item for later use...
      float distance = (vecEnd - vecStart).Length( );

      // Recently used a ladder? avoid repeatedly fixating on the same ladder entity.
      if ((pBot.f_end_use_ladder_time + 5.0) < gpGlobals->time)
      {
         // if close to ladder...
         if (distance < 100)
         {
            // don't avoid walls for a while
            pBot.f_dont_avoid_wall_time = gpGlobals->time + 5.0;
         }
      }
   }

   // Never treat ladders as pickup items; waypoint navigation handles ladder use.
   return FALSE;
}


// Returns: 0=no match, 1=matched not usable, 2=can_pickup
static int BotFindItemCheckCharger(bot_t &pBot, edict_t *pent, const char *item_name,
                                    float distance, int angle_to_entity, qboolean is_health)
{
   edict_t *pEdict = pBot.pEdict;
   const char *charger_name = is_health ? "func_healthcharger" : "func_recharge";
   float stat = is_health ? pEdict->v.health : pEdict->v.armorvalue;
   float stat_max = is_health ? (float)VALVE_MAX_NORMAL_HEALTH : (float)VALVE_MAX_NORMAL_BATTERY;
   qboolean &b_use_station = is_health ? pBot.b_use_health_station : pBot.b_use_HEV_station;
   float &f_use_time = is_health ? pBot.f_use_health_time : pBot.f_use_HEV_time;

   if (strcmp(charger_name, item_name) != 0 || !(stat < stat_max) || pent->v.frame != 0)
   {
      // don't need or can't use this item...
      b_use_station = FALSE;
      return 0;
   }

   // check if flag not set...
   if (!b_use_station)
   {
      // check if close enough and facing it directly...
      if ((distance < PLAYER_SEARCH_RADIUS) &&
          (angle_to_entity <= 10))
      {
         b_use_station = TRUE;
         f_use_time = gpGlobals->time;
         pBot.v_use_target = UTIL_GetOriginWithExtent(pBot, pent);
      }

      // if close to station...
      if (distance < 100)
      {
         // don't avoid walls for a while
         pBot.f_dont_avoid_wall_time = gpGlobals->time + 5.0;
      }

      return 2;  // can_pickup
   }

   return 1;  // matched not usable
}


static qboolean BotFindItemCheckFuncButton(bot_t &pBot, edict_t *pent, const char *item_name,
                                            TraceResult &tr, float distance, int angle_to_entity)
{
   // check if entity is a button...
   if (!(FIsClassname(item_name, tr.pHit) && strcmp("func_button", item_name) == 0))
      return FALSE;

   // use the button about 100% of the time, if haven't
   // used a button in at least 5 seconds...
   if ((RANDOM_LONG2(1, 100) <= 100) &&
       ((pBot.f_use_button_time + 5) < gpGlobals->time))
   {
      // check if flag not set and facing it...
      if (!pBot.b_use_button)
      {
         // check if close enough and facing it directly...
         if ((distance < PLAYER_SEARCH_RADIUS) &&
             (angle_to_entity <= 10))
         {
            pBot.b_use_button = TRUE;
            pBot.b_lift_moving = FALSE;
            pBot.v_use_target = UTIL_GetOriginWithExtent(pBot, pent);
            pBot.f_use_button_time = gpGlobals->time;
         }

         // if close to button...
         if (distance < 100)
         {
            // don't avoid walls for a while
            pBot.f_dont_avoid_wall_time = gpGlobals->time + 5.0;
         }

         return TRUE;
      }

      return FALSE;
   }
   else
   {
      // don't need or can't use this item...
      pBot.b_use_button = FALSE;
      return FALSE;
   }
}


static qboolean BotFindItemCheckWeapon(bot_t &pBot, edict_t *pent, int itemflag)
{
   if (pent->v.effects & EF_NODRAW)
   {
      // someone owns this weapon or it hasn't respawned yet
      return FALSE;
   }

   edict_t *pEdict = pBot.pEdict;
   bot_weapon_select_t *pSelect = &weapon_select[0];

   // check if player has already
   int select_index = -1;
   qboolean found = FALSE;
   while(pSelect[++select_index].iId)
   {
      if((itemflag & pSelect[select_index].waypoint_flag) == 0)
         continue;

      found = TRUE;
      break;
   }

   if(found)
   {
      //does player have this weapon
      if(pEdict->v.weapons & (1u<<pSelect[select_index].iId))
      {
         // is ammo low?
         if(BotPrimaryAmmoLow(pBot, pSelect[select_index]) == AMMO_LOW)
         {
            return TRUE;
         }
      }
      else
      {
         // don't have this weapon, pick it up
         return TRUE;
      }
   }
   else
   {
      return TRUE;
   }

   return FALSE;
}


static qboolean BotFindItemCheckAmmo(bot_t &pBot, edict_t *pent, int itemflag)
{
   if (pent->v.effects & EF_NODRAW)
   {
      // someone owns this weapon or it hasn't respawned yet
      return FALSE;
   }

   bot_weapon_select_t *pSelect = &weapon_select[0];
   qboolean can_pickup = FALSE;

   // check if player is running out of this ammo on any weapon
   int select_index = -1;
   while(pSelect[++select_index].iId)
   {
      if(itemflag & pSelect[select_index].ammo1_waypoint_flag)
      {
         if(BotPrimaryAmmoLow(pBot, pSelect[select_index]) == AMMO_LOW)
            can_pickup = TRUE;
         else if(BotSecondaryAmmoLow(pBot, pSelect[select_index]) == AMMO_LOW)
            can_pickup = TRUE;
      }
      else if(itemflag & pSelect[select_index].ammo2_waypoint_flag)
      {
         if(BotPrimaryAmmoLow(pBot, pSelect[select_index]) == AMMO_LOW)
            can_pickup = TRUE;
         else if(BotSecondaryAmmoLow(pBot, pSelect[select_index]) == AMMO_LOW)
            can_pickup = TRUE;
      }

      if(can_pickup)
      {
         break;
      }
   }

   return can_pickup;
}


static void BotFindItemCheckTripmine(bot_t &pBot, edict_t *pent)
{
   edict_t *pEdict = pBot.pEdict;
   float distance = (pent->v.origin - pEdict->v.origin).Length( );

   if (pBot.b_see_tripmine)
   {
      // see if this tripmine is closer to bot...
      if (distance < (pBot.v_tripmine - pEdict->v.origin).Length())
      {
         pBot.tripmine_edict = pent;
         pBot.v_tripmine = pent->v.origin;
         pBot.b_shoot_tripmine = FALSE;

         // see if bot is far enough to shoot the tripmine...
         if (distance >= 375)
         {
            pBot.b_shoot_tripmine = TRUE;
         }
      }
   }
   else
   {
      pBot.b_see_tripmine = TRUE;
      pBot.tripmine_edict = pent;
      pBot.v_tripmine = pent->v.origin;
      pBot.b_shoot_tripmine = FALSE;

      // see if bot is far enough to shoot the tripmine...
      if (distance >= 375)  // 375 is damage radius
      {
         pBot.b_shoot_tripmine = TRUE;
      }
   }
}


static qboolean BotFindItem_ProcessFuncEntity(bot_t &pBot, edict_t *pent,
   const char *item_name, Vector &entity_origin, const Vector &vecStart)
{
   edict_t *pEdict = pBot.pEdict;
   Vector vecEnd = entity_origin;

   int angle_to_entity = BotInFieldOfView( pBot, vecEnd - vecStart );

   // check if entity is outside field of view (+/- 45 degrees)
   if (angle_to_entity > 45)
      return FALSE;  // skip this item if bot can't "see" it

   // check if entity is a ladder (ladders are a special case)
   // DON'T search for ladders if there are waypoints in this level...
   if ((strcmp("func_ladder", item_name) == 0) && (num_waypoints == 0))
   {
      return BotFindItemCheckFuncLadder(pBot, pent, entity_origin, vecStart);
   }
   else
   {
      // trace a line from bot's eyes to func_ entity...
      TraceResult tr;
      UTIL_TraceMove( vecStart, vecEnd, dont_ignore_monsters,
                      pEdict->v.pContainingEntity, &tr);

      // find distance to item for later use...
      float distance = (vecEnd - vecStart).Length( );

      int charger_result = BotFindItemCheckCharger(pBot, pent, item_name, distance, angle_to_entity, TRUE);
      if (charger_result == 2)
      {
         return TRUE;
      }
      else
      {
         charger_result = BotFindItemCheckCharger(pBot, pent, item_name, distance, angle_to_entity, FALSE);
         if (charger_result == 2)
         {
            return TRUE;
         }
         else if (charger_result == 0)
         {
            return BotFindItemCheckFuncButton(pBot, pent, item_name, tr, distance, angle_to_entity);
         }
      }
   }

   return FALSE;
}


static void BotFindItem_CheckSpecialEntity(bot_t &pBot, edict_t *pent,
   const char *item_name)
{
   // check if entity is the spot from RPG laser
   if (strcmp("laser_spot", item_name) == 0)
   {
   }

   // check if entity is an armed tripmine
   else if (strcmp("monster_tripmine", item_name) == 0)
   {
      BotFindItemCheckTripmine(pBot, pent);
   }

   // check if entity is an armed satchel charge
   else if (strcmp("monster_satchel", item_name) == 0)
   {
   }

   // check if entity is a snark (squeak grenade)
   else if (strcmp("monster_snark", item_name) == 0)
   {
   }

   // check if entity is a penguin (OP4 snark reskin)
   else if (strcmp("monster_penguin", item_name) == 0)
   {
   }
}


static qboolean BotFindItem_CheckHealthArmorItems(bot_t &pBot, edict_t *pent,
   edict_t *pEdict, const char *item_name)
{
   // pick up longjump
   if (strcmp("item_longjump", item_name) == 0)
   {
      if (pent->v.effects & EF_NODRAW)
      {
         // someone owns this weapon or it hasn't respawned yet
         return FALSE;
      }

      // check if the bot can use this item...
      if (!pBot.b_longjump && skill_settings[pBot.bot_skill].can_longjump)
      {
         return TRUE;
      }
   }

   // check if entity is a battery...
   else if (strcmp("item_battery", item_name) == 0)
   {
      // check if the item is not visible (i.e. has not respawned)
      if (pent->v.effects & EF_NODRAW)
         return FALSE;

      // check if the bot can use this item...
      if (pEdict->v.armorvalue < VALVE_MAX_NORMAL_BATTERY)
      {
         return TRUE;
      }
   }

   // check if entity is a healthkit...
   else if (strcmp("item_healthkit", item_name) == 0)
   {
      // check if the item is not visible (i.e. has not respawned)
      if (pent->v.effects & EF_NODRAW)
         return FALSE;

      // check if the bot can use this item...
      if (pEdict->v.health < VALVE_MAX_NORMAL_HEALTH)
      {
         return TRUE;
      }
   }

   // check if entity is a packed up weapons box...
   else if (strcmp("weaponbox", item_name) == 0)
   {
      return TRUE;
   }

   return FALSE;
}


static void BotFindItem_SetPickupTarget(bot_t &pBot, edict_t *pPickupEntity,
   const Vector &pickup_origin)
{
   edict_t *pEdict = pBot.pEdict;

   // let's head off toward that item...
   Vector v_item = pickup_origin - pEdict->v.origin;

   Vector bot_angles = UTIL_VecToAngles( v_item );

   pEdict->v.ideal_yaw = bot_angles.y;

   BotFixIdealYaw(pEdict);

   pBot.pBotPickupItem = pPickupEntity;  // save the item bot is trying to get
}


static void BotFindItem( bot_t &pBot )
{
   edict_t *pent = NULL;
   edict_t *pPickupEntity = NULL;
   Vector pickup_origin;
   Vector entity_origin;
   float radius = 500;
   qboolean can_pickup;
   float min_distance;
   char item_name[40];
   Vector vecStart;
   Vector vecEnd;
   int itemflag;
   edict_t *pEdict = pBot.pEdict;

   if (BotFindItemCheckExpiry(pBot))
      return;

   // try find again after 0.1sec
   pBot.f_find_item = gpGlobals->time + 0.1;

   // use a smaller search radius when waypoints are available
   if ((num_waypoints > 0) && (pBot.curr_waypoint_index != -1))
      radius = 320.0;
   else
      radius = 520.0;

   min_distance = radius + 1.0;

   while ((pent = UTIL_FindEntityInSphere( pent, pEdict->v.origin, radius )) != NULL)
   {
      can_pickup = FALSE;  // assume can't use it until known otherwise

      safe_strcopy(item_name, sizeof(item_name), STRING(pent->v.classname));

      // see if this is a "func_" type of entity (func_button, etc.)...
      if (strncmp("func_", item_name, 5) == 0)
      {
         // BModels have 0,0,0 for origin so must use VecBModelOrigin...
         entity_origin = VecBModelOrigin(pent);

         vecStart = pEdict->v.origin + pEdict->v.view_ofs;

         can_pickup = BotFindItem_ProcessFuncEntity(pBot, pent, item_name, entity_origin, vecStart);
      }
      else  // everything else...
      {
         entity_origin = pent->v.origin;

         vecStart = pEdict->v.origin + pEdict->v.view_ofs;
         vecEnd = entity_origin;

         // find angles from bot origin to entity...
         int angle_to_entity = BotInFieldOfView( pBot, vecEnd - vecStart );

         // check if entity is outside field of view (+/- 45 degrees)
         if (angle_to_entity > 45)
            continue;  // skip this item if bot can't "see" it

         // check if line of sight to object is not blocked (i.e. visible)
         if (BotEntityIsVisible( pBot, vecEnd ))
         {
            // check if entity is a weapon...
            if ((itemflag = GetWeaponItemFlag(item_name)) != 0)
            {
               can_pickup = BotFindItemCheckWeapon(pBot, pent, itemflag);
            }

            // pick up ammo
            else if ((itemflag = GetAmmoItemFlag(item_name)) != 0)
            {
               can_pickup = BotFindItemCheckAmmo(pBot, pent, itemflag);
            }

            else
            {
               can_pickup = BotFindItem_CheckHealthArmorItems(pBot, pent, pEdict, item_name);

               if (!can_pickup)
                  BotFindItem_CheckSpecialEntity(pBot, pent, item_name);
            }

         }  // end if object is visible
      }  // end else not "func_" entity

      if (can_pickup) // if the bot found something it can pickup...
      {
         float distance = (entity_origin - pEdict->v.origin).Length( );

         // see if it's the closest item so far...
         if (distance < min_distance)
         {
            min_distance = distance;        // update the minimum distance
            pPickupEntity = pent;        // remember this entity
            pickup_origin = entity_origin;  // remember location of entity
         }
      }
   }  // end while loop

   if (pPickupEntity != NULL)
   {
      BotFindItem_SetPickupTarget(pBot, pPickupEntity, pickup_origin);
   }
}


static qboolean BotLookForGrenades( bot_t &pBot )
{
   static const char * grenade_names[] = {
      "grenade", "monster_satchel", /*"monster_snark",*/ "rpg_rocket", "hvr_rocket",
      NULL,
   };

   // not run in corners when have enemy
   if(pBot.pBotEnemy)
      return(FALSE);

   edict_t *pent;
   Vector entity_origin;
   float radius = 500;
   edict_t *pEdict = pBot.pEdict;

   pent = NULL;
   while ((pent = UTIL_FindEntityInSphere( pent, pEdict->v.origin, radius )) != NULL)
   {
      entity_origin = UTIL_GetOriginWithExtent(pBot, pent);

      if (FInViewCone( entity_origin, pEdict ) && FVisible( entity_origin, pEdict, pent ))
      {
         const char ** p_grna = grenade_names;

         while(*p_grna) {
            if (FIsClassname(*p_grna, pent))
               return TRUE;
            p_grna++;
         }
      }
   }

   return FALSE;  // no grenades were found
}


static void HandleWallOnLeft( bot_t &pBot )
{
   edict_t *pEdict = pBot.pEdict;

   // if there was a wall on the left over 1/2 a second ago then
   // 20% of the time randomly turn between 45 and 60 degrees

   if ((pBot.f_wall_on_left != 0) &&
       (pBot.f_wall_on_left <= gpGlobals->time - 0.5) &&
       (RANDOM_LONG2(1, 100) <= 20))
   {
      pEdict->v.ideal_yaw += RANDOM_LONG2(45, 60);

      BotFixIdealYaw(pEdict);

      //pBot.f_move_speed /= 3;  // move slowly while turning
      pBot.f_dont_avoid_wall_time = gpGlobals->time + 1.0;
   }

   pBot.f_wall_on_left = 0;  // reset wall detect time
}


static void HandleWallOnRight( bot_t &pBot )
{
   edict_t *pEdict = pBot.pEdict;

   // if there was a wall on the right over 1/2 a second ago then
   // 20% of the time randomly turn between 45 and 60 degrees

   if ((pBot.f_wall_on_right != 0) &&
       (pBot.f_wall_on_right <= gpGlobals->time - 0.5) &&
       (RANDOM_LONG2(1, 100) <= 20))
   {
      pEdict->v.ideal_yaw -= RANDOM_LONG2(45, 60);

      BotFixIdealYaw(pEdict);

      //pBot.f_move_speed /= 3;  // move slowly while turning
      pBot.f_dont_avoid_wall_time = gpGlobals->time + 1.0;
   }

   pBot.f_wall_on_right = 0;  // reset wall detect time
}


//
static qboolean BotCheckLogoSpraying_TraceWallDirection(edict_t *pEdict, const Vector &v_src, const Vector &v_direction, float distance)
{
   TraceResult tr;
   Vector v_dest = v_src + v_direction * distance;

   UTIL_TraceMove( v_src, v_dest, dont_ignore_monsters,
                   pEdict->v.pContainingEntity, &tr);

   if (tr.flFraction < 1.0f)
   {
      Vector bot_angles = UTIL_VecToAngles(v_dest - v_src);

      pEdict->v.ideal_yaw = bot_angles.y;

      BotFixIdealYaw(pEdict);

      pEdict->v.idealpitch = RANDOM_FLOAT2(0.0, 30.0) - 15.0;

      return TRUE;
   }

   return FALSE;
}


static void BotCheckLogoSpraying_ExecuteSpray(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;
   TraceResult tr;

   // is there a wall close to us?

   Vector v_src = pEdict->v.origin + pEdict->v.view_ofs;
   Vector v_dest = v_src + UTIL_AnglesToForward(pEdict->v.v_angle) * 80;

   UTIL_TraceMove( v_src, v_dest, dont_ignore_monsters,
                   pEdict->v.pContainingEntity, &tr);

   if (tr.flFraction < 1.0f)
   {
      BotSprayLogo(pBot);

      pBot.b_spray_logo = FALSE;

      pEdict->v.idealpitch = 0.0f;
   }
}


static void BotCheckLogoSpraying(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // took too long trying to spray logo?...
   if ((pBot.b_spray_logo) &&
       ((pBot.f_spray_logo_time + 3.0) < gpGlobals->time))
   {
      pBot.b_spray_logo = FALSE;
      pEdict->v.idealpitch = 0.0f;
   }

   if (pBot.b_spray_logo)  // trying to spray a logo?
   {
      Vector v_src, v_dest, angle;
      TraceResult tr;

      // find the nearest wall to spray logo on (or floor)...

      angle = pEdict->v.v_angle;
      angle.x = 0;  // pitch is level horizontally

      v_src = pEdict->v.origin + pEdict->v.view_ofs;
      v_dest = v_src + UTIL_AnglesToForward(angle) * 100;

      UTIL_TraceMove( v_src, v_dest, dont_ignore_monsters,
                      pEdict->v.pContainingEntity, &tr);

      if (tr.flFraction < 1.0f)
      {
         // already facing the correct yaw, just set pitch...
         pEdict->v.idealpitch = RANDOM_FLOAT2(0.0, 30.0) - 15.0;
      }
      else if (!BotCheckLogoSpraying_TraceWallDirection(pEdict, v_src, gpGlobals->v_right, 100))  // to the right
      {
         if (!BotCheckLogoSpraying_TraceWallDirection(pEdict, v_src, gpGlobals->v_right * -1, 100))  // to the left
         {
            if (!BotCheckLogoSpraying_TraceWallDirection(pEdict, v_src, gpGlobals->v_forward * -1, 100))  // behind
            {
               // on the ground...

               angle = pEdict->v.v_angle;
               angle.x = 85.0f;  // 85 degrees is downward

               v_src = pEdict->v.origin + pEdict->v.view_ofs;
               v_dest = v_src + UTIL_AnglesToForward(angle) * 80;

               UTIL_TraceMove( v_src, v_dest, dont_ignore_monsters,
                               pEdict->v.pContainingEntity, &tr);

               if (tr.flFraction < 1.0f)
               {
                  // set the pitch...

                  pEdict->v.idealpitch = 85.0f;

                  BotFixIdealPitch(pEdict);
               }
            }
         }
      }

      pBot.f_dont_avoid_wall_time = gpGlobals->time + 5.0;

      BotCheckLogoSpraying_ExecuteSpray(pBot);
   }

   if (!pBot.b_in_water &&   // is bot NOT under water?
       !pBot.b_spray_logo) // AND not trying to spray a logo
   {
      // reset pitch to 0 (level horizontally)
      pEdict->v.idealpitch = 0;
      pEdict->v.v_angle.x = 0;
   }
}


static void BotWanderHandleStation(bot_t &pBot, qboolean &b_use_station, float f_use_time)
{
   edict_t *pEdict = pBot.pEdict;

   if ((f_use_time + 10.0) > gpGlobals->time)
   {
      pBot.f_move_speed = 0;  // don't move while using station

      // block strafing before using station
      pBot.f_strafe_time = gpGlobals->time + 1.0f;
      pBot.f_strafe_direction = 0.0f;

      // aim at the button..
      Vector v_target = pBot.v_use_target - GetGunPosition( pEdict );
      Vector target_angle = UTIL_VecToAngles(v_target);

      pEdict->v.idealpitch = UTIL_WrapAngle(target_angle.x);
      pEdict->v.ideal_yaw = UTIL_WrapAngle(target_angle.y);

      pBot.f_move_speed = pBot.f_max_speed;

      pEdict->v.button = IN_USE;
   }
   else
   {
      // bot is stuck trying to "use" a station...

      b_use_station = FALSE;

      // don't look for items for a while since the bot
      // could be stuck trying to get to an item
      pBot.f_find_item = gpGlobals->time + 0.5;
   }
}


static void BotWanderCheckWalls(bot_t &pBot, float &moved_distance)
{
   edict_t *pEdict = pBot.pEdict;
   TraceResult tr;

   // check if we should be avoiding walls
   if (pBot.f_dont_avoid_wall_time <= gpGlobals->time)
   {
      // let's just randomly wander around
      if (BotStuckInCorner( pBot ))
      {
         pEdict->v.ideal_yaw += 180;  // turn 180 degrees

         BotFixIdealYaw(pEdict);

         pBot.f_move_speed /= 3;  // move slowly while turning
         pBot.b_not_maxspeed = TRUE;

         pBot.f_dont_avoid_wall_time = gpGlobals->time + 1.0;

         moved_distance = 2.0;  // dont use bot stuck code
      }
      else
      {
         Vector v_forward = UTIL_AnglesToForward(pEdict->v.v_angle);

         if(RANDOM_LONG2(0,1))
         {
            // check if there is a wall on the left first...
            if (BotCheckWallOnLeft( pBot ) || BotEdgeLeft(pBot, v_forward))
            {
               HandleWallOnLeft(pBot);
            }
            else if (BotCheckWallOnRight( pBot ) || BotEdgeRight(pBot, v_forward))
            {
               HandleWallOnRight(pBot);
            }
         }
         else
         {
            // check if there is a wall on the right first...
            if (BotCheckWallOnRight( pBot ) || BotEdgeRight(pBot, v_forward))
            {
               HandleWallOnRight(pBot);
            }
            else if (BotCheckWallOnLeft( pBot ) || BotEdgeLeft(pBot, v_forward))
            {
               HandleWallOnLeft(pBot);
            }
         }
      }
   }

   // check if bot is about to hit a wall.  TraceResult gets returned
   if ((pBot.f_dont_avoid_wall_time <= gpGlobals->time) &&
       BotCantMoveForward( pBot, &tr ))
   {
      // ADD LATER
      // need to check if bot can jump up or duck under here...
      // ADD LATER

      BotTurnAtWall( pBot, &tr, TRUE );
   }
}


static void BotWanderHandleStuck(bot_t &pBot, float moved_distance)
{
   edict_t *pEdict = pBot.pEdict;

   // check if the bot hasn't moved much since the last location
   // and IS UNDERWATER
   if ((moved_distance <= 1.0f) && (pBot.f_prev_speed >= 1.0f) && pBot.b_in_water)
   {
      // the bot must be stuck!

      pBot.f_dont_avoid_wall_time = gpGlobals->time + 1.0;
      pBot.f_look_for_waypoint_time = gpGlobals->time + 1.0;

      // try duck
      pEdict->v.button |= IN_DUCK;  // duck down and move forward
   }
   // check if the bot hasn't moved much since the last location
   // (and NOT on a ladder since ladder stuck handled elsewhere)
   else if ((moved_distance <= 1.0f) && (pBot.f_prev_speed >= 1.0f) && !pBot.b_on_ladder)
   {
      qboolean bCrouchJump = FALSE;

      // the bot must be stuck!
      if (pBot.trace_last_stuck_wpt != pBot.curr_waypoint_index)
      {
         BotTrace(pBot, "stuck: wpt=%d goal=%d", pBot.curr_waypoint_index, pBot.waypoint_goal);
         pBot.trace_last_stuck_wpt = pBot.curr_waypoint_index;
      }

      pBot.f_dont_avoid_wall_time = gpGlobals->time + 1.0;
      pBot.f_look_for_waypoint_time = gpGlobals->time + 1.0;

      // If stuck during direct hone-in (flag carry/follow), clear direct move so we
      // can recover via waypoint nav or random turn instead of pushing the wall forever
      if (pBot.b_direct_move)
      {
         pBot.b_direct_move = FALSE;
         pBot.waypoint_goal = -1;
         pBot.wpt_goal_type = WPT_GOAL_NONE;
      }

      // Bot is going nowhere: drop a waypoint right here so the nav graph has a
      // node at this spot and the bot can find its way out next time round.
      // (this is the "auto waypoint while walking" behaviour - without it a bot
      //  that is stuck in a corner stays stuck forever)
      {
         qboolean near_wp = FALSE;
         for (int i = 0; i < num_waypoints; i++)
         {
            if (waypoints[i].flags & W_FL_DELETED) continue;
            if ((waypoints[i].origin - pEdict->v.origin).Length() < 150.0f)
            {
               near_wp = TRUE;
               break;
            }
         }
         if (!near_wp)
         {
            WaypointAddAt(pEdict);
            BotTrace(pBot, "stuck: added waypoint here to escape");
         }
      }

      // Flag carrier stuck: try backing up and strafing to get unstuck
      if (pBot.wpt_goal_type == WPT_GOAL_FLAG_GOAL || pBot.b_was_carrying_enemy_flag)
      {
         pBot.f_ctf_stuck_time = gpGlobals->time;
         // Back up for 0.5 seconds
         pBot.f_move_speed = -pBot.f_max_speed * 0.5f;
         pBot.b_not_maxspeed = TRUE;
         pBot.f_strafe_direction = (RANDOM_LONG2(0,1) ? 1.0f : -1.0f);
         pBot.f_strafe_time = gpGlobals->time + 0.5f;
         return;
      }

      // Low obstacle (ladder base, crate, small ledge) right in front? Hop it.
      // The sensors tell us whether the blocker is low enough to step over.
      if ((pBot.f_jump_time + 1.0) <= gpGlobals->time &&
          pBot.sensor_fwd < 100.0f && pBot.sensor_low[0])
      {
         pBot.f_jump_time = gpGlobals->time;
         pEdict->v.button |= IN_JUMP;   // hop over it
         pBot.f_move_speed = pBot.f_max_speed;
         pBot.b_not_maxspeed = FALSE;
      }
      else if (BotCanJumpUp( pBot, &bCrouchJump ))  // can the bot jump onto something?
      {
         if ((pBot.f_jump_time + 2.0) <= gpGlobals->time)
         {
            pBot.f_jump_time = gpGlobals->time;
            pEdict->v.button |= IN_JUMP;  // jump up and move forward

            if (bCrouchJump)
               pEdict->v.button |= IN_DUCK;  // also need to duck
         }
         else
         {
            // bot already tried jumping less than two seconds ago, just turn
            BotRandomTurn(pBot);
         }
      }
      else if (BotCanDuckUnder( pBot ))  // can the bot duck under something?
      {
         pEdict->v.button |= IN_DUCK;  // duck down and move forward
      }
      else
      {
         BotRandomTurn(pBot);

         // is the bot trying to get to an item?...
         if (pBot.pBotPickupItem != NULL)
         {
            // don't look for items for a while since the bot
            // could be stuck trying to get to an item
            pBot.f_find_item = gpGlobals->time + 0.5;
         }
      }
   }
}


static void BotWanderFreeRoam(bot_t &pBot, float moved_distance)
{
   edict_t *pEdict = pBot.pEdict;

   if (pBot.b_in_water)  // check if the bot is underwater...
   {
      BotUnderWater( pBot );
   }

   qboolean found_waypoint = FALSE;
   pBot.b_direct_move = FALSE;

   // Remember follow state across goal selection in case combat redirects.
   qboolean was_following = pBot.b_following;

   // Follow/CTF goal selection takes priority over random waypoint wandering.
   // On CTF maps: CTF flag objectives. On all maps: follow mode. On DM maps: item scavenging (health/armor/ammo).
   if (g_is_ctf_map || pBot.b_following)
   {
      // BotFindWaypointGoal sets waypoint_goal (for waypoint nav) OR
      // b_direct_move/v_direct_move_goal (for direct hone-in fallback).
      BotFindWaypointGoal(pBot);

      // If we were following and goal selection didn't clear us, preserve follow.
      if (was_following && !pBot.b_following)
         pBot.b_following = TRUE;
   }
   else if (!g_is_ctf_map && !pBot.b_following)
   {
      // Regular DM: item scavenging goals via waypoints (health, armor, ammo, weapons)
      int item_index = -1;
      int item_goal_type = 0;
      float item_mindist = WAYPOINT_UNREACHABLE;

      edict_t *pTrackSoundEdict = NULL;

      if (!pBot.b_low_health && pBot.b_has_enough_ammo_for_good_weapon
          && !pBot.b_only_has_weak_weapons)
      {
         BotFindWaypointGoalTrackSound(pBot, pTrackSoundEdict, item_index, item_mindist, item_goal_type);
      }

      if (item_index == -1)
      {
         BotFindWaypointGoalSearchHealthArmor(pBot, item_index, item_mindist, item_goal_type);
      }

      if (item_index == -1)
      {
         BotFindWaypointGoalSearchWeaponAmmo(pBot, item_index, item_mindist, item_goal_type);
      }

      if (item_index != -1)
      {
         pBot.wpt_goal_type = item_goal_type;
         pBot.waypoint_goal = item_index;
         pBot.b_direct_move = FALSE;
         BotTrace(pBot, "dm item goal: %s wpt=%d", BotTraceGoalTypeName(item_goal_type), item_index);
      }
   }

   // If a waypoint goal was set (CTF flag, DM item, or random location), use waypoint nav.
   if (pBot.waypoint_goal != -1)
   {
      if ((pBot.pBotPickupItem == NULL) &&
          (pBot.f_look_for_waypoint_time <= gpGlobals->time) &&
          (num_waypoints != 0))
      {
         found_waypoint = BotHeadTowardWaypoint(pBot);
      }
   }
   // Else if a direct hone-in goal was set (no waypoint path available), use direct movement.
   else if (pBot.b_direct_move)
   {
      // go straight to direct hone-in logic below
   }
   // Else random waypoint wandering.
   else if ((pBot.pBotPickupItem == NULL) &&
            (pBot.f_look_for_waypoint_time <= gpGlobals->time) &&
            (num_waypoints != 0))
   {
      found_waypoint = BotHeadTowardWaypoint(pBot);
   }

   // check if the bot is on a ladder...
   if (pBot.b_on_ladder)
   {
      // check if bot JUST got on the ladder...
      if ((pBot.f_end_use_ladder_time + 1.0) < gpGlobals->time)
      {
         BotTrace(pBot, "ladder: enter wpt=%d p=%.0f,%.0f,%.0f",
            pBot.curr_waypoint_index,
            pBot.pEdict->v.origin.x, pBot.pEdict->v.origin.y, pBot.pEdict->v.origin.z);
         pBot.f_start_use_ladder_time = gpGlobals->time;
      }

      // go handle the ladder movement
      BotOnLadder( pBot, moved_distance );

      pBot.f_dont_avoid_wall_time = gpGlobals->time + 2.0;
      pBot.f_end_use_ladder_time = gpGlobals->time;
   }
   else
   {
      // check if the bot JUST got off the ladder...
      if ((pBot.f_end_use_ladder_time + 1.0) > gpGlobals->time)
      {
         if (pBot.ladder_dir != LADDER_UNKNOWN)
            BotTrace(pBot, "ladder: leave wpt=%d p=%.0f,%.0f,%.0f",
               pBot.curr_waypoint_index,
               pBot.pEdict->v.origin.x, pBot.pEdict->v.origin.y, pBot.pEdict->v.origin.z);
         pBot.ladder_dir = LADDER_UNKNOWN;
      }
   }

   // Direct hone-in for follow/CTF: ensure fast pursuit even if waypoint nav is stuck
   qboolean prefer_direct = FALSE;
   if (pBot.b_direct_move)
   {
      prefer_direct = pBot.b_following ||
         (pBot.wpt_goal_type >= WPT_GOAL_FLAG && pBot.wpt_goal_type <= WPT_GOAL_FLAG_DEFEND) ||
         (pBot.wpt_goal_type == WPT_GOAL_LOCATION);
   }

   // IMPORTANT: when waypoint navigation is working we must NOT override ideal_yaw.
   // Forcing the heading at the target every frame makes bots walk straight into
   // walls/corners instead of following the route. Direct movement is only a
   // fallback for when there is no usable waypoint route.
   if (prefer_direct && found_waypoint)
   {
      // waypoint nav is in charge of steering - only make sure we keep moving
      if (pBot.wpt_goal_type == WPT_GOAL_FLAG_GOAL ||
          pBot.wpt_goal_type == WPT_GOAL_FLAG ||
          pBot.wpt_goal_type == WPT_GOAL_FLAG_RETURN)
      {
         pBot.f_move_speed = pBot.f_max_speed;
         pBot.b_not_maxspeed = FALSE;
         pBot.f_pause_time = 0.0f;
      }
      else if (pBot.b_following)
      {
         pBot.f_move_speed = pBot.f_max_speed;
         pBot.b_not_maxspeed = FALSE;
         pBot.f_pause_time = 0.0f;
      }
   }
   else if (prefer_direct)
   {
      Vector to = pBot.v_direct_move_goal - pBot.pEdict->v.origin;
      to.z = 0;
      float dist = to.Length();

      qboolean have_enemy_flag = (pBot.wpt_goal_type == WPT_GOAL_FLAG_GOAL);   // carrying enemy flag home
      qboolean going_for_enemy_flag = (pBot.wpt_goal_type == WPT_GOAL_FLAG);   // enemy flag available
      qboolean returning_own_flag = (pBot.wpt_goal_type == WPT_GOAL_FLAG_RETURN); // return dropped own flag

      // Can we actually SEE the target? If not, a straight-line dash would just
      // wedge the bot in a wall or against a ramp - let the waypoint route work.
      // Close by we always try, so the bot can step onto/onto the flag itself.
      qboolean target_visible = TRUE;
      if (dist > 250.0f)
      {
         TraceResult tr;
         Vector v_src = pEdict->v.origin + pEdict->v.view_ofs;
         Vector v_dst = pBot.v_direct_move_goal + Vector(0, 0, 16);
         UTIL_TraceLine(v_src, v_dst, dont_ignore_monsters, pEdict->v.pContainingEntity, &tr);
         if (tr.flFraction < 1.0f)
            target_visible = FALSE;
      }

      qboolean wall_blocked = FALSE;

      if (target_visible)
      {
         // Wall blocking: don't keep forcing ideal_yaw at the target (that makes
         // bots push into walls forever) - turn along the wall and slide past it.
         qboolean cornered = FALSE;
         {
            TraceResult tr;
            if (BotCantMoveForward(pBot, &tr))
            {
               wall_blocked = TRUE;
               pBot.f_direct_move_block_time = gpGlobals->time;

               // Corner check: also blocked when trying to turn left or right?
               TraceResult tr2;
               Vector v_src = pEdict->v.origin + pEdict->v.view_ofs;
               Vector v_fwd = UTIL_AnglesToForward(pEdict->v.v_angle);
               Vector v_right = UTIL_AnglesToRight(pEdict->v.v_angle);
               Vector v_left = v_src - v_right * 60.0f;
               Vector v_left_end = v_left + v_fwd * 60.0f;
               UTIL_TraceMove(v_left, v_left_end, dont_ignore_monsters, pEdict->v.pContainingEntity, &tr2);
               if (tr2.flFraction < 1.0f)
               {
                  Vector v_right_start = v_src + v_right * 60.0f;
                  Vector v_right_end = v_right_start + v_fwd * 60.0f;
                  UTIL_TraceMove(v_right_start, v_right_end, dont_ignore_monsters, pEdict->v.pContainingEntity, &tr2);
                  if (tr2.flFraction < 1.0f)
                     cornered = TRUE; // blocked on both sides = corner
               }
            }
         }

         if (wall_blocked)
         {
            if (cornered || pBot.sensor_trapped)
            {
               // Boxed in: back out and turn towards the most open direction
               float best = 0.0f;
               int best_ray = -1;
               for (int ri = 0; ri < BOT_SENSOR_RAYS; ri++)
               {
                  if (pBot.sensor_dist[ri] > best)
                  {
                     best = pBot.sensor_dist[ri];
                     best_ray = ri;
                  }
               }
               if (best_ray >= 0)
               {
                  // steer towards the most open ray (ray 0 is straight ahead)
                  float rel = (360.0f / BOT_SENSOR_RAYS) * best_ray;
                  pEdict->v.ideal_yaw += rel;
                  BotFixIdealYaw(pEdict);
               }
               pBot.f_move_speed = -pBot.f_max_speed * 0.7f;
               pBot.b_not_maxspeed = TRUE;
               pBot.f_strafe_direction = 0.0f;
               pBot.f_pause_time = 0.0f;
               pBot.f_dont_avoid_wall_time = gpGlobals->time + 0.5f;
               // forget current direct goal so we re-evaluate path next frame
               pBot.b_direct_move = FALSE;
            }
            else
            {
               // Low obstacle (step/ledge) we can hop over? Then jump instead of sliding.
               qboolean low_step = FALSE;
               {
                  TraceResult tr_low, tr_high;
                  Vector v_src = pEdict->v.origin;
                  Vector v_fwd = UTIL_AnglesToForward(pEdict->v.v_angle);
                  UTIL_TraceMove(v_src, v_src + v_fwd * 40, dont_ignore_monsters, pEdict->v.pContainingEntity, &tr_low);
                  UTIL_TraceMove(v_src + Vector(0,0,40), v_src + v_fwd * 40 + Vector(0,0,40), dont_ignore_monsters, pEdict->v.pContainingEntity, &tr_high);
                  if (tr_low.flFraction < 1.0f && tr_high.flFraction >= 1.0f)
                     low_step = TRUE;
               }

               if (low_step && (pBot.f_jump_time + 1.0) <= gpGlobals->time)
               {
                  pBot.f_jump_time = gpGlobals->time;
                  pEdict->v.button |= IN_JUMP;
                  pBot.f_move_speed = pBot.f_max_speed;
                  pBot.b_not_maxspeed = FALSE;
                  pBot.f_pause_time = 0.0f;
               }
               else
               {
                  // Use the sensor picture: head towards whichever side is more
                  // open, so the choice matches what the bot actually sees.
                  if (pBot.sensor_left > pBot.sensor_right + 30.0f)
                  {
                     pBot.pEdict->v.ideal_yaw += 35.0f;
                     BotFixIdealYaw(pBot.pEdict);
                     pBot.f_strafe_direction = 1.0f;
                  }
                  else if (pBot.sensor_right > pBot.sensor_left + 30.0f)
                  {
                     pBot.pEdict->v.ideal_yaw -= 35.0f;
                     BotFixIdealYaw(pBot.pEdict);
                     pBot.f_strafe_direction = -1.0f;
                  }
                  else
                  {
                     TraceResult tr;
                     if (BotCantMoveForward(pBot, &tr))
                        BotTurnAtWall(pBot, &tr, TRUE);
                     pBot.f_strafe_direction = (RANDOM_LONG2(0,1) ? 1.0f : -1.0f);
                  }
                  pBot.f_strafe_time = gpGlobals->time + 0.3f;
                  pBot.f_move_speed = pBot.f_max_speed * 0.6f;
                  pBot.b_not_maxspeed = TRUE;
                  pBot.f_pause_time = 0.0f;
                  pBot.f_dont_avoid_wall_time = gpGlobals->time + 0.3f;
               }
            }
         }
         else
         {
            Vector ang = UTIL_VecToAngles(pBot.v_direct_move_goal - pBot.pEdict->v.origin);
            pBot.pEdict->v.ideal_yaw = ang.y;
            BotFixIdealYaw(pBot.pEdict);
         }
      }
      else
      {
         // No line of sight: do not push straight at the target. Move carefully
         // and let the waypoint route (or wall avoidance) find a way around.
         pBot.f_move_speed = pBot.f_max_speed * 0.5f;
         pBot.b_not_maxspeed = TRUE;
         pBot.f_pause_time = 0.0f;
      }

      // final approach onto a flag: beeline in so we touch/pick up/cap the flag
      // instead of orbiting it.
      if (dist < 180.0f && (going_for_enemy_flag || returning_own_flag || have_enemy_flag))
      {
         pBot.f_move_speed = pBot.f_max_speed;
         pBot.b_not_maxspeed = FALSE;
         pBot.f_strafe_direction = 0.0f;
         pBot.f_pause_time = 0.0f;
         if (target_visible)
         {
            Vector ang = UTIL_VecToAngles(pBot.v_direct_move_goal - pBot.pEdict->v.origin);
            pBot.pEdict->v.ideal_yaw = ang.y;
            BotFixIdealYaw(pBot.pEdict);
         }
         // don't let wall-avoidance logic turn this into a whirlpool around the flag
         wall_blocked = FALSE;
      }
      else if (dist > 80.0f)
      {
         // steer directly toward target for responsive follow/flag running
         if (!wall_blocked && target_visible)
         {
            pBot.f_move_speed = pBot.f_max_speed;
            pBot.b_not_maxspeed = FALSE;
            pBot.f_strafe_direction = 0.0f;
            pBot.f_strafe_time = gpGlobals->time + 0.2f;
         }
         pBot.f_pause_time = 0.0f; // don't freeze while following/objectives
      }
      else if (pBot.b_following)
      {
         // close to follow target: slow down but keep tracking (don't freeze)
         pBot.f_move_speed = 60.0f;
         pBot.b_not_maxspeed = TRUE;
         pBot.f_strafe_direction = 0.0f;
         pBot.f_pause_time = 0.0f;
      }
      else if (have_enemy_flag || going_for_enemy_flag || returning_own_flag)
      {
         // CTF flag: be THIRSTY for it like armor/health. Run full speed right
         // into it so the engine registers touch/pickup/return. Don't slow down or stop.
         pBot.f_move_speed = pBot.f_max_speed;
         pBot.b_not_maxspeed = FALSE;
         pBot.f_strafe_direction = 0.0f;
         pBot.f_pause_time = 0.0f;
      }
      else
      {
         // close to CTF escort/defend goal or generic location: stop briefly then re-evaluate
         pBot.f_move_speed = 0.0f;
         pBot.b_direct_move = FALSE; // clear so next frame can re-evaluate or wander
      }

      // wall avoidance during direct hone-in so bots don't walk into walls and freeze
      if (!(dist < 180.0f && (going_for_enemy_flag || returning_own_flag || have_enemy_flag)))
         BotWanderCheckWalls(pBot, moved_distance);
   }
   else if (found_waypoint == FALSE)
   {
      BotWanderCheckWalls(pBot, moved_distance);
   }

   // check if bot is on a ladder and has been on a ladder for
   // more than 5 seconds...
   {
      int bot_index = &pBot - bots;
      static int s_ladder_stuck_count[32];
      static float s_ladder_avoid_until[32];

      if (pBot.b_on_ladder && (pBot.f_start_use_ladder_time > 0.0f) &&
          ((pBot.f_start_use_ladder_time + 5.0) <= gpGlobals->time))
      {
         if (bot_index >= 0 && bot_index < 32)
         {
            s_ladder_stuck_count[bot_index]++;
            // After repeated failures, give up on ladders for a while and focus elsewhere.
            if (s_ladder_stuck_count[bot_index] >= 2)
               s_ladder_avoid_until[bot_index] = gpGlobals->time + 20.0f;
            else
               s_ladder_avoid_until[bot_index] = gpGlobals->time + 8.0f;
         }

         // bot is stuck on a ladder - try to dismount/unstick and abandon this ladder.
         BotTrace(pBot, "ladder: stuck 5s wpt=%d p=%.0f,%.0f,%.0f (give up/avoid)",
            pBot.curr_waypoint_index,
            pBot.pEdict->v.origin.x, pBot.pEdict->v.origin.y, pBot.pEdict->v.origin.z);

         // Mark current ladder waypoint as bad approach (often wrong side/backside) to avoid refunneling.
         if (pBot.curr_waypoint_index >= 0)
         {
            for (int bli = 0; bli < 4; bli++)
            {
               if (pBot.bad_ladder_wpt[bli] == pBot.curr_waypoint_index || pBot.f_bad_ladder_wpt_until[bli] <= gpGlobals->time)
               {
                  pBot.bad_ladder_wpt[bli] = pBot.curr_waypoint_index;
                  pBot.f_bad_ladder_wpt_until[bli] = gpGlobals->time + 12.0f;
                  break;
               }
               if (bli == 3)
               { // replace oldest
                  int oldest = 0;
                  for (int bj = 1; bj < 4; bj++)
                     if (pBot.f_bad_ladder_wpt_until[bj] < pBot.f_bad_ladder_wpt_until[oldest]) oldest = bj;
                  pBot.bad_ladder_wpt[oldest] = pBot.curr_waypoint_index;
                  pBot.f_bad_ladder_wpt_until[oldest] = gpGlobals->time + 12.0f;
               }
            }
         }
         pBot.ladder_approach_wpt = -1;
         pBot.f_ladder_approach_start = 0.0f;

         // Try to break out: move off and turn away instead of re-trying the same side.
         pEdict->v.button |= IN_MOVELEFT;
         pEdict->v.button |= IN_BACK;
         if (pBot.ladder_dir != LADDER_DOWN)
            pEdict->v.button |= IN_JUMP;
         BotRandomTurn(pBot);
         pBot.ladder_dir = LADDER_UNKNOWN;
         pBot.b_on_ladder = FALSE;
         pBot.f_dont_avoid_wall_time = gpGlobals->time + 1.5f;
         pBot.f_move_speed = pBot.f_max_speed;

         // Avoid immediately reusing ladders and drop ladder/waypoint fixation.
         pBot.f_end_use_ladder_time = gpGlobals->time + 12.0f;
         pBot.curr_waypoint_index = -1;
         pBot.prev_waypoint_index[0] = -1;
         pBot.waypoint_goal = -1;
         if (pBot.wpt_goal_type == WPT_GOAL_LOCATION)
            pBot.wpt_goal_type = WPT_GOAL_NONE;
         pBot.f_look_for_waypoint_time = gpGlobals->time + 1.0f;

         // Focus on other goals/items instead of obsessing over this ladder.
         pBot.f_find_item = gpGlobals->time + 0.5f;

         pBot.f_start_use_ladder_time = 0.0f;  // reset; will be set when ladder use resumes
      }
      else if (pBot.b_on_ladder)
      {
         // If currently avoiding ladders due to repeated failures, dismount quickly.
         if (bot_index >= 0 && bot_index < 32 && s_ladder_avoid_until[bot_index] > gpGlobals->time)
         {
            pEdict->v.button |= IN_BACK;
            pEdict->v.button |= IN_MOVELEFT;
            pBot.ladder_dir = LADDER_UNKNOWN;
            pBot.f_end_use_ladder_time = gpGlobals->time + 5.0f;
         }
      }
      else
      {
         // Not on ladder: decay repeated-failure count over time when avoidance expires.
         if (bot_index >= 0 && bot_index < 32 &&
             s_ladder_avoid_until[bot_index] <= gpGlobals->time &&
             s_ladder_stuck_count[bot_index] > 0)
         {
            s_ladder_stuck_count[bot_index] = 0;
         }
      }
   }

   BotWanderHandleStuck(pBot, moved_distance);

   // should the bot pause for a while here?
   // (don't pause on ladders or while being "used"...
   if (!pBot.b_on_ladder && (RANDOM_LONG2(1, 1000) <= skill_settings[pBot.bot_skill].pause_frequency))
   {
      // set the time that the bot will stop "pausing"
      pBot.f_pause_time = gpGlobals->time +
         RANDOM_FLOAT2(skill_settings[pBot.bot_skill].pause_time_min,
                      skill_settings[pBot.bot_skill].pause_time_max);
   }
}


//
static qboolean BotJustWander_HandleTripmines(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // check if bot sees a tripmine...
   if (pBot.b_see_tripmine && !FNullEnt(pBot.tripmine_edict))
   {
      // check if bot can shoot the tripmine...
      if ((pBot.b_shoot_tripmine) && BotShootTripmine( pBot ))
      {
         // shot at tripmine, may or may not have hit it, clear
         // flags anyway, next BotFindItem will see it again if
         // it is still there...

         pBot.b_shoot_tripmine = FALSE;
         pBot.b_see_tripmine = FALSE;

         // pause for a while to allow tripmine to explode...
         pBot.f_pause_time = gpGlobals->time + 0.5;
      }
      else  // run away!!!
      {
         Vector tripmine_angles;

         tripmine_angles = UTIL_VecToAngles( pBot.v_tripmine - pEdict->v.origin );

         // face away from the tripmine
         pEdict->v.ideal_yaw += 180;  // rotate 180 degrees

         BotFixIdealYaw(pEdict);

         pBot.b_see_tripmine = FALSE;

         pBot.f_move_speed = 0;  // don't run while turning
      }

      return TRUE;
   }

   return FALSE;
}


static void BotJustWander_HandleStationsAndLifts(bot_t &pBot, float moved_distance)
{
   // check if should use wall mounted health station...
   if (pBot.b_use_health_station)
   {
      BotWanderHandleStation(pBot, pBot.b_use_health_station, pBot.f_use_health_time);
   }

   // check if should use wall mounted HEV station...
   else if (pBot.b_use_HEV_station)
   {
      BotWanderHandleStation(pBot, pBot.b_use_HEV_station, pBot.f_use_HEV_time);
   }

   else if (pBot.b_use_button)
   {
      pBot.f_move_speed = 0;  // don't move while using elevator

      // block strafing before using lift
      pBot.f_strafe_time = gpGlobals->time + 2.0f;
      pBot.f_strafe_direction = 0.0f;

      BotUseLift( pBot, moved_distance );
   }

   else
   {
      BotWanderFreeRoam(pBot, moved_distance);
   }
}


static void BotJustWanderAround(bot_t &pBot, float moved_distance)
{
   edict_t *pEdict = pBot.pEdict;

   // no enemy, let's just wander around...

   // logo spraying...
   BotCheckLogoSpraying(pBot);

   // Check if walking to edge.. jump for it!
   if(!FBitSet(pEdict->v.button, IN_DUCK) && !FBitSet(pEdict->v.button, IN_JUMP) && pBot.b_on_ground && !pBot.b_on_ladder &&
       !(pBot.curr_waypoint_index != -1 && waypoints[pBot.curr_waypoint_index].flags & (W_FL_LADDER | W_FL_LIFT_START | W_FL_LIFT_END)) &&
       pEdict->v.velocity.Length() > 50 && BotEdgeForward(pBot, pEdict->v.velocity))
   {
      pEdict->v.button |= IN_JUMP;
   }

   // check if bot should look for items now or not...
   if (pBot.f_find_item <= gpGlobals->time)
   {
      BotFindItem( pBot );  // see if there are any visible items
   }

   if (!BotJustWander_HandleTripmines(pBot))
   {
      BotJustWander_HandleStationsAndLifts(pBot, moved_distance);
   }
}


static void BotDoStrafeCombat_SelectDirection(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;
   bool isMelee = pBot.current_weapon_index >= 0 &&
                  (weapon_select[pBot.current_weapon_index].type & WEAPON_MELEE);

   // don't go too close to enemy
   // strafe instead
   if(RANDOM_LONG2(1, 100) <= skill_settings[pBot.bot_skill].battle_strafe && !isMelee)
   {
      if(pBot.f_strafe_time <= gpGlobals->time)
      {
         pBot.f_strafe_time = gpGlobals->time + RANDOM_FLOAT2(0.5, 1.2);
         pBot.f_strafe_direction = (RANDOM_LONG2(1, 100) <= 50) ? 1.0 : -1.0;
         pBot.f_move_direction = (RANDOM_LONG2(1, 100) <= 50) ? 1.0 : -1.0;
      }

      pBot.f_move_speed = 1.0;
   }
   else
   {
      if(pBot.f_strafe_time <= gpGlobals->time)
      {
         pBot.f_strafe_time = gpGlobals->time + RANDOM_FLOAT2(0.5, 1.2);
         pBot.f_strafe_direction = RANDOM_FLOAT(-0.3, 0.3);

         if(RANDOM_LONG2(1, 100) <= skill_settings[pBot.bot_skill].keep_optimal_dist || isMelee)
         {
            if((UTIL_GetOriginWithExtent(pBot, pBot.pBotEnemy) - pEdict->v.origin).Length() < pBot.current_opt_distance || !isMelee)
               pBot.f_move_direction = -1;
            else
               pBot.f_move_direction = 1;
         }
         else
            pBot.f_move_direction = (RANDOM_LONG2(1, 100) <= 50) ? 1.0 : -1.0;
      }

      pBot.f_move_speed = 32.0;
   }
}


static void BotDoStrafeCombat_WallCollisionCheck(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   if(pBot.f_dont_avoid_wall_time <= gpGlobals->time)
   {
      Vector v_forward = UTIL_AnglesToForward(pEdict->v.v_angle);

      // check for walls, left and right
      if(pBot.f_strafe_direction > 0.0f)
      {
         if(BotCheckWallOnRight(pBot) || BotEdgeRight(pBot, v_forward))
            pBot.f_strafe_direction = -pBot.f_strafe_direction;
      }
      else if(pBot.f_strafe_direction < 0.0f)
      {
         if(BotCheckWallOnLeft(pBot) || BotEdgeLeft(pBot, v_forward))
            pBot.f_strafe_direction = -pBot.f_strafe_direction;
      }

      // check for walls, back and forward
      if(pBot.f_move_direction > 0.0f)
      {
         if(BotCheckWallOnForward(pBot))
            pBot.f_move_direction = -pBot.f_move_direction;
      }
      else if(pBot.f_move_direction < 0.0f)
      {
         if(BotCheckWallOnBack(pBot))
            pBot.f_move_direction = -pBot.f_move_direction;
      }
   }
}


static void BotDoStrafeCombat(bot_t &pBot)
{
   BotDoStrafeCombat_SelectDirection(pBot);

   BotDoStrafeCombat_WallCollisionCheck(pBot);

   // set move direction
   pBot.f_move_speed *= pBot.f_move_direction;
}


static void BotDoStrafeLadder_AlignWithVelocity(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // First kill off sideways movement
   float move_dir = UTIL_VecToAngles(pEdict->v.velocity).y;
   float look_dir = pEdict->v.v_angle.y;

   float angle_diff = UTIL_WrapAngle(move_dir - look_dir);

   if(angle_diff > 135.0f || angle_diff <= -135.0f)
   {
      // move forward
      pBot.f_strafe_direction = 0.0;
      pBot.f_move_direction = 1.0;
   }
   else if(angle_diff > 45.0f)
   {
      // strafe on right
      pBot.f_strafe_direction = -1.0;
      pBot.f_move_direction = 1.0;
   }
   else if(angle_diff <= -45.0f)
   {
      // strafe on left
      pBot.f_strafe_direction = 1.0;
      pBot.f_move_direction = 1.0;
   }
   else
   {
      // move backwards
      pBot.f_strafe_direction = 0.0;
      pBot.f_move_direction = -1.0;
   }
}


static void BotDoStrafeLadder_AlignWithWaypoint(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // Then move towards waypoint sideways
   Vector v_wp = waypoints[pBot.curr_waypoint_index].origin;
   Vector v_dir = (v_wp - pEdict->v.origin);

   Vector v_angles = UTIL_VecToAngles(v_dir);

   float waypoint_dir = v_angles.y;
   float look_dir = pEdict->v.v_angle.y;

   float angle_diff = UTIL_WrapAngle(waypoint_dir - look_dir);

   if(angle_diff > 135.0f || angle_diff <= -135.0f)
   {
      // move backwards
      pBot.f_strafe_direction = 0.0;
      pBot.f_move_direction = -1.0;
   }
   else if(angle_diff > 45.0f)
   {
      // strafe on left
      pBot.f_strafe_direction = 1.0;
      pBot.f_move_direction = 1.0;
   }
   else if(angle_diff <= -45.0f)
   {
      // strafe on right
      pBot.f_strafe_direction = -1.0;
      pBot.f_move_direction = 1.0;
   }
   else
   {
      // move forward
      pBot.f_strafe_direction = 0.0;
      pBot.f_move_direction = 1.0;
   }
}


static void BotDoStrafeLadder(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // do we have ladder waypoint?
   if(pBot.curr_waypoint_index != -1 && waypoints[pBot.curr_waypoint_index].flags & W_FL_LADDER)
   {
      if(pEdict->v.velocity.Make2D().Length() > 20.0f)
      {
         BotDoStrafeLadder_AlignWithVelocity(pBot);
      }
      else
      {
         BotDoStrafeLadder_AlignWithWaypoint(pBot);
      }
   }
   else
   {
      // move forward
      pBot.f_strafe_direction = 0.0;
      pBot.f_move_direction = 1.0;
   }

   pBot.f_move_speed = 150.0f;
   pBot.b_not_maxspeed = TRUE;

   // set move direction
   pBot.f_move_speed *= pBot.f_move_direction;
}


static void BotDoStrafeNormal(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   pBot.f_strafe_time = gpGlobals->time + RANDOM_FLOAT2(0.1, 1.0);

   // suppress strafing on narrow paths to prevent falling off
   if (pBot.b_narrow_path)
   {
      pBot.f_strafe_direction = 0.0;
      return;
   }

   if (RANDOM_LONG2(1, 100) <= skill_settings[pBot.bot_skill].normal_strafe)
   {
      if (RANDOM_LONG2(1, 100) <= 50)
         pBot.f_strafe_direction = -1.0;
      else
         pBot.f_strafe_direction = 1.0;
   }
   else
      pBot.f_strafe_direction = 0.0 + RANDOM_FLOAT2(-0.005, 0.005);

   if(pBot.f_dont_avoid_wall_time <= gpGlobals->time)
   {
      Vector v_forward = UTIL_AnglesToForward(pEdict->v.v_angle);

      // check for walls, left and right
      if(pBot.f_strafe_direction > 0.0f)
      {
         if(BotCheckWallOnRight(pBot) || BotEdgeRight(pBot, v_forward))
            pBot.f_strafe_direction = -pBot.f_strafe_direction;
      }
      else if(pBot.f_strafe_direction < 0.0f)
      {
         if(BotCheckWallOnLeft(pBot) || BotEdgeLeft(pBot, v_forward))
            pBot.f_strafe_direction = -pBot.f_strafe_direction;
      }
   }
}


static void BotDoStrafe(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // combat strafe
   if(pBot.pBotEnemy != NULL && FInViewCone(UTIL_GetOriginWithExtent(pBot, pBot.pBotEnemy), pEdict) && FVisibleEnemy( UTIL_GetOriginWithExtent(pBot, pBot.pBotEnemy), pEdict, pBot.pBotEnemy ))
   {
      BotDoStrafeCombat(pBot);
   }
   // ladder strage - on ladder and know about ladder
   else if (pBot.b_on_ladder)
   {
      BotDoStrafeLadder(pBot);
   }
   // normal strafe - time to strafe yet?
   else if (pBot.f_strafe_time < gpGlobals->time)
   {
      BotDoStrafeNormal(pBot);
   }
}


static qboolean BotRandomMovementHandlePending(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // fix bot animation on longjumping
   if (pBot.b_longjump_do_jump)
   {
      pBot.b_longjump_do_jump = FALSE;
      pEdict->v.button |= IN_DUCK;
      pEdict->v.button |= IN_JUMP;

      pBot.f_duck_time = gpGlobals->time + RANDOM_FLOAT2(0.3, 0.5); //stay duck for some time to fix animation

      return TRUE;
   }

   // duck in mid-air after random jump!
   if (pBot.f_random_jump_duck_time > 0.0f && pBot.f_random_jump_duck_time <= gpGlobals->time)
   {
       pEdict->v.button |= IN_DUCK;  // need to duck (random duckjump)

       if(pBot.f_random_jump_duck_end > 0.0f && pBot.f_random_jump_duck_end <= gpGlobals->time)
       {
          pBot.f_random_jump_duck_time = 0.0;
          pBot.f_random_jump_duck_end = 0.0;
          pBot.f_random_jump_time = gpGlobals->time + RANDOM_FLOAT2(0.2, 0.4);
       }

       return TRUE;
   }

   // stop trying to longjump after half a second
   if (pBot.f_combat_longjump < gpGlobals->time - 0.5 && pBot.b_combat_longjump)
      pBot.b_combat_longjump = FALSE;

   // longjump
   if (pBot.b_longjump && !pBot.b_in_water && pBot.b_on_ground &&
       !FBitSet(pEdict->v.button, IN_DUCK) && !FBitSet(pEdict->v.button, IN_JUMP) &&
       pEdict->v.velocity.Length() > 50 && pBot.b_combat_longjump &&
       fabs(pEdict->v.v_angle.y - pEdict->v.ideal_yaw) <= 10)
   {
      // don't try to move for 1.0 seconds, otherwise the longjump is fucked up
      pBot.f_longjump_time = gpGlobals->time + 1.0;

      // we're done trying to do a longjump
      pBot.b_combat_longjump = FALSE;

      // don't do another one for a certain amount of time
      if (RANDOM_LONG2(1,100) > 10)
         pBot.f_combat_longjump = gpGlobals->time + 1.0;
      else
         pBot.f_combat_longjump = gpGlobals->time + RANDOM_FLOAT2(3.0, 5.0);

      // actually do the longjump
      pEdict->v.button |= IN_DUCK;
      pBot.b_longjump_do_jump = TRUE;

      //UTIL_ConsolePrintf("%s doing longjump! - combat\n", STRING(pEdict->v.netname));
      return TRUE;
   }

   return FALSE;
}


static qboolean BotIsCarryingEnemyFlag_CTF(const bot_t &pBot)
{
   if (!g_is_ctf_map || !pBot.pEdict)
      return FALSE;

   int my_team = (int)pBot.pEdict->v.team;
   edict_t *p = NULL;
   while ((p = UTIL_FindEntityByClassname(p, "item_ctfflag")) != NULL)
   {
      if (p->v.owner != pBot.pEdict)
         continue;
      const char *mdl = STRING(p->v.model);
      int flag_team = (mdl && strstr(mdl, "mil_")) ? 2 : 1;
      if (my_team >= 1 && my_team <= 2)
      {
         if (flag_team != my_team)
            return TRUE;
      }
      else
      {
         // fallback: treat carried flag as enemy flag if different from common assumption
         return TRUE;
      }
   }
   return FALSE;
}

static qboolean BotRandomMovementCanStart(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // short spawn settle: only suppress immediate jump-spam at spawn, then let bots move
   if (gpGlobals->time < pBot.f_create_time + 1.5f)
      return FALSE;

   // don't suppress random movement entirely - bots need to roam if no direct goal works

   // random jump or duck or longjump?
   if (pBot.f_random_jump_time > gpGlobals->time ||
       pBot.f_random_duck_time > gpGlobals->time ||
       pBot.f_combat_longjump > gpGlobals->time ||
       pBot.b_combat_longjump)
   {
      return FALSE;
   }

   // Already jumping or ducking, or not on ground, or on ladder
   if(FBitSet(pEdict->v.button, IN_DUCK) || FBitSet(pEdict->v.button, IN_JUMP) ||
       !pBot.b_on_ground || pBot.b_on_ladder || pBot.b_in_water)
   {
      return FALSE;
   }

   // don't jump if trying to pick up item.
   if(pBot.pBotEnemy == NULL && !FNullEnt(pBot.pBotPickupItem) && !(pBot.pBotPickupItem->v.effects & EF_NODRAW) && !(pBot.pBotPickupItem->v.frame > 0))
      return FALSE;

   return TRUE;
}


static qboolean BotRandomMovementStartLongjump(bot_t &pBot, float max_lj_distance)
{
   edict_t *pEdict = pBot.pEdict;
   Vector vecSrc, target_angle;
   TraceResult tr;
   int mod;

   vecSrc = pEdict->v.origin;
   mod = RANDOM_LONG2(1, 100) <= 50 ? -1 : 1;

   // get a random angle (-30 or 30)
   for (int i = 1; i >= -1; i-=2)
   {
      target_angle.x = -pEdict->v.v_angle.x;
      target_angle.y = UTIL_WrapAngle(pEdict->v.v_angle.y + 30 * (mod * i));
      target_angle.z = pEdict->v.v_angle.z;

      // trace a hull toward the current waypoint the distance of a longjump (depending on gravity)
      UTIL_TraceMove(vecSrc, vecSrc + UTIL_AnglesToForward(target_angle) * max_lj_distance, dont_ignore_monsters, pEdict, &tr);

      // make sure it's clear
      if (tr.flFraction > 0.999999f)
      {
         //UTIL_ConsolePrintf("%s - Clear longjump path found\n", STRING(pEdict->v.netname));
         pBot.b_combat_longjump = TRUE;

         pEdict->v.ideal_yaw += 30 * mod;

         BotFixIdealYaw(pEdict);

         break;
      }
   }

   pBot.f_combat_longjump = gpGlobals->time + RANDOM_FLOAT2(0.3, 0.6); // don't try too often

   if(pBot.b_combat_longjump)
   {
      pBot.prev_random_type = 3;
      return TRUE;
   }

   return FALSE;
}


static void BotDoRandomMovement_EvaluateConditions(bot_t &pBot, float moved_distance, qboolean &jump, qboolean &duck, qboolean &lj, float &max_lj_distance)
{
   edict_t *pEdict = pBot.pEdict;

   // if in combat mode jump more
   jump = (pBot.prev_random_type != 1 && pBot.f_random_jump_time <= gpGlobals->time &&
           (!pBot.b_narrow_path || pBot.pBotEnemy != NULL) &&
           (moved_distance >= 10.0f || pBot.pBotEnemy != NULL) && pBot.f_move_speed > 1.0f &&
            RANDOM_LONG2(1, 100) <= skill_settings[pBot.bot_skill].random_jump_frequency);

   {
      qboolean ctf_objective = g_is_ctf_map &&
         (pBot.b_was_carrying_enemy_flag || pBot.wpt_goal_type == WPT_GOAL_FLAG_GOAL ||
          pBot.wpt_goal_type == WPT_GOAL_FLAG || pBot.wpt_goal_type == WPT_GOAL_FLAG_RETURN ||
          pBot.wpt_goal_type == WPT_GOAL_FLAG_ESCORT || pBot.wpt_goal_type == WPT_GOAL_FLAG_DEFEND);

      duck = (!ctf_objective &&
              pBot.prev_random_type != 2 && pBot.f_random_duck_time <= gpGlobals->time &&
              pBot.pBotEnemy != NULL &&
              RANDOM_LONG2(1, 100) <= skill_settings[pBot.bot_skill].random_duck_frequency);
   }

   lj = (pBot.prev_random_type != 3 && pBot.b_longjump && pBot.f_combat_longjump <= gpGlobals->time && !pBot.b_combat_longjump &&
         skill_settings[pBot.bot_skill].can_longjump &&
         pBot.pBotEnemy != NULL && fabs(pEdict->v.v_angle.y - pEdict->v.ideal_yaw) <= 30.0f &&
         RANDOM_LONG2(1, 100) <= skill_settings[pBot.bot_skill].random_longjump_frequency);

   if(lj)
   {
      max_lj_distance = LONGJUMP_DISTANCE * (800 / CVAR_GET_FLOAT("sv_gravity"));
      float target_distance = (UTIL_GetOriginWithExtent(pBot, pBot.pBotEnemy) - pEdict->v.origin).Length();

      lj = (target_distance > 128.0f && target_distance < max_lj_distance);
   }
}


static qboolean BotDoRandomMovement_SelectAction(bot_t &pBot, qboolean &jump, qboolean &duck, qboolean &lj)
{
   // ofcourse if we get multiple matches here we need to select
   if(lj)
   {
      // lj happens so rarely that it overrides others
      jump = FALSE;
      duck = FALSE;
   }
   else if(jump || duck)
   {
      if(jump && duck)
      {
         jump = RANDOM_FLOAT2(0, 100) <= 50.0f;
         duck = !jump;
      }
   }
   else if(!jump && !duck && !lj)
   {
      switch(pBot.prev_random_type)
      {
      case 1:
         pBot.f_random_jump_time = gpGlobals->time + RANDOM_FLOAT2(0.3,0.5);
         break;
      case 2:
         pBot.f_random_duck_time = gpGlobals->time + RANDOM_FLOAT2(0.3,0.5);
         break;
      case 3:
         pBot.f_combat_longjump = gpGlobals->time + RANDOM_FLOAT2(0.3,0.5);
         break;
      default:
         break;
      }

      pBot.prev_random_type = 0;
      return TRUE;
   }

   return FALSE;
}


static void BotDoRandomMovement_ExecuteAction(bot_t &pBot, qboolean jump, qboolean duck, qboolean lj, float max_lj_distance)
{
   edict_t *pEdict = pBot.pEdict;

   // if in combat mode jump more
   if(jump)
   {
      pEdict->v.button |= IN_JUMP;

      pBot.prev_random_type = 1;
      //UTIL_ConsolePrintf("%s - Random jump\n", STRING(pEdict->v.netname));

      // duck mid-air?
      if(RANDOM_LONG2(1, 100) <= skill_settings[pBot.bot_skill].random_jump_duck_frequency)
      {
         //UTIL_ConsolePrintf("%s - Random duck-jump\n", STRING(pEdict->v.netname));
         pBot.f_random_jump_duck_time = gpGlobals->time + RANDOM_FLOAT2(0.15, 0.25);
         pBot.f_random_jump_duck_end = pBot.f_random_jump_duck_time + RANDOM_FLOAT2(0.3, 0.5);
         pBot.f_random_jump_time = pBot.f_random_jump_duck_end + RANDOM_FLOAT2(0.3, 0.6); // don't try too often
      }
      else
         pBot.f_random_jump_time = pBot.f_random_jump_duck_end + RANDOM_FLOAT2(0.3, 0.6); // don't try too often

      return;
   }

   // combat mode random ducking
   if(duck)
   {
      pEdict->v.button |= IN_DUCK;

      pBot.prev_random_type = 2;
      //UTIL_ConsolePrintf("%s - Random duck\n", STRING(pEdict->v.netname));

      pBot.f_duck_time = gpGlobals->time + RANDOM_FLOAT2(0.3, 0.45);
      pBot.f_random_duck_time = pBot.f_duck_time + RANDOM_FLOAT2(0.3, 0.6); // don't try too often

      return;
   }

   // combat mode random longjumping
   if(lj)
   {
      BotRandomMovementStartLongjump(pBot, max_lj_distance);
   }
}


static void BotDoRandomJumpingAndDuckingAndLongJumping(bot_t &pBot, float moved_distance)
{
   //
   // PART1 -- handle actions that are not finished
   //
   if (BotRandomMovementHandlePending(pBot))
      return;

   //
   // PART2 -- return here if actions unfinished
   //
   if (!BotRandomMovementCanStart(pBot))
      return;

   //
   // PART3 -- start new actions, first check if contitions are right, then select, then act
   //

   qboolean jump, duck, lj;
   float max_lj_distance = 0.0;

   BotDoRandomMovement_EvaluateConditions(pBot, moved_distance, jump, duck, lj, max_lj_distance);

   if (BotDoRandomMovement_SelectAction(pBot, jump, duck, lj))
      return;

   BotDoRandomMovement_ExecuteAction(pBot, jump, duck, lj, max_lj_distance);
}


static void BotRunPlayerMove(bot_t &pBot, const float *viewangles, float forwardmove, float sidemove, float upmove, unsigned short buttons, byte impulse, byte msec)
{
   /*
      Calling sequence after calling g_engfuncs.pfnRunPlayerMove:

         1. CmdStart
         2. PlayerPreThink
         3. PM_Move
         4. PlayerPostThink
         5. CmdEnd
   */
   BotAimPre(pBot);
   g_engfuncs.pfnRunPlayerMove( pBot.pEdict, viewangles, forwardmove, sidemove, upmove, buttons, impulse, msec);
   BotAimPost(pBot);
}


static void BotThinkUpdateFrameTiming(bot_t &pBot)
{
   float frame_time = bot_think_spf;
   float msec = frame_time * 1000.0f;

   if (msec < 1.0f)
   {
      // msec too small for the engine, simulate 1ms, putting us ahead.
      pBot.f_frame_time = 0.001f; // 0.001s/frame = 1000 fps
      pBot.msecval = 1.0f;
      pBot.f_frame_accumulator += bot_think_spf - pBot.f_frame_time;
      return;
   }

   if (msec > 100.0f)
   {
      // msec too large for the engine, simulate 100ms, putting us less-behind.
      pBot.f_frame_time = 0.1f; // 0.1s/frame == 10fps
      pBot.msecval = 100.0f;
      pBot.f_frame_accumulator += bot_think_spf - pBot.f_frame_time;
      return;
   }

   // msec is just right for the engine, simulate trunc(msec), putting us where we should be.
   float ms_whole = truncf(msec);
   float ms_frac = msec - ms_whole;

   pBot.f_frame_time = frame_time;
   pBot.msecval = ms_whole;

   // Add any sub-millisecond time back to the accumulator so we don't lose it.
   pBot.f_frame_accumulator += ms_frac / 1000.0f;
}


static void BotThinkUpdatePhysicsState(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   pEdict->v.button = 0;
   pBot.f_move_speed = 0.0;

   // Get bot physics status
   pBot.b_on_ground = (pEdict->v.flags & FL_ONGROUND) == FL_ONGROUND;
   pBot.b_on_ladder = pEdict->v.movetype == MOVETYPE_FLY;
   pBot.b_in_water = pEdict->v.waterlevel == 2 || pEdict->v.waterlevel == 3;
   pBot.b_ducking = (pEdict->v.flags & FL_DUCKING) == FL_DUCKING;

   pBot.b_low_health = BotLowHealth(pBot);

   BotUpdateHearingSensitivity(pBot);
}


static void BotThinkHandleEnemy_FindAndAim(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // Flag carriers must prioritize getting the flag home over starting fights.
   // They can still shoot if an enemy is already on them, but they should not
   // go looking for new targets.
   if (g_is_ctf_map && (pBot.b_was_carrying_enemy_flag || pBot.wpt_goal_type == WPT_GOAL_FLAG_GOAL))
   {
      if (pBot.pBotEnemy == NULL)
         return;
   }

   if(BotWeaponCanAttack(pBot, FALSE) &&
      ((pBot.b_has_enough_ammo_for_good_weapon && !pBot.b_low_health
        && !pBot.b_only_has_weak_weapons)
       || pBot.f_last_time_attacked > gpGlobals->time - BotCombatDisengageTime(pBot)))
   {
      // get enemy
      BotFindEnemy( pBot );

      if(pBot.pBotEnemy == NULL)
      {
         // if has zoom weapon and zooming, click off zoom
         if(pBot.current_weapon_index != -1 &&
            (weapon_select[pBot.current_weapon_index].type & WEAPON_FIRE_ZOOM) == WEAPON_FIRE_ZOOM &&
            pEdict->v.fov != 0 &&
            !(pEdict->v.button & (IN_ATTACK|IN_ATTACK2)))
         {
            pEdict->v.button |= IN_ATTACK2;
         }

         // if has aim spot weapon and have spot on, click spot off
         if(pBot.current_weapon_index != -1 &&
            weapon_select[pBot.current_weapon_index].iId == GEARBOX_WEAPON_EAGLE &&
            pBot.eagle_secondary_state != 0 &&
            !(pEdict->v.button & (IN_ATTACK|IN_ATTACK2)))
         {
            pEdict->v.button |= IN_ATTACK2;
            pBot.eagle_secondary_state = 0;
         }
      }
   }
}


static void BotThinkHandleEnemy_RunawayLogic(bot_t &pBot, edict_t *pAvoidEnemy)
{
   edict_t *pEdict = pBot.pEdict;

   //
   pBot.f_pause_time = 0;

   // don't have an enemy anymore so null out the pointer...
   char reason[64];
   BotTraceFormat(reason, sizeof(reason), "runaway h=%.0f a=%.0f",
      pEdict->v.health, pEdict->v.armorvalue);
   BotRemoveEnemy(pBot, FALSE, reason);

   int enemy_waypoint = WaypointFindNearest(pAvoidEnemy, 1024);
   int self_waypoint = WaypointFindNearest(pEdict, 1024);

   if(enemy_waypoint != -1 && self_waypoint != -1)
   {
      int runaway_waypoint = WaypointFindRunawayPath(self_waypoint, enemy_waypoint);

      //if(pBot.waypoint_goal != runaway_waypoint)
      //   UTIL_ConsolePrintf("[%s] Set runaway waypoint: %d -> %d", pBot.name, pBot.waypoint_goal, runaway_waypoint);

      pBot.wpt_goal_type = WPT_GOAL_LOCATION;
      pBot.curr_waypoint_index = self_waypoint;
      pBot.waypoint_goal = runaway_waypoint;

      pBot.f_waypoint_goal_time = gpGlobals->time + 10.0f;
   }
}


static qboolean BotThinkHandleEnemy(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // Only need to check ammo, since ammo check for weapons includes weapons ;)
   pBot.b_has_enough_ammo_for_good_weapon = !BotAllWeaponsRunningOutOfAmmo(pBot, TRUE);
   pBot.b_only_has_weak_weapons = BotHasOnlyWeakWeapons(pBot);

   BotThinkHandleEnemy_FindAndAim(pBot);

   BotDetonateSatchel(pBot);

   // lay a trip mine at our feet when we are defending our base (OP4)
   BotDeployTripmine(pBot);

   qboolean DidShootAtEnemy = FALSE;

   // does have an enemy?
   if (pBot.pBotEnemy != NULL)
   {
      if(BotWeaponCanAttack(pBot, FALSE) && (!pBot.b_low_health || pBot.f_last_time_attacked > gpGlobals->time - BotCombatDisengageTime(pBot)))
      {
         BotShootAtEnemy( pBot );  // shoot at the enemy
         DidShootAtEnemy = (pBot.pBotEnemy != NULL);

         pBot.f_pause_time = 0;  // dont't pause if enemy exists

         // check if bot is on a ladder
         if (pBot.b_on_ladder)
         {
            // bot is stuck on a ladder... jump off ladder
            pEdict->v.button |= IN_JUMP;
         }
      }
      else
      {
         // need waypoint away from enemy?
         BotThinkHandleEnemy_RunawayLogic(pBot, pBot.pBotEnemy);
      }
   }

   return DidShootAtEnemy;
}


static void BotAutoWaypointRepairIfStuck(bot_t &pBot, float moved_distance)
{
   extern qboolean g_auto_waypoint;
   extern int num_waypoints;
   extern WAYPOINT waypoints[MAX_WAYPOINTS];

   if (!g_auto_waypoint)
      return;

   edict_t *pEdict = pBot.pEdict;
   if (FNullEnt(pEdict) || pEdict->free)
      return;
   if (!IsAlive(pEdict))
      return;
   if (pBot.b_in_water || pBot.b_on_ladder || !pBot.b_on_ground)
      return;

   // Only try to self-repair when bot has no active navigation objective/path intent.
   if (pBot.b_direct_move)
      return;
   if (pBot.waypoint_goal != -1 || pBot.wpt_goal_type != WPT_GOAL_NONE)
      return;
   if (pBot.pBotPickupItem != NULL)
      return;

   // Throttle per-bot to avoid waypoint spam.
   int bot_index = &pBot - bots;
   if (bot_index < 0 || bot_index >= 32)
      return;
   static float s_next_autowp_repair[32];
   if (s_next_autowp_repair[bot_index] > gpGlobals->time)
      return;

   // Conditions that suggest "stuck/spinning/no path": no current waypoint, or very low movement.
   qboolean no_curr_wp = (pBot.curr_waypoint_index == -1);
   qboolean low_motion = (moved_distance <= 2.0f);
   if (!no_curr_wp && !low_motion)
      return;

   // Don't add if there's already a waypoint very close.
   for (int i = 0; i < num_waypoints; i++)
   {
      if (waypoints[i].flags & W_FL_DELETED) continue;
      if ((waypoints[i].origin - pEdict->v.origin).Length() < 120.0f)
      {
         s_next_autowp_repair[bot_index] = gpGlobals->time + 3.0f;
         return;
      }
   }

   // Hard cap: avoid runaway growth from self-repair.
   if (num_waypoints >= 400)
   {
      s_next_autowp_repair[bot_index] = gpGlobals->time + 10.0f;
      return;
   }

   int new_wp = WaypointAddAt(pEdict);
   if (new_wp >= 0)
      WaypointSymmetrizeLinksFlat(new_wp);
   BotTrace(pBot, "autowp: added local waypoint (no-goal/no-path repair)");
   s_next_autowp_repair[bot_index] = gpGlobals->time + 5.0f;
}

static void BotAutoWaypointBreadcrumbTrail(bot_t &pBot, float moved_distance)
{
   extern qboolean g_auto_waypoint;
   extern int num_waypoints;
   extern WAYPOINT waypoints[MAX_WAYPOINTS];

   if (!g_auto_waypoint)
      return;

   edict_t *pEdict = pBot.pEdict;
   if (FNullEnt(pEdict) || pEdict->free || !IsAlive(pEdict))
      return;
   if (pBot.b_in_water || pBot.b_on_ladder || !pBot.b_on_ground)
      return;
   if (moved_distance < 6.0f)
      return;
   if (pBot.f_pause_time > gpGlobals->time)
      return;

   // Breadcrumb successful objective/follow trails (human-led or flag runs).
   qboolean ctf_goal = (pBot.wpt_goal_type >= WPT_GOAL_FLAG && pBot.wpt_goal_type <= WPT_GOAL_FLAG_DEFEND);
   qboolean follow_goal = pBot.b_following;
   qboolean human_trail = (pBot.b_direct_move && pBot.wpt_goal_type == WPT_GOAL_LOCATION &&
                           !pBot.b_following && FNullEnt(pBot.pBotEnemy));
   // Only when moving with intent (CTF objective, following, or active trail/direct objective).
   if (!ctf_goal && !follow_goal && !(human_trail && g_is_ctf_map))
      return;

   int bot_index = &pBot - bots;
   if (bot_index < 0 || bot_index >= 32)
      return;

   static Vector s_last_crumb[32];
   static float s_next_crumb_time[32];
   static qboolean s_have_crumb[32];

   if (s_next_crumb_time[bot_index] > gpGlobals->time)
      return;

   if (num_waypoints >= 700)
   {
      s_next_crumb_time[bot_index] = gpGlobals->time + 8.0f;
      return;
   }

   Vector origin = pEdict->v.origin;
   if (s_have_crumb[bot_index] && (origin - s_last_crumb[bot_index]).Length() < 220.0f)
      return;

   for (int i = 0; i < num_waypoints; i++)
   {
      if (waypoints[i].flags & W_FL_DELETED) continue;
      if ((waypoints[i].origin - origin).Length() < 140.0f)
      {
         s_last_crumb[bot_index] = origin;
         s_have_crumb[bot_index] = TRUE;
         s_next_crumb_time[bot_index] = gpGlobals->time + 1.5f;
         return;
      }
   }

   int new_wp = WaypointAddAt(pEdict);
   if (new_wp >= 0)
      WaypointSymmetrizeLinksFlat(new_wp);
   BotTrace(pBot, "autowp: breadcrumb trail waypoint");
   s_last_crumb[bot_index] = origin;
   s_have_crumb[bot_index] = TRUE;
   s_next_crumb_time[bot_index] = gpGlobals->time + 2.0f;
}

static void BotThinkHandleNavigation(bot_t &pBot, qboolean did_shoot, float moved_distance)
{
   edict_t *pEdict = pBot.pEdict;

   // Primary directive: if the bot has a CTF objective or is following someone,
   // keep moving towards it even while shooting. Standing still to fight is what
   // stops bots from ever reaching the flag.
   qboolean objective_move = (pBot.b_following ||
                              (pBot.wpt_goal_type >= WPT_GOAL_FLAG && pBot.wpt_goal_type <= WPT_GOAL_FLAG_DEFEND));

   if(did_shoot && !objective_move)
   {
      // do nothing
   }
   else if (pBot.f_pause_time > gpGlobals->time)  // is bot "paused"?
   {
      // you could make the bot look left then right, or look up
      // and down, to make it appear that the bot is hunting for
      // something (don't do anything right now)

      if(pBot.f_pause_look_time <= gpGlobals->time)
      {
         if(RANDOM_LONG2(1, 100) <= 50)
            pEdict->v.ideal_yaw += RANDOM_LONG2(30, 60);
         else
            pEdict->v.ideal_yaw -= RANDOM_LONG2(30, 60);

         if(pEdict->v.idealpitch > -30)
            pEdict->v.idealpitch -= RANDOM_LONG2(10, 30);
         else if(pEdict->v.idealpitch < 30)
            pEdict->v.idealpitch += RANDOM_LONG2(10, 30);

         BotFixIdealYaw(pEdict);
         BotFixIdealPitch(pEdict);

         pBot.f_pause_look_time = gpGlobals->time + RANDOM_FLOAT(0.5, 1.0);
      }
   }
   // next if lift-end and on moving platform
   else if(pBot.curr_waypoint_index != -1 && waypoints[pBot.curr_waypoint_index].flags & W_FL_LIFT_END &&
           !FNullEnt(pEdict->v.groundentity) && (!pEdict->v.groundentity->v.velocity.is_zero_vector()))
   {
      Vector v_to_wp = waypoints[pBot.curr_waypoint_index].origin - GetGunPosition( pEdict );

      Vector wp_angle = UTIL_VecToAngles(v_to_wp);

      pEdict->v.idealpitch = UTIL_WrapAngle(wp_angle.x);
      pEdict->v.ideal_yaw = UTIL_WrapAngle(wp_angle.y);

      pBot.f_move_speed = 50.0f;
      pBot.b_not_maxspeed = TRUE;

      pBot.f_strafe_direction = 0;
      pBot.f_strafe_time = gpGlobals->time + 0.2f;
   }
   else
   {
      BotJustWanderAround(pBot, moved_distance);
   }
}


static void BotThinkAdjustSpeedForWaypoint(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;

   // does the bot have a waypoint?
   if (pBot.curr_waypoint_index != -1)
   {
      // check if the next waypoint is a door waypoint...
      if (waypoints[pBot.curr_waypoint_index].flags & W_FL_DOOR)
      {
         pBot.f_move_speed = pBot.f_max_speed / 3;  // slow down for doors
      }

      // check if the next waypoint is a ladder waypoint...
      if (waypoints[pBot.curr_waypoint_index].flags & W_FL_LADDER)
      {
         // check if the waypoint is at the top of a ladder AND
         // the bot isn't currenly on a ladder...
         if (pBot.waypoint_top_of_ladder && !pBot.b_on_ladder)
         {
            // is the bot on "ground" above the ladder?
            if (pBot.b_on_ground)
            {
               float waypoint_distance = (pEdict->v.origin - pBot.waypoint_origin).Length();

               if (waypoint_distance <= 20.0f)  // if VERY close...
                  pBot.f_move_speed = 20.0f;  // go VERY slow
               else if (waypoint_distance <= 100.0f)  // if fairly close...
                  pBot.f_move_speed = 50.0f;  // go fairly slow

               pBot.b_not_maxspeed = TRUE;

               pBot.ladder_dir = LADDER_DOWN;
            }
            else  // bot must be in mid-air, go BACKWARDS to touch ladder...
            {
               pBot.f_move_speed = -pBot.f_max_speed;
            }
         }
         else
         {
            // don't avoid walls for a while
            pBot.f_dont_avoid_wall_time = gpGlobals->time + 5.0;

            pBot.waypoint_top_of_ladder = FALSE;
         }
      }

      // check if the next waypoint is a crouch waypoint...
      if (waypoints[pBot.curr_waypoint_index].flags & W_FL_CROUCH)
      {
         // this might be duck-jump waypoint.. check if waypoint is at lower height than current bot origin
         if(waypoints[pBot.curr_waypoint_index].origin.z < pEdict->v.origin.z)
            pEdict->v.button |= IN_DUCK;  // duck down while moving forward
      }

      // narrow path: slow down for precision
      if (pBot.b_narrow_path && pBot.f_move_speed > 250.0f)
      {
         pBot.f_move_speed = 250.0f;
         pBot.b_not_maxspeed = TRUE;
      }
   }
}


//
// ---------------------------------------------------------------------------
// Local obstacle sensors.
//
// Every bot casts a ring of rays around itself each think frame. The rays give
// a shared, consistent picture of the local geometry: what is straight ahead,
// what is low enough to step/jump over, and whether the bot is boxed in.
//
// With that picture the bot can make sensible decisions instead of walking
// into walls: steer towards the open side, hop low steps, and back out of
// dead ends. It is also what the "going nowhere" detection is based on.
// ---------------------------------------------------------------------------

#define BOT_SENSOR_RANGE  320.0f   // how far a ray looks
#define BOT_SENSOR_STEP   40.0f    // obstacles below this height can be stepped/jumped

static void BotUpdateSensors(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;
   if (!pEdict)
      return;

   Vector v_src = pEdict->v.origin;
   float yaw = pEdict->v.v_angle.y;

   int blocked_sides = 0;

   for (int i = 0; i < BOT_SENSOR_RAYS; i++)
   {
      // rays spread evenly around the bot
      float ang = yaw + (360.0f / BOT_SENSOR_RAYS) * i;
      Vector v_dir;
      ang = UTIL_WrapAngle(ang);
      v_dir.x = sin(ang * (M_PI / 180.0f));
      v_dir.y = cos(ang * (M_PI / 180.0f));
      v_dir.z = 0;

      // trace at body height and at low height
      TraceResult tr_body, tr_low;
      Vector v_end = v_src + v_dir * BOT_SENSOR_RANGE;
      UTIL_TraceMove(v_src + Vector(0, 0, 24), v_end + Vector(0, 0, 24), dont_ignore_monsters,
                     pEdict->v.pContainingEntity, &tr_body);
      UTIL_TraceMove(v_src + Vector(0, 0, 4), v_end + Vector(0, 0, 4), dont_ignore_monsters,
                     pEdict->v.pContainingEntity, &tr_low);

      float d_body = (tr_body.flFraction >= 1.0f) ? BOT_SENSOR_RANGE : tr_body.flFraction * BOT_SENSOR_RANGE;

      // low obstacle? body blocked but a low trace gets further
      pBot.sensor_low[i] = FALSE;
      if (d_body < BOT_SENSOR_RANGE)
      {
         float d_low = (tr_low.flFraction >= 1.0f) ? BOT_SENSOR_RANGE : tr_low.flFraction * BOT_SENSOR_RANGE;
         if (d_low > d_body + 20.0f)
            pBot.sensor_low[i] = TRUE;
      }

      pBot.sensor_dist[i] = d_body;

      // count how many directions are blocked close by
      if (d_body < 120.0f)
         blocked_sides++;
   }

   // straight ahead / left / right (rays are 30 degrees apart)
   pBot.sensor_fwd   = pBot.sensor_dist[0];
   pBot.sensor_left  = pBot.sensor_dist[3];
   pBot.sensor_right = pBot.sensor_dist[BOT_SENSOR_RAYS - 3];

   // boxed in? nothing open anywhere around us
   pBot.sensor_trapped = (blocked_sides >= BOT_SENSOR_RAYS - 2);
}

static void BotApplyAntiClump(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;
   if (!pEdict || FNullEnt(pEdict))
      return;

   Vector my = pEdict->v.origin;
   for (int i = 1; i <= gpGlobals->maxClients; i++)
   {
      edict_t *other = INDEXENT(i);
      if (!other || FNullEnt(other) || other == pEdict || other->free)
         continue;
      if (!IsAlive(other))
         continue;

      Vector d = my - other->v.origin;
      d.z = 0;
      float dist2 = d.x*d.x + d.y*d.y;
      if (dist2 < 0.001f || dist2 > 40.0f * 40.0f)
         continue;

      // If very close, bias strafe away to avoid getting stuck in a pile (helps with semiclip)
      Vector right = UTIL_AnglesToRight(pEdict->v.v_angle);
      float side = DotProduct(d.Normalize(), right);
      if (fabs(side) < 0.15f)
         side = (RANDOM_LONG2(0,1) ? 1.0f : -1.0f);
      pBot.f_strafe_direction = (side >= 0.0f) ? 1.0f : -1.0f;
      pBot.f_strafe_time = gpGlobals->time + 0.2f;
      if (pBot.f_move_speed < 120.0f)
         pBot.f_move_speed = 120.0f;
      return;
   }
}

static void BotThinkFinalizeMovement(bot_t &pBot)
{
   edict_t *pEdict = pBot.pEdict;
   float f_strafe_speed;

   // reduce piling up on other bots/players
   BotApplyAntiClump(pBot);

   // save the previous speed (for checking if stuck)
   pBot.f_prev_speed = pBot.f_move_speed;

   // full strafe if bot isn't moving much else
   if(pBot.f_move_speed == 0.0f)
      f_strafe_speed = 0.0;
   else if(pBot.f_move_speed <= 20.0f)
      f_strafe_speed = pBot.f_strafe_direction * pBot.f_max_speed;
   else
      f_strafe_speed = pBot.f_strafe_direction * pBot.f_move_speed;

   // normalize strafe and move to keep speed at normal level
   if(f_strafe_speed != 0.0f || pBot.f_move_speed != 0.0f)
   {
      Vector2D calc;

      calc.x = f_strafe_speed;
      calc.y = pBot.f_move_speed;

      calc = calc.Normalize() * (pBot.b_on_ladder || pBot.b_not_maxspeed ? pBot.f_move_speed : pBot.f_max_speed);

      f_strafe_speed = calc.x;
      pBot.f_move_speed = calc.y;

      if(0)
      {
         Vector v_angle = pEdict->v.v_angle;
         v_angle.x = 0;

         Vector v_right = UTIL_AnglesToRight(v_angle);
         Vector v_forward = UTIL_AnglesToForward(v_angle);

         Vector v_beam = v_forward * calc.y + v_right * calc.x;
         UTIL_DrawBeam(0, pEdict->v.origin, pEdict->v.origin + v_beam, 10, 2, 250, 50, 50, 200, 10);
      }
   }

   BotRunPlayerMove(pBot, pEdict->v.v_angle, pBot.f_move_speed,
                                f_strafe_speed, 0, pEdict->v.button, 0, (byte)pBot.msecval);
}


void BotThink( bot_t &pBot )
{
   edict_t *pEdict = pBot.pEdict;

   Vector v_diff;             // vector from previous to current location
   float moved_distance;      // length of v_diff vector (distance bot moved)

   pEdict->v.flags |= FL_THIRDPARTYBOT | FL_FAKECLIENT;

   if(pBot.name[0] == 0)  // name filled in yet?
      safe_strcopy(pBot.name, sizeof(pBot.name), STRING(pEdict->v.netname));
   if(pBot.userid <= 0)  // user id filled in yet?
      pBot.userid = GETPLAYERUSERID(pEdict);

   BotThinkUpdateFrameTiming(pBot);

   BotThinkUpdatePhysicsState(pBot);

   // refresh the local obstacle picture (shared by all movement decisions)
   BotUpdateSensors(pBot);

   // does bot need to say a message and time to say a message?
   if ((pBot.b_bot_say) && (pBot.f_bot_say < gpGlobals->time))
   {
      pBot.b_bot_say = FALSE;

      UTIL_HostSay(pEdict, 0, pBot.bot_say_msg);
   }

   // in intermission.. don't do anything, freeze bot
   if(g_in_intermission)
   {
      // endgame chat..
      if(!pBot.b_bot_endgame)
      {
         pBot.b_bot_endgame = TRUE;
         BotChatEndGame(pBot);
      }

      BotRunPlayerMove(pBot, pEdict->v.v_angle, 0, 0, 0, 0, 0, (byte)pBot.msecval);
      return;
   }

   // if the bot is dead, randomly press fire to respawn...
   if ((pEdict->v.health < 1) || (pEdict->v.deadflag != DEAD_NO))
   {
      if (pBot.need_to_initialize)
      {
         BotSpawnInit(pBot);

         pBot.need_to_initialize = FALSE;

         // A respawn means the round restarted - the engine's SVC_INTERMISSION flag
         // is never cleared by the engine, so clear it here or bots stay frozen forever.
         if (g_in_intermission)
            g_in_intermission = FALSE;

         // whine if killed
         BotChatWhine(pBot);
      }

      if (RANDOM_LONG2(1, 100) <= 50)
         pEdict->v.button = IN_ATTACK;

      BotRunPlayerMove(pBot, pEdict->v.v_angle, pBot.f_move_speed, 0, 0, pEdict->v.button, 0, (byte)pBot.msecval);

      return;
   }

   // random chatting
   BotChatTalk(pBot);

   // set this for the next time the bot dies so it will initialize stuff
   if (pBot.need_to_initialize == FALSE)
   {
      pBot.need_to_initialize = TRUE;
      pBot.f_bot_spawn_time = gpGlobals->time;
   }

   // don't do anything while blinded
   if (pBot.blinded_time > gpGlobals->time)
   {
      if (pBot.idle_angle_time <= gpGlobals->time)
      {
         pBot.idle_angle_time = gpGlobals->time + RANDOM_FLOAT2(0.5, 2.0);

         pEdict->v.ideal_yaw = pBot.idle_angle + RANDOM_FLOAT2(0.0, 60.0) - 30.0;

         BotFixIdealYaw(pEdict);
      }

      // turn towards ideal_yaw by yaw_speed degrees (slower than normal)
      BotChangeYaw( pBot, pEdict->v.yaw_speed / 2 );

      BotRunPlayerMove(pBot, pEdict->v.v_angle, pBot.f_move_speed, 0, 0, pEdict->v.button, 0, (byte)pBot.msecval);

      return;
   }
   else
   {
      pBot.idle_angle = pEdict->v.v_angle.y;
   }

   // set to max speed
   pBot.f_move_speed = pBot.f_max_speed;
   pBot.b_not_maxspeed = FALSE;

   if (pBot.f_speed_check_time <= gpGlobals->time)
   {
      // see how far bot has moved since the previous position...
      v_diff = pBot.v_prev_origin - pEdict->v.origin;
      moved_distance = v_diff.Length();

      // save current position as previous
      pBot.v_prev_origin = pEdict->v.origin;
      pBot.f_speed_check_time = gpGlobals->time + 0.2;
   }
   else
   {
      moved_distance = 2.0;
   }

   // if the bot is not underwater AND not in the air (or on ladder),
   // check if the bot is about to fall off high ledge or into water...
   if (!pBot.b_in_water && pBot.b_on_ground && !pBot.b_on_ladder &&
       (pBot.f_drop_check_time < gpGlobals->time))
   {
      pBot.f_drop_check_time = gpGlobals->time + 0.05;

      BotLookForDrop( pBot );
   }

   // reset pause time if being attacked
   if((gpGlobals->time - pBot.f_last_time_attacked) < 1.0f)
      pBot.f_pause_time = 0;

   // turn towards ideal_pitch by pitch_speed degrees
   BotChangePitch( pBot, pEdict->v.pitch_speed );

   // turn towards ideal_yaw by yaw_speed degrees
   BotChangeYaw( pBot, pEdict->v.yaw_speed );

   qboolean DidShootAtEnemy = BotThinkHandleEnemy(pBot);

   BotThinkHandleNavigation(pBot, DidShootAtEnemy, moved_distance);

   // Runtime self-repair and breadcrumb trail learning on successful objective paths.
   BotAutoWaypointRepairIfStuck(pBot, moved_distance);
   BotAutoWaypointBreadcrumbTrail(pBot, moved_distance);

   BotThinkAdjustSpeedForWaypoint(pBot);

   if (pBot.f_grenade_search_time <= gpGlobals->time)
   {
      pBot.f_grenade_search_time = gpGlobals->time + 0.1;

      // does the bot see any grenades laying/flying about?
      if (BotLookForGrenades( pBot ))
         pBot.f_grenade_found_time = gpGlobals->time;
   }

   if (pBot.f_grenade_found_time + 1.0 > gpGlobals->time)
   {
      // move backwards for 1.0 second after seeing a grenade...
      pBot.f_move_speed = -pBot.f_move_speed;
      pBot.f_strafe_direction = RANDOM_FLOAT2(0, 1) * (pBot.f_strafe_direction>=0?1:-1);

      // disable normal strafe code until we have cleared grenade
      pBot.f_strafe_time = gpGlobals->time + 2.0f;
   }

   BotDoStrafe(pBot);

   if (pBot.f_duck_time > gpGlobals->time)
      pEdict->v.button |= IN_DUCK;  // need to duck (crowbar attack, and random combat ducking)

   // is the bot "paused"? or longjumping?
   if (pBot.f_pause_time > gpGlobals->time || pBot.f_longjump_time > gpGlobals->time)
      pBot.f_move_speed = pBot.f_strafe_direction = 0;  // don't move while pausing

   BotDoRandomJumpingAndDuckingAndLongJumping(pBot, moved_distance);

   BotThinkFinalizeMovement(pBot);
}
