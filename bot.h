//
// JK_Botti - be more human!
//
// bot.h
//

#ifndef BOT_H
#define BOT_H

#include <ctype.h>
#include "safe_snprintf.h"

#include "compiler.h"


//
#define JKASSERT(_x_) \
    do { if (unlikely(!!(_x_))) UTIL_AssertConsolePrintf(__FILE__, #_x_, __LINE__); } while(0)


// number of rays each bot casts around itself to sense the local geometry
#define BOT_SENSOR_RAYS 12


// stuff for Win32 vs. Linux builds

#ifdef __linux__
#define Sleep sleep
#define stricmp strcasecmp
#define strcmpi strcasecmp
#define strnicmp strncasecmp
typedef int BOOL;
#endif


// for detecting submods
#define SUBMOD_HLDM 0
#define SUBMOD_SEVS 1
#define SUBMOD_BUBBLEMOD 2
#define SUBMOD_XDM 3
#define SUBMOD_OP4 4
#define SUBMOD_ARENA 5


// global defines
#define PLAYER_SEARCH_RADIUS (64 - 4.0)


// define a new bit flag for bot identification
#define FL_THIRDPARTYBOT (1 << 27)


// teamplay_gamerules.h
#define MAX_TEAMNAME_LENGTH     16
#define MAX_TEAMS               32
#define TEAMPLAY_TEAMLISTLENGTH (MAX_TEAMS*MAX_TEAMNAME_LENGTH)


#define LADDER_UNKNOWN  0
#define LADDER_UP       1
#define LADDER_DOWN     2

#define WANDER_LEFT  1
#define WANDER_RIGHT 2

#define RESPAWN_IDLE             1
#define RESPAWN_NEED_TO_RESPAWN  2
#define RESPAWN_IS_RESPAWNING    3

// waypoint goal types
#define WPT_GOAL_NONE        0
#define WPT_GOAL_HEALTH      1
#define WPT_GOAL_ARMOR       2
#define WPT_GOAL_WEAPON      3
#define WPT_GOAL_AMMO        4
#define WPT_GOAL_ITEM        5
#define WPT_GOAL_LOCATION    8
#define WPT_GOAL_TRACK_SOUND 9
#define WPT_GOAL_ENEMY       10
#define WPT_GOAL_FLAG        11
#define WPT_GOAL_FLAG_GOAL   12
#define WPT_GOAL_FLAG_RETURN 13
#define WPT_GOAL_FLAG_ESCORT 14
#define WPT_GOAL_FLAG_DEFEND 15

// trip mine behaviour (OP4)
#define BOT_TRIPMINE_MAX_PER_LIFE    2
#define BOT_TRIPMINE_COOLDOWN        20.0f
#define BOT_TRIPMINE_PICKUP_TIMEOUT  10.0f
#define BOT_TRIPMINE_PICKUP_RANGE    600.0f

// Bot personalities
#define PERSONALITY_NORMAL    0
#define PERSONALITY_CAMPER    1
#define PERSONALITY_SNIPER    2
#define PERSONALITY_FOLLOWER  3
#define PERSONALITY_CHATTERBOX 4
#define PERSONALITY_COUNT     5

// instant damage (from cbase.h)
#define DMG_CRUSH       (1 << 0) // crushed by falling or moving object
#define DMG_BURN        (1 << 3) // heat burned
#define DMG_FREEZE         (1 << 4) // frozen
#define DMG_FALL        (1 << 5) // fell too far
#define DMG_SHOCK       (1 << 8) // electric shock
#define DMG_DROWN       (1 << 14)   // Drowning
#define DMG_NERVEGAS    (1 << 16)   // nerve toxins, very bad
#define DMG_RADIATION      (1 << 18)   // radiation exposure
#define DMG_DROWNRECOVER   (1 << 19)   // drowning recovery
#define DMG_ACID        (1 << 20)   // toxic chemicals or acid burns
#define DMG_SLOWBURN    (1 << 21)   // in an oven
#define DMG_SLOWFREEZE     (1 << 22)   // in a subzero freezer


#define BOT_SKIN_LEN MAX_TEAMNAME_LENGTH
#define BOT_NAME_LEN 32

#define MAX_BOT_CHAT 100


typedef struct
{
   int    index;
   char * skin;
   char * name;
   int    skill;
   int    top_color;
   int    bottom_color;
} cfg_bot_record_t;

typedef struct breakable_list_s
{
   qboolean inuse;

   struct breakable_list_s * next;
   qboolean material_breakable;
   edict_t *pEdict;
} breakable_list_t;

typedef struct
{
   int  iId;     // weapon ID
   int  iClip;   // amount of ammo in the clip
   int  iAmmo1;  // amount of ammo in primary reserve
   int  iAmmo2;  // amount of ammo in secondary reserve
} bot_current_weapon_t;

typedef struct
{
   qboolean is_used;
   int userid;

   int cfg_bot_index;

   edict_t *pEdict;
   qboolean need_to_initialize;

   char name[BOT_NAME_LEN];
   char skin[BOT_SKIN_LEN];
   int bot_skill;
   int weapon_skill;

   float f_recoil;

   float f_kick_time;
   float f_create_time;
   float f_frame_time;
   float f_bot_spawn_time;

   int chat_percent;
   int taunt_percent;
   int whine_percent;
   int endgame_percent;
   int chat_tag_percent;
   int chat_drop_percent;
   int chat_swap_percent;
   int chat_lower_percent;

   double connect_time;
   double stay_time;

   qboolean b_on_ground;
   qboolean b_on_ladder;
   qboolean b_in_water;
   qboolean b_ducking;
   qboolean b_has_enough_ammo_for_good_weapon;
   qboolean b_only_has_weak_weapons;
   qboolean b_low_health;

   int eagle_secondary_state;

   // things from pev in CBasePlayer...
   float idle_angle;
   float idle_angle_time;
   float blinded_time;

   float f_frame_accumulator;

   float msecval;

   float f_max_speed;
   float f_prev_speed;
   float f_speed_check_time;
   Vector v_prev_origin;

   float f_find_item;
   edict_t *pBotPickupItem;

   int ladder_dir;
   float f_start_use_ladder_time;
   float f_end_use_ladder_time;
   qboolean  waypoint_top_of_ladder;

   float f_wall_check_time;
   float f_wall_on_right;
   float f_wall_on_left;
   float f_dont_avoid_wall_time;
   float f_look_for_waypoint_time;
   float f_jump_time;
   float f_drop_check_time;

   int wander_dir;
   qboolean b_not_maxspeed;
   float f_move_direction;
   float f_strafe_direction;  // 0 = none, negative = left, positive = right
   float f_strafe_time;
   float f_exit_water_time;

   Vector waypoint_origin;
   float f_waypoint_time;
   int curr_waypoint_index;
   int prev_waypoint_index[5];
   float f_random_waypoint_time;
   int waypoint_goal;
   float f_waypoint_goal_time;
   float prev_waypoint_distance;
   int wpt_goal_type;
   int trace_last_stuck_wpt;         // dedup: last wpt logged for stuck trace
   qboolean b_narrow_path;           // currently on narrow geometry (ramp, bridge, cliff)
   Vector v_prev_waypoint_origin;    // previous waypoint origin for path-following steering
   edict_t *pTrackSoundEdict;        // used when wpt_goal_type == WPT_GOAL_TRACK_SOUND
   float f_track_sound_time;         // how long we track sound?

#define EXCLUDE_POINTS_COUNT 10
   int exclude_points[EXCLUDE_POINTS_COUNT+1];  // ten item locations + 1 null

   float f_last_item_found;

   edict_t *pBotEnemy;
   float f_bot_see_enemy_time;
   Vector v_bot_see_enemy_origin;
   float f_next_find_visible_sound_enemy_time;

   float f_last_time_attacked;

   edict_t *killer_edict;
   qboolean  b_bot_say;
   float f_bot_say;
   char  bot_say_msg[256];
   float f_bot_chat_time;
   qboolean b_bot_endgame;

   float f_duck_time;

   float f_random_jump_time;
   float f_random_jump_duck_time;
   float f_random_jump_duck_end;
   float f_random_duck_time;
   int prev_random_type;

   qboolean b_longjump;
   float f_combat_longjump;
   qboolean b_combat_longjump;
   float f_longjump_time;
   qboolean b_longjump_do_jump;

   float f_sniper_aim_time;

   float f_shoot_time;
   float f_primary_charging;
   float f_secondary_charging;
   float f_satchel_detonate_time;  // >0 = satchels deployed, value = force-detonate deadline
   float f_satchel_check_time;     // throttle for proximity checks
   qboolean b_satchel_detonating;  // TRUE = committed to detonation, waiting for weapon switch
   int   i_satchel_retry_count;    // failed satchel weapon switches (give up after a few tries)
   int   charging_weapon_id;
   float f_grenade_search_time;
   float f_grenade_found_time;
   int current_weapon_index;
   float current_opt_distance;

   float f_move_speed;
   float f_pause_time;
   float f_pause_look_time;
   float f_sound_update_time;

   qboolean  b_see_tripmine;
   qboolean  b_shoot_tripmine;
   Vector v_tripmine;
   edict_t *tripmine_edict;

   // trip mine deployment (OP4)
   int   i_tripmine_deployed;   // mines deployed this life
   float f_tripmine_time;       // next allowed deployment time
   float f_tripmine_pickup_time;// next allowed attempt to fetch a mine pickup
   int   i_tripmine_state;      // 0 = idle, 1 = switching to mine, 2 = throwing
   float f_tripmine_state_time; // when the current state was entered
   edict_t *pTripminePickup;    // trip mine pickup the bot is walking to

   qboolean  b_use_health_station;
   float f_use_health_time;
   qboolean  b_use_HEV_station;
   float f_use_HEV_time;

   qboolean  b_use_button;
   float f_use_button_time;
   qboolean  b_lift_moving;

   Vector v_use_target;

   int   logo_percent;
   qboolean  b_spray_logo;
   float f_spray_logo_time;
   char  logo_name[16];
   int   top_color;
   int   bottom_color;

   float f_reaction_target_time;  // time when enemy targeting starts

   float f_weaponchange_time;

   float f_current_hearing_sensitivity;

   qboolean b_set_special_shoot_angle;
   float f_special_shoot_angle;

   bot_current_weapon_t current_weapon;  // one current weapon for each bot
   int m_rgAmmo[MAX_AMMO_SLOTS];  // total ammo amounts (1 array for each bot)

   // CTF powerups / flagrunner state
   int ctf_powerup;
   float f_ctf_powerup_time;
   float f_ctf_last_cap_time; // time bot last capped, used to force push to enemy base
   qboolean b_was_carrying_enemy_flag; // track cap transition
   int ctf_path[16]; // remembered waypoints toward enemy flag (for retracing)
   int ctf_path_len;
   float f_ctf_stuck_time; // time bot got stuck with flag

   // local obstacle sensors (rays cast around the bot each think frame)
   float sensor_dist[BOT_SENSOR_RAYS];      // distance to obstacle per ray
   qboolean sensor_low[BOT_SENSOR_RAYS];    // obstacle is low (step/jump over)
   float sensor_fwd;                         // free distance straight ahead
   float sensor_left;                        // free distance to the left
   float sensor_right;                       // free distance to the right
   qboolean sensor_trapped;                  // boxed in on all sides

   // personality / CTF join state
   int personality;
   qboolean ctf_team_sent;
   qboolean ctf_class_sent;
   int ctf_class_retries;
   float ctf_join_retry_time;
   int ctf_desired_team; // 1 or 2, 0 = none
   int ctf_desired_class; // 1..7 for OP4 CTF classes
   int ctf_role; // 0=attacker, 1=defender

   // follow command state
   edict_t *pFollowTarget;
   qboolean b_following;
   float f_follow_command_time;

   // direct movement fallback (no-waypoint hone-in for follow/CTF)
   qboolean b_direct_move;
   Vector v_direct_move_goal;
   float f_direct_move_block_time; // last time direct move was blocked by a wall

   // bad ladder approach memory (auto-avoid wrong-side/backside ladder routes)
   int bad_ladder_wpt[4];
   float f_bad_ladder_wpt_until[4];
   int ladder_approach_wpt;
   float f_ladder_approach_start;
} bot_t;

#define BOT_CTF_POWERUP_NONE          0
#define BOT_CTF_POWERUP_BACKPACK      1  // item_ctfbackpack
#define BOT_CTF_POWERUP_REGENERATION  2  // item_ctfregeneration
#define BOT_CTF_POWERUP_PORTABLEHEV   3  // item_ctfportablehev
#define BOT_CTF_POWERUP_LONGJUMP      4  // item_ctflongjump
#define BOT_CTF_POWERUP_ACCELERATOR   5  // item_ctfaccelerator

// flagrunner mode: 0 off, 1 auto (learned maps), 2 demo/truce
extern int bot_ctf_flagrunner_mode;
extern int bot_ctf_flagrunner_learn_captures;
extern int bot_ctf_flagrunner_announce;
extern int bot_ctf_max_flag_attackers;
extern int bot_auto_gen_waypoints;
extern int bot_ctf_navigation;
extern int bot_ctf_tripmine;   // 1 = bots may deploy trip mines when defending
extern qboolean g_is_ctf_map;

qboolean BotCTFFlagRunnerActive(void);
qboolean BotCTFFlagRunnerDemoTruce(void);
void BotOnBotCaptureFlag(bot_t &pBot);
void BotHandleLoggedMessage(const char *msg);

extern int jk_botti_ctf_team_mode; // 0=auto/default, 1=alternating balance, etc.
const char *BotPersonalityName(int personality);

#define MAX_TEAMS 32
#define MAX_TEAMNAME_LENGTH 16

#define MAX_FLAGS  5

typedef struct {
   edict_t *edict;
   int  team_no;
} FLAG_S;

#define MAX_BACKPACKS 100

typedef struct {
   edict_t *edict;
   int  armor;   // 0=none
   int  health;  // 0=none
   int  ammo;    // 0=none
   int  team;    // 0=all, 1=Blue, 2=Red, 3=Yellow, 4=Green
} BACKPACK_S;


#define MAX_SKINS 200

typedef struct
{
   qboolean skin_used;
   char model_name[32];
   char bot_name[32];
} skin_t;

typedef struct
{
   qboolean can_modify;
   char text[81];
} bot_chat_t;

typedef struct
{
   char identification[4];    // should be WAD2 (or 2DAW) or WAD3 (or 3DAW)
   int  numlumps;
   int  infotableofs;
} wadinfo_t;

typedef struct
{
   int  filepos;
   int  disksize;
   int  size;              // uncompressed
   char type;
   char compression;
   char pad1, pad2;
   char name[16];          // must be null terminated
} lumpinfo_t;

extern bot_t bots[32];

// Goal selection (follow/CTF/items) defined in bot_navigate.cpp
void BotFindWaypointGoal( bot_t &pBot );
qboolean BotFindWaypointGoalTrackSound(bot_t &pBot, edict_t *&pTrackSoundEdict, int &index, float &mindistance, int &goal_type);
void BotFindWaypointGoalSearchHealthArmor(bot_t &pBot, int &index, float &mindistance, int &goal_type);
void BotFindWaypointGoalSearchWeaponAmmo(bot_t &pBot, int &index, float &mindistance, int &goal_type);

// Name selection (defined in bot.cpp)
void BotNameBagReset(void);

// CTF team detection (defined in bot_navigate.cpp and bot_combat.cpp)
int BotCTFGetBotTeamNum(edict_t *pEdict);
int BotCTFGetPlayerTeamNum(edict_t *pEdict);
int BotCTFGetFlagTeamNum(edict_t *pFlag);
edict_t *BotCTFGetFlagCarrier(edict_t *pFlag);
void BotCTFResetFlagTeams(void);
extern int submod_id;
extern int m_spriteTexture;

//void UpdateClientData(const struct edict_s *ent, int sendweapons, struct clientdata_s *cd);

#include "util.h"
#include "bot_func.h"
#include "bot_inline_funcs.h"

#endif // BOT_H
