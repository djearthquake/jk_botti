//
// JK_Botti - be more human!
//
// waypoint.cpp
//

#include <string.h>

#ifndef __linux__
#include <io.h>
#endif

#include <fcntl.h>

#include <sys/stat.h>

#include <malloc.h>

#include <extdll.h>
#include <dllapi.h>
#include <h_export.h>
#include <meta_api.h>

#include "bot.h"
#include "waypoint.h"
#include "bot_weapons.h"
#include "player.h"

#define Z_PREFIX
#include "zlib/zlib.h"


extern int m_spriteTexture;


// waypoints with information bits (flags)
WAYPOINT waypoints[MAX_WAYPOINTS];

// number of waypoints currently in use
int num_waypoints;

// declare the array of head pointers to the path structures...
PATH paths[MAX_WAYPOINTS];

// time that this waypoint was displayed (while editing)
float wp_display_time[MAX_WAYPOINTS];

// Collect max half of total waypoints
WAYPOINT spawnpoints[MAX_WAYPOINTS / 2];
int num_spawnpoints = 0;

// memory storage for matrix arrays
unsigned short waypoint_matrix_mem_array_shortest_path[MAX_WAYPOINT_MATRIX];
unsigned short waypoint_matrix_mem_array_from_to_array[MAX_WAYPOINT_MATRIX];

// debuging settings
qboolean g_waypoint_on = FALSE;
qboolean g_path_waypoint = FALSE;

//
static Vector block_list[MAX_WAYPOINTS];
static int block_list_endlist = 0;
static const int block_list_size = MAX_WAYPOINTS;

//
qboolean g_waypoint_paths = FALSE;  // have any paths been allocated?
qboolean g_auto_waypoint = TRUE;
qboolean g_path_waypoint_enable = TRUE;
qboolean g_waypoint_updated = FALSE;
qboolean g_waypoint_testing = FALSE;
float f_path_time = 0.0;
int g_lifts_added = 0;

unsigned int route_num_waypoints;
unsigned short *shortest_path = NULL;
unsigned short *from_to = NULL;
BOOL wp_matrix_initialized = FALSE;
BOOL wp_matrix_save_on_mapend = FALSE;

//
static qboolean WaypointReachable(const Vector &v_src, const Vector &v_dest, const int reachable_flags);
static void WaypointSlowFloydsStop(void);
static void WaypointRouteInit(qboolean ForceRebuild);


//
static qboolean WaypointIsRouteValid(int src, int dest)
{
   if(unlikely(!wp_matrix_initialized) ||
      unlikely(from_to == NULL) ||
      unlikely(src < 0) ||
      unlikely(dest < 0) ||
      unlikely(src >= (int)route_num_waypoints) ||
      unlikely(dest >= (int)route_num_waypoints))
      return(FALSE);

   return(TRUE);
}


//
static void WaypointAddBlock(const Vector &origin)
{
   if(block_list_endlist == block_list_size)
   {
      return;
   }

   block_list[block_list_endlist++] = origin;
}

//
static qboolean WaypointInBlockRadius(const Vector &origin)
{
   TraceResult tr;

   for(int i = 0; i < block_list_endlist; i++)
   {
      // if distance is enough, don't block
      if((block_list[i] - origin).Length() > 800.0f)
         continue;

      // within block distance check if visible
      UTIL_TraceMove( block_list[i], origin, ignore_monsters, NULL, &tr );

      // block visible
      if(tr.fStartSolid || tr.fAllSolid || tr.flFraction > 0.999999f)
         return(TRUE);
   }

   return(FALSE);
}


#ifdef _DEBUG
static void WaypointDebug(void)
{
   int y = 1, x = 1;

   FILE *fp=fopen("jk_botti.txt","a");
   fprintf(fp,"WaypointDebug: LINKED LIST ERROR!!!\n");
   fclose(fp);

   x = x - 1;  // x is zero
   y = y / x;  // cause an divide by zero exception

   return;
}
#endif


static inline int GetReachableFlags(int i1, int i2)
{
   return((waypoints[i1].flags | waypoints[i2].flags) & (W_FL_LADDER | W_FL_CROUCH));
}


static inline int GetReachableFlags(edict_t * pEntity, int i1)
{
   int flags = waypoints[i1].flags & (W_FL_LADDER | W_FL_CROUCH);

   if(FNullEnt(pEntity))
      return(flags);

   if(pEntity->v.flags & FL_DUCKING)
      flags |= W_FL_CROUCH;

   if(pEntity->v.movetype == MOVETYPE_FLY)
      flags |= W_FL_LADDER;

   return(flags);
}


static inline int GetReachableFlags(int i1, edict_t * pEntity)
{
   return(GetReachableFlags(pEntity, i1));
}


// free the linked list of waypoint path nodes...
static void WaypointFree(void)
{
   // no linked list anymore
   for(int i=0; i < MAX_WAYPOINTS; i++)
   {
      memset(&paths[i], 0, sizeof(paths[i]));
   }
}


// initialize the waypoint structures...
void WaypointInit(void)
{
   int i;

   // A matrix calculation may still be running for the previous map or
   // waypoint set. Stop it before clearing the matrix pointers below.
   WaypointSlowFloydsStop();

   // have any waypoint path nodes been allocated yet?
   if (g_waypoint_paths)
      WaypointFree();  // must free previously allocated path memory

   shortest_path = NULL;
   from_to = NULL;
   wp_matrix_initialized = FALSE;

   memset(waypoints, 0, sizeof(waypoints));

   for (i=0; i < MAX_WAYPOINTS; i++)
   {
      wp_display_time[i] = 0.0;
      memset(&paths[i], 0, sizeof(paths[i]));  // no paths allocated yet
   }

   f_path_time = 0.0;  // reset waypoint path display time

   num_waypoints = 0;

   for(i = 0; i < 32; i++)
      players[i].last_waypoint = -1;

   memset(&spawnpoints, 0, sizeof(spawnpoints));
   num_spawnpoints = 0;

   memset(block_list, 0, sizeof(block_list));
   block_list_endlist = 0;

   g_lifts_added = 0;
}


static void WaypointAddPath(short int add_index, short int path_index)
{
   int i;

   if((waypoints[add_index].flags | waypoints[path_index].flags) & W_FL_DELETED)
   {
      UTIL_ConsolePrintf("%s", "Tried to add path to deleted waypoint!");
      return;
   }

   PATH &p = paths[add_index];

   for(i = 0; i < p.last_idx_used; i++)
   {
      if(p.index[i] == -1 || p.index[i] == path_index)
      {
         p.index[i] = path_index;
         return;
      }
   }

   if(i >= MAX_PATH_INDEX)
      return;

   p.index[p.last_idx_used++] = path_index;
}


static void WaypointDeletePath(short int path_index, short int del_index)
{
   int i;
   PATH &p = paths[path_index];

   for(i = 0; i < p.last_idx_used; i++)
   {
      if(p.index[i] == del_index)
         p.index[i] = -1;
   }
}


static void WaypointDeletePath(short int del_index)
{
   int i;

   // search all paths for this index...
   for (i=0; i < num_waypoints; i++)
      WaypointDeletePath(i, del_index);
}


// find a path from the current waypoint. (path_index MUST be -1 on the
// initial call. subsequent calls will return other paths if they exist.)
int WaypointFindPath(int &path_index, int waypoint_index)
{
   if (waypoint_index < 0 || waypoint_index >= MAX_WAYPOINTS)
   {
      path_index = 0;
      return -1;
   }

   PATH &p = paths[waypoint_index];
   if (path_index < -1)
      path_index = -1;

   while(++path_index < p.last_idx_used)
   {
      if (path_index < 0 || path_index >= MAX_PATH_INDEX)
         break;
      if (p.index[path_index] != -1)
         return p.index[path_index];
   }

   return -1;
}


// calculate all the paths to this waypoint
static void WaypointMakePathsWith(int index)
{
   // calculate all the paths to this new waypoint
   if(!g_path_waypoint_enable)
      return;

   for (int i=0; i < num_waypoints; i++)
   {
      if (i == index)
         continue;  // skip the waypoint that was just added

      if (waypoints[i].flags & (W_FL_DELETED | W_FL_AIMING))
         continue;  // skip any aiming waypoints

      // don't allow paths TO lift-end
      if(!(waypoints[i].flags & W_FL_LIFT_END))
      {
         // check if the waypoint is reachable from the new one (one-way)
         if ( WaypointReachable(waypoints[index].origin, waypoints[i].origin, GetReachableFlags(index, i)))
         {
            WaypointAddPath(index, i);
         }
      }

      // don't allow paths TO lift-end
      if(!(waypoints[index].flags & W_FL_LIFT_END))
      {
         // check if the new one is reachable from the waypoint (other way)
         if ( WaypointReachable(waypoints[i].origin, waypoints[index].origin, GetReachableFlags(i, index)))
         {
            WaypointAddPath(i, index);
         }
      }
   }
}


// Find a free (deleted) waypoint slot, or use end of array. Returns -1 if full.
static int WaypointFindFreeSlot(int exclude_index = -1)
{
   int index = 0;

   while (index < num_waypoints)
   {
      if ((waypoints[index].flags & W_FL_DELETED) && index != exclude_index)
         break;

      index++;
   }

   if (index >= MAX_WAYPOINTS)
      return -1;

   return index;
}


// Trace item to ground, check standing room, set CROUCH flag if needed.
// Returns FALSE if stuck in world.
static qboolean CollectMapSpawnItemsCheckGround(edict_t *pSpawn, const Vector &EntOrigin, Vector &SpawnOrigin, int &flags)
{
   TraceResult tr;
   // Ignore the object itself: its own model would otherwise make the trace
   // start solid (the CTF base model sits right on the spawn origin) and the
   // object would never get a waypoint.
   UTIL_TraceHull( EntOrigin + Vector(0, 0, 36 / 2), EntOrigin - Vector( 0, 0, 10240 ),
      ignore_monsters, head_hull, pSpawn, &tr );

   //stuck in world?
   if(tr.fStartSolid || tr.fAllSolid)
   {
      //UTIL_ConsolePrintf("stuck in world\n");
      return FALSE;
   }

   SpawnOrigin = tr.vecEndPos - Vector(0, 0, 36 / 2) + Vector(0, 0, 72 / 2);

   // Check if there is enough space to stand
   TraceResult tr2;
   UTIL_TraceHull( SpawnOrigin, SpawnOrigin + Vector(0, 0, 1),
      ignore_monsters, human_hull, pSpawn, &tr2 );

   if(tr2.fStartSolid || tr2.flFraction < 1.0f)
   {
      // Not enough space, make this duck waypoint
      SpawnOrigin = tr.vecEndPos;
      flags |= W_FL_CROUCH;

      //UTIL_ConsolePrintf("adding crouch waypoint\n");
   }

   return TRUE;
}


// Search existing spawnpoints within 50 units matching crouch status.
// Returns index or -1.
static int CollectMapSpawnItemsFindDuplicate(const Vector &SpawnOrigin, int flags)
{
   for(int i = 0; i < num_spawnpoints; i++)
   {
      if((flags & W_FL_CROUCH) != (spawnpoints[i].flags & W_FL_CROUCH))
         continue;

      // A flag and its base stand on the very same spot - they must not be
      // merged, otherwise the waypoint would carry both team numbers.
      const int flag_bits = W_FL_FLAG | W_FL_FLAG_GOAL;
      if((flags & flag_bits) != (spawnpoints[i].flags & flag_bits))
         continue;

      if((spawnpoints[i].origin - SpawnOrigin).Length() < 50.0)
         return i;
   }

   return -1;
}


// Called when map-objects spawn
void CollectMapSpawnItems(edict_t *pSpawn)
{
   const char *classname = (const char *)STRING(pSpawn->v.classname);
   int flags = 0;
   Vector SpawnOrigin;
   int itemflag = 0;
   static Vector CheckOffset;
   static int wall_count, wall_updated;
   static BOOL offset_set = FALSE;
   static const Vector offsets[8] = { Vector(60, 0, 0), Vector(0, 60, 0), Vector(-60, 0, 0), Vector(0, -60, 0), Vector(42, 42, 0), Vector(42, -42, 0), Vector(-42, 42, 0), Vector(-42, -42, 0) };

   if(num_spawnpoints >= MAX_WAYPOINTS / 2)
      return;

   Vector EntOrigin = pSpawn->v.origin;

   if (strncmp("item_health", classname, 11) == 0)
      flags |= W_FL_HEALTH;
   else if (strncmp("item_battery", classname, 12) == 0)
      flags |= W_FL_ARMOR;
   else if ((itemflag = GetAmmoItemFlag(classname)) != 0)
      flags |= W_FL_AMMO;
   else if ((itemflag = GetWeaponItemFlag(classname)) != 0 && (pSpawn->v.owner == NULL))
      flags |= W_FL_WEAPON;
   else if (strcmp("item_longjump", classname) == 0)
      flags |= W_FL_LONGJUMP;
   else if (strcmp("item_ctfflag", classname) == 0)
   {
      flags |= W_FL_FLAG;
      // Both flags use the same model, so the team has to come from the
      // resolver (it uses the base the flag stands on).
      itemflag = BotCTFGetFlagTeamNum(pSpawn);
      if (itemflag != 1 && itemflag != 2)
         itemflag = (STRING(pSpawn->v.model) && strstr(STRING(pSpawn->v.model), "mil_")) ? 2 : 1;
   }
   else if (strcmp("item_ctfbase", classname) == 0)
   {
      flags |= W_FL_FLAG_GOAL;

      // The flag sits on its base, so the nearest flag tells us which team
      // this base belongs to. Using the model name is not reliable (it can be
      // the same for both teams, which would swap the base waypoints).
      edict_t *pFlag = NULL;
      edict_t *pNearest = NULL;
      float best = 1.0e30f;

      while ((pFlag = UTIL_FindEntityByClassname(pFlag, "item_ctfflag")) != NULL)
      {
         float d = (pFlag->v.origin - pSpawn->v.origin).Length();
         if (d < best)
         {
            best = d;
            pNearest = pFlag;
         }
      }

      if (pNearest && best < 400.0f)
         itemflag = BotCTFGetFlagTeamNum(pNearest);
      else
      {
         const char *mdl = STRING(pSpawn->v.model);
         itemflag = (mdl && strstr(mdl, "mil_")) ? 2 : 1;
      }

      if (itemflag != 1 && itemflag != 2)
         itemflag = 1;
   }
   else
   {
      // check for func_recharge and func_healthcharger
      if(strncmp("func_recharge", classname, 13) == 0 || strncmp("func_healthcharger", classname, 18) == 0)
      {
         flags |= (classname[5] == 'r') ? W_FL_ARMOR : W_FL_HEALTH;

         if(offset_set)
         {
            // check if there is room around charger
            EntOrigin = VecBModelOrigin(pSpawn) + CheckOffset;
         }
         else
         {
            wall_count = 0;
            wall_updated = 0;

            // check if there is room around charger
            for(int i = 0; i < 8; i++)
            {
               CheckOffset = offsets[i];
               offset_set = TRUE;
               CollectMapSpawnItems(pSpawn);
               offset_set = FALSE;
            }

            //UTIL_ConsolePrintf("Total %d waypoints add around %s and %d waypoints updated with new flags\n", wall_count, classname, wall_updated);

            return;
         }
      }
      else
         return;
   }

   if(!CollectMapSpawnItemsCheckGround(pSpawn, EntOrigin, SpawnOrigin, flags))
   {
      if (flags & W_FL_FLAG_GOAL)
         UTIL_ConsolePrintf("jk_botti: base ground check failed for %s at %.0f,%.0f,%.0f\n",
            classname, EntOrigin.x, EntOrigin.y, EntOrigin.z);
      return;
   }

   int dup = CollectMapSpawnItemsFindDuplicate(SpawnOrigin, flags);
   if(dup >= 0)
   {
      spawnpoints[dup].flags |= flags;
      spawnpoints[dup].itemflags |= itemflag;

      wall_updated++;
      return;
   }

   // Add new
   spawnpoints[num_spawnpoints].origin = SpawnOrigin;
   spawnpoints[num_spawnpoints].flags = flags | W_FL_SPAWNADD;
   spawnpoints[num_spawnpoints].itemflags = itemflag;
   num_spawnpoints++;

   wall_count++;
}


//
void WaypointAddSpawnObjects(void)
{
   int index;
   int i,j;
   qboolean done;
   int count = 0;
   int flags_updated = 0;
   int itemflags_updated = 0;

   if (!g_auto_waypoint || num_spawnpoints == 0)
      return;

   // Map objects are added when present (plugins/admins can change or remove
   // items per map load). The generator aims for a minimal graph overall.

   for(i = 0; i < num_spawnpoints; i++)
   {
      done = FALSE;

      // Check if there is waypoint near already
      for(j = 0; j < num_waypoints; j++) {
         if (!(waypoints[j].flags & (W_FL_DELETED | W_FL_AIMING)))
         {
            if((waypoints[j].origin - spawnpoints[i].origin).Length() < 50.0)
            {
               // A flag and its base stand on the very same spot. They must
               // not be merged into one waypoint, otherwise the waypoint would
               // carry the team numbers of both teams.
               const int flag_bits = W_FL_FLAG | W_FL_FLAG_GOAL;
               if (((waypoints[j].flags & flag_bits) != (spawnpoints[i].flags & flag_bits)) &&
                   ((waypoints[j].flags & flag_bits) || (spawnpoints[i].flags & flag_bits)))
                  continue;   // different kind of object - use a new waypoint

               // Merge flags into an existing nearby waypoint.
               if(waypoints[j].flags != spawnpoints[i].flags)
                  flags_updated++;
               if(waypoints[j].itemflags != spawnpoints[i].itemflags)
                  itemflags_updated++;

               waypoints[j].flags |= spawnpoints[i].flags;
               waypoints[j].itemflags |= spawnpoints[i].itemflags;
               done = TRUE;
            }
         }
      }

      if(done)
         continue;

      index = WaypointFindFreeSlot();
      if (index < 0) // out of space
         break;

      waypoints[index].flags = spawnpoints[i].flags;
      waypoints[index].itemflags = spawnpoints[i].itemflags;

      // store the origin (location) of this waypoint
      waypoints[index].origin = spawnpoints[i].origin;

      // set the time that this waypoint was originally displayed...
      wp_display_time[index] = 0.0;

      // increment total number of waypoints if adding at end of array...
      if (index == num_waypoints)
         num_waypoints++;

      count++;

      // calculate all the paths to this new waypoint
      WaypointMakePathsWith(index);
   }

   if(count || flags_updated || itemflags_updated)
   {
      UTIL_ConsolePrintf("Added total %d map-object based waypoints and updated flags for %d!\n", count, flags_updated + itemflags_updated);

      g_waypoint_updated = !!count;
   }

   num_spawnpoints = 0;
   memset(&spawnpoints, 0, sizeof(spawnpoints));

   if(g_lifts_added || count)
   {
      WaypointSlowFloydsStop();

      shortest_path = NULL;
      from_to = NULL;

      wp_matrix_initialized = FALSE;

      WaypointRouteInit(TRUE);
   }
}


//
void WaypointAddLift(edict_t * pent, const Vector &start, const Vector &end)
{
   int index_start, index_end;

   if(end.z - start.z < 16.0f)
      return;

   TraceResult tr;
   Vector origin = VecBModelOrigin(pent);

   Vector move = end - start;

   // test if this is trap
   Vector stand_start = Vector(origin.x, origin.y, pent->v.absmax.z + 72/2);
   Vector stand_end = stand_start + move;

   UTIL_TraceDuck(stand_start, stand_end, ignore_monsters, NULL, &tr);

   if(tr.fAllSolid || tr.fStartSolid || tr.flFraction < 1.0f)
      return;

   // Detect if waypoints already exists for this lift
   for(int i = 0; i < num_waypoints; i++)
   {
      if(waypoints[i].flags & W_FL_DELETED)
         continue;

      //check start point
      if(waypoints[i].flags & W_FL_LIFT_START)
      {
         if((stand_start - waypoints[i].origin).Length() < 100.0f)
            return;
      }

      //check end point
      if(waypoints[i].flags & W_FL_LIFT_END)
      {
         if((stand_end - waypoints[i].origin).Length() < 100.0f)
            return;
      }
   }

   // Get two free waypoint indexes
   index_start = WaypointFindFreeSlot();
   if (index_start < 0) // out of space
      return;

   // increment total number of waypoints if adding at end of array...
   if (index_start == num_waypoints)
      num_waypoints++;

   index_end = WaypointFindFreeSlot(index_start);
   if (index_end < 0) // out of space
      return;

   // increment total number of waypoints if adding at end of array...
   if (index_end == num_waypoints)
      num_waypoints++;

   // Add waypoints (W_FL_LIFT_START -> W_FL_LIFT_END)
   waypoints[index_start].origin = stand_start;
   waypoints[index_start].flags = W_FL_LIFT_START;
   waypoints[index_start].itemflags = 0;

   waypoints[index_end].origin = stand_end;
   waypoints[index_end].flags = W_FL_LIFT_END;
   waypoints[index_end].itemflags = 0;

   // Add one way path
   WaypointAddPath(index_start, index_end);

   // Make path links with start point
   WaypointMakePathsWith(index_start);

   // Move lift to upper position and make path links with end point
   SET_ORIGIN(pent, end);
   WaypointMakePathsWith(index_end);
   SET_ORIGIN(pent, start);

   // done
   g_lifts_added++;
   g_waypoint_updated = TRUE;

   if(0)
   {
      UTIL_ConsolePrintf("%s\n", STRING(pent->v.classname));
      UTIL_ConsolePrintf(" - start : %4.1f, %4.1f, %4.1f", start.x, start.y, start.z);
      UTIL_ConsolePrintf(" - end   : %4.1f, %4.1f, %4.1f", end.x, end.y, end.z);
      UTIL_ConsolePrintf(" - move  : %4.1f, %4.1f, %4.1f", move.x, move.y, move.z);
      UTIL_ConsolePrintf(" - origin: %4.1f, %4.1f, %4.1f\n", origin.x, origin.y, origin.z);
   }
}


// find the nearest waypoint to the source postition and return the index
int WaypointFindNearest(const Vector &v_origin, const Vector &v_offset, edict_t *pEntity, float range, qboolean b_traceline)
{
   int index, min_index;
   float distance;
   float min_distance;
   TraceResult tr;

   if (num_waypoints < 1)
      return -1;

   // find the nearest waypoint...

   min_index = -1;
   min_distance = 99999.0;

   for (index=0; index < num_waypoints; index++)
   {
      if (waypoints[index].flags & W_FL_DELETED)
         continue;  // skip any deleted waypoints

      if (waypoints[index].flags & W_FL_AIMING)
         continue;  // skip any aiming waypoints

      distance = (waypoints[index].origin - v_origin).Length();

      if ((distance < min_distance) && (distance < range))
      {
         // if waypoint is visible from source position...
         if(b_traceline)
            UTIL_TraceLine( v_origin + v_offset, waypoints[index].origin, ignore_monsters, pEntity->v.pContainingEntity, &tr );
         else
            UTIL_TraceMove( v_origin + v_offset, waypoints[index].origin, ignore_monsters, pEntity->v.pContainingEntity, &tr );

         if (tr.flFraction > 0.999999f)
         {
            min_index = index;
            min_distance = distance;
         }
      }
   }

   return min_index;
}


//
int WaypointFindNearestGoal(edict_t *pEntity, int src, int flags, int itemflags, int exclude[], float range, const Vector *pv_src)
{
   int index, min_index;
   float distance, min_distance;

   if (num_waypoints < 1)
      return -1;

   // find the nearest waypoint with the matching flags...

   min_index = -1;

   if(pv_src != NULL)
   {
      JKASSERT(src != -1);
      min_distance = 99999;
   }
   else
      min_distance = WAYPOINT_UNREACHABLE;

   for (index=0; index < num_waypoints; index++)
   {
      if (index == src)
         continue;  // skip the source waypoint

      if (waypoints[index].flags & (W_FL_DELETED | W_FL_AIMING))
         continue;  // skip any deleted && aiming waypoints

      if (flags && !(waypoints[index].flags & flags))
         continue;  // skip this waypoint if the flags don't match

      if (itemflags && !(waypoints[index].itemflags & itemflags))
          continue;  // skip this weapoint if no match for itemflags

      if (exclude != NULL)
      {
         int exclude_index = 0;
         while (exclude[exclude_index] != -1)
         {
            if (index == exclude[exclude_index])
               break;  // found a match, break out of while loop

            exclude_index++;
         }

         if (exclude[exclude_index] != -1 && index == exclude[exclude_index])
            continue;  // skip any index that matches exclude list
      }

      if (waypoints[index].flags & (W_FL_LONGJUMP | W_FL_HEALTH | W_FL_ARMOR | W_FL_AMMO | W_FL_WEAPON))
      {
         edict_t *wpt_item = WaypointFindItem(index);
         if ((wpt_item == NULL) || (wpt_item->v.effects & EF_NODRAW) || (wpt_item->v.frame > 0))
            continue;
      }

      if (pv_src != NULL)
         distance = (waypoints[index].origin - *pv_src).Length();
      else
         distance = WaypointDistanceFromTo(src, index);

      if (range > 0.0f && distance >= range)
         continue;

      if (distance < min_distance)
      {
         min_index = index;
         min_distance = distance;
      }
   }

   return min_index;
}


//
int WaypointFindRandomGoal(int *out_indexes, int max_indexes, edict_t *pEntity, int flags, int itemflags, int exclude[])
{
   int index;
   int * indexes;
   int count = 0;

   if (num_waypoints < 1 || max_indexes <= 0 || out_indexes == NULL)
      return 0;

   indexes = (int*)alloca(sizeof(int)*num_waypoints);

   // find all the waypoints with the matching flags...
   for (index=0; index < num_waypoints; index++)
   {
      if (waypoints[index].flags & (W_FL_DELETED | W_FL_AIMING))
         continue;  // skip any deleted&aiming waypoints

      if (flags && !(waypoints[index].flags & flags))
         continue;  // skip this waypoint if the flags don't match

      if (itemflags && !(waypoints[index].itemflags & itemflags))
          continue;  // skip this weapoint if no match for itemflags

      if (exclude != NULL)
      {
         int exclude_index = 0;
         while (exclude[exclude_index] != -1)
         {
            if (index == exclude[exclude_index])
               break;  // found a match, break out of while loop

            exclude_index++;
         }

         if (exclude[exclude_index] != -1 && index == exclude[exclude_index])
            continue;  // skip any index that matches exclude list
      }

      if (waypoints[index].flags & (W_FL_LONGJUMP | W_FL_HEALTH | W_FL_ARMOR | W_FL_AMMO | W_FL_WEAPON))
      {
         edict_t *wpt_item = WaypointFindItem(index);
         if ((wpt_item == NULL) || (wpt_item->v.effects & EF_NODRAW) || (wpt_item->v.frame > 0))
            continue;
      }

      if (count < num_waypoints)
      {
         indexes[count] = index;

         count++;
      }
   }

   if (count == 0)  // no matching waypoints found
      return 0;

   if (count <= max_indexes)
   {
      // simplest case, we just enough or less indexes to give
      for(int i = 0; i < count; i++)
         out_indexes[i] = indexes[i];

      return(count);
   }

   // we have extra.. take randomly
   for(int i = 0; i < max_indexes; i++)
      out_indexes[i] = indexes[RANDOM_LONG2(0, count - 1)];

   return max_indexes;
}


// find the nearest waypoint to the source postition and return the index
int WaypointFindRunawayPath(int runner, int enemy)
{
   int index, max_index;
   float runner_distance;
   float enemy_distance;
   float max_difference;
   float difference;
   TraceResult tr;

   if (num_waypoints < 1)
      return -1;

   // find the nearest waypoint...

   max_difference = 0.0;
   max_index = -1;

   for (index=0; index < num_waypoints; index++)
   {
      if (waypoints[index].flags & (W_FL_DELETED|W_FL_AIMING))
         continue;  // skip any deleted&aiming waypoints

      runner_distance = WaypointDistanceFromTo(runner, index);
      enemy_distance = WaypointDistanceFromTo(enemy, index);

      if(runner_distance >= WAYPOINT_MAX_DISTANCE)
         continue;

      difference = enemy_distance - runner_distance;
      if(difference > max_difference)
      {
         max_difference = difference;
         max_index = index;
      }
   }

   return max_index;
}


//
#if 0
static int WaypointFindNearestAiming(Vector v_origin)
{
   int index;
   int min_index = -1;
   float min_distance = 99999.0;
   float distance;

   if (num_waypoints < 1)
      return -1;

   // search for nearby aiming waypoint...
   for (index=0; index < num_waypoints; index++)
   {
      if (waypoints[index].flags & W_FL_DELETED)
         continue;  // skip any deleted waypoints

      if (!(waypoints[index].flags & W_FL_AIMING))
         continue;  // skip any NON aiming waypoints

      distance = (v_origin - waypoints[index].origin).Length();

      if ((distance < min_distance) && (distance < 40))
      {
         min_index = index;
         min_distance = distance;
      }
   }

   return min_index;
}
#endif


//
static void WaypointDrawBeam(edict_t *pEntity, const Vector &start, const Vector &end, int width,
        int noise, int red, int green, int blue, int brightness, int speed)
{
   // should waypoints be visible?
   if(!g_waypoint_on)
      return;

   MESSAGE_BEGIN(FNullEnt(pEntity)?MSG_ALL:MSG_ONE, SVC_TEMPENTITY, NULL, pEntity);
   WRITE_BYTE( TE_BEAMPOINTS);
   WRITE_COORD(start.x);
   WRITE_COORD(start.y);
   WRITE_COORD(start.z);
   WRITE_COORD(end.x);
   WRITE_COORD(end.y);
   WRITE_COORD(end.z);
   WRITE_SHORT( m_spriteTexture );
   WRITE_BYTE( 1 ); // framestart
   WRITE_BYTE( 10 ); // framerate
   WRITE_BYTE( 10 ); // life in 0.1's
   WRITE_BYTE( width ); // width
   WRITE_BYTE( noise );  // noise

   WRITE_BYTE( red );   // r, g, b
   WRITE_BYTE( green );   // r, g, b
   WRITE_BYTE( blue );   // r, g, b

   WRITE_BYTE( brightness );   // brightness
   WRITE_BYTE( speed );    // speed
   MESSAGE_END();
}


//
static void WaypointSearchItems(edict_t *pEntity, const Vector &v_origin, int wpt_index)
{
   edict_t *pent = NULL;
   float radius = 40;
   TraceResult tr;
   float distance;
   float min_distance;
   char item_name[64];
   char nearest_name[64];
   edict_t *nearest_pent;
   int itemflag;

   nearest_name[0] = 0;      // null out nearest_name string
   nearest_pent = NULL;

   min_distance = 99999.0;

   //********************************************************
   // look for the nearest health, armor, ammo, weapon, etc.
   //********************************************************

   while ((pent = UTIL_FindEntityInSphere( pent, v_origin, radius )) != NULL)
   {
      UTIL_TraceMove( v_origin, pent->v.origin, ignore_monsters,
                      pEntity ? pEntity->v.pContainingEntity : NULL, &tr );

      // make sure entity is visible...
      if (tr.flFraction > 0.999999f)
      {
         safe_strcopy(item_name, sizeof(item_name), STRING(pent->v.classname));

         if ((strncmp("item_health", item_name, 11) == 0) || strncmp("func_healthcharger", item_name, 18) == 0 ||
             (strncmp("item_battery", item_name, 12) == 0) || strncmp("func_recharge", item_name, 13) == 0||
             (GetAmmoItemFlag(item_name) != 0) ||
             (strcmp("item_longjump", item_name) == 0) ||
             ((GetWeaponItemFlag(item_name) != 0) && (pent->v.owner == NULL)))
         {
            distance = (pent->v.origin - v_origin).Length();

            if (distance < min_distance)
            {
               safe_strcopy(nearest_name, sizeof(nearest_name), item_name);

               nearest_pent = pent;

               min_distance = distance;
            }
         }
      }
   }

   if (nearest_name[0])  // found an entity name
   {
      char buf[128];

      if (strncmp("item_health", nearest_name, 11) == 0 || strncmp("func_healthcharger", nearest_name, 18) == 0)
      {
         if (pEntity)
            ClientPrint(pEntity, HUD_PRINTCONSOLE, UTIL_VarArgs2(buf, sizeof(buf), "found a healthkit! (%s)\n", nearest_name));
         waypoints[wpt_index].flags |= W_FL_HEALTH;
      }

      if (strncmp("item_battery", nearest_name, 12) == 0 || strncmp("func_recharge", nearest_name, 13) == 0)
      {
         if (pEntity)
            ClientPrint(pEntity, HUD_PRINTCONSOLE, UTIL_VarArgs2(buf, sizeof(buf), "found some armor! (%s)\n", nearest_name));
         waypoints[wpt_index].flags |= W_FL_ARMOR;
      }

      if ((itemflag = GetAmmoItemFlag(nearest_name)) != 0)
      {
         if (pEntity)
            ClientPrint(pEntity, HUD_PRINTCONSOLE, UTIL_VarArgs2(buf, sizeof(buf), "found some ammo! (%s)\n", nearest_name));
         waypoints[wpt_index].flags |= W_FL_AMMO;
         waypoints[wpt_index].itemflags |= itemflag;
      }

      if ((itemflag = GetWeaponItemFlag(nearest_name)) != 0 && nearest_pent->v.owner == NULL)
      {
         if (pEntity)
            ClientPrint(pEntity, HUD_PRINTCONSOLE, UTIL_VarArgs2(buf, sizeof(buf), "found a weapon! (%s)\n", nearest_name));
         waypoints[wpt_index].flags |= W_FL_WEAPON;
         waypoints[wpt_index].itemflags |= itemflag;
      }

      if ((strcmp("item_longjump", nearest_name) == 0))
      {
         if (pEntity)
            ClientPrint(pEntity, HUD_PRINTCONSOLE, UTIL_VarArgs2(buf, sizeof(buf), "found a longjump! (%s)\n", nearest_name));
         waypoints[wpt_index].flags |= W_FL_LONGJUMP;
      }
   }
}


edict_t *WaypointFindItem( int wpt_index )
{
   edict_t *pent = NULL;
   float radius = 40;
   TraceResult tr;
   float distance;
   float min_distance;
   char item_name[64];
   edict_t *nearest_pent = NULL;

   nearest_pent = NULL;

   min_distance = 99999.0;

   Vector v_origin = waypoints[wpt_index].origin;
   //********************************************************
   // look for the nearest health, armor, ammo, weapon, etc.
   //********************************************************
   while ((pent = UTIL_FindEntityInSphere( pent, v_origin, radius )) != NULL)
   {
      UTIL_TraceMove( v_origin, pent->v.origin, ignore_monsters, NULL, &tr );

      // make sure entity is visible...
      if (((tr.flFraction > 0.999999f) || (tr.pHit == pent)) && !(pent->v.effects & EF_NODRAW) && !(pent->v.frame > 0))
      {
         safe_strcopy(item_name, sizeof(item_name), STRING(pent->v.classname));

         if(((waypoints[wpt_index].flags & W_FL_HEALTH) && ((strncmp("item_health", item_name, 11) == 0) || strncmp("func_healthcharger", item_name, 18) == 0)) ||
            ((waypoints[wpt_index].flags & W_FL_ARMOR) && ((strncmp("item_battery", item_name, 12) == 0) || strncmp("func_recharge", item_name, 13) == 0)) ||
            ((waypoints[wpt_index].flags & W_FL_AMMO) && GetAmmoItemFlag(item_name) != 0) ||
            ((waypoints[wpt_index].flags & W_FL_LONGJUMP) && strcmp("item_longjump", item_name) == 0) ||
            ((waypoints[wpt_index].flags & W_FL_WEAPON) && GetWeaponItemFlag(item_name) != 0 && pent->v.owner == NULL))
         {
            distance = (pent->v.origin - v_origin).Length();

            if (distance < min_distance)
            {
               nearest_pent = pent;
               min_distance = distance;
            }
         }
      }
   }

   return nearest_pent;
}


static int WaypointAdd(edict_t *pEntity);


//
// ---------------------------------------------------------------------------
// Grid based waypoint generator
//
// The classic jk_botti waypointing is "chicken head": waypoints are created
// where bots happen to walk, which gives an uneven, bloated set and makes the
// O(N^2) path matrix slow (and the map load stutter).
//
// This generator instead samples the map on a regular grid, finds the floors
// with engine traces (so walkability is exact) and drops one waypoint per
// walkable spot. Work is spread over several frames so the host never stalls.
// ---------------------------------------------------------------------------

// grid spacing (x/y) - tunable via jk_botti_wp_cell cvar
// Minimal stock generation: coarse grid, fewest practical waypoints.
float WPG_CELL_SIZE = 400.0f;
#define WPG_MARGIN      400.0f   // extra area around known points
#define WPG_MAX_DROP    256.0f   // max distance we accept as "floor below"
#define WPG_MIN_LEVEL   80.0f    // minimum vertical gap between two floors
#define WPG_PER_FRAME   8        // grid cells processed per frame
#define WPG_MIN_WAYPOINTS_DEFAULT 8      // never prune below this many waypoints (scaled by map size)

#define WPG_MAX_CAND 1024
// Waypoints we are willing to spend on a map. The path matrix is O(n^2) and
// its calculation is O(n^3), so the count has to stay well below MAX_WAYPOINTS.
#define WPG_CAND_BUDGET_DEFAULT 256

static int g_wpg_cand_budget = WPG_CAND_BUDGET_DEFAULT;
static int g_wpg_min_waypoints = WPG_MIN_WAYPOINTS_DEFAULT;

static qboolean g_wpg_active = FALSE;
static Vector  g_wpg_cand[WPG_MAX_CAND];
static int     g_wpg_cand_count = 0;
static unsigned char g_wpg_adj[WPG_MAX_CAND][WPG_MAX_CAND / 8];
static unsigned char g_wpg_visit[WPG_MAX_CAND];
static int     g_wpg_adj_pair = 0;
static qboolean g_wpg_cand_used[WPG_MAX_CAND];
// waypoints that existed before generation (map objects: flags, bases, spawns, items).
// They carry special flags, so we keep them and replace everything else.
#define WPG_MAX_KEEP 128
static Vector g_wpg_keep[WPG_MAX_KEEP];
static int    g_wpg_keep_flags[WPG_MAX_KEEP];
static int    g_wpg_keep_itemflags[WPG_MAX_KEEP];
static int    g_wpg_keep_count = 0;
static int     g_wpg_phase = 0;   // 0 = sampling, 1 = adjacency, 2 = pruning, 3 = done, 4 = bridging
static int     g_wpg_prune_cur = 0;
static qboolean g_wpg_saved_autowp = FALSE;
static int      g_wpg_cx = 0;
static int      g_wpg_cy = 0;
static int      g_wpg_pass = 0;   // 0 = coarse sampling, 1 = fine sampling
static int      g_wpg_width = 0;
static int      g_wpg_height = 0;
static Vector  g_wpg_min;
static Vector  g_wpg_max;
static int      g_wpg_added = 0;
static int      g_wpg_probes = 0;

// add a waypoint at an arbitrary origin (no entity needed)
int WaypointAddAtOrigin(const Vector &origin, int flags, int itemflags)
{
   int index = WaypointFindFreeSlot();
   if (index < 0)
      return -1;

   g_waypoint_updated = TRUE;

   waypoints[index].flags = flags;
   waypoints[index].itemflags = itemflags;
   waypoints[index].origin = origin;

   // crouch check: can a player stand up here?
   {
      TraceResult tr;
      Vector v_src = origin;
      Vector v_dest = origin + Vector(0, 0, 36 + 1);
      UTIL_TraceDuck(v_src, v_dest, ignore_monsters, NULL, &tr);
      if (tr.fAllSolid || tr.fStartSolid || tr.flFraction < 1.0f)
      {
         waypoints[index].flags |= W_FL_CROUCH;
         waypoints[index].origin.z += 17;
      }
      else
         waypoints[index].origin.z += 18;
   }

   wp_display_time[index] = gpGlobals->time;

   if (index == num_waypoints)
      num_waypoints++;

   WaypointMakePathsWith(index);

   return index;
}

// does a waypoint file exist for the current map?
qboolean WaypointFileExists(void)
{
   char mapname[64] = {0};
   safevoid_snprintf(mapname, sizeof(mapname), "%s.wpt", STRING(gpGlobals->mapname));
   char filename[256] = {0};
   UTIL_BuildFileName_N(filename, sizeof(filename), "addons/jk_botti/waypoints", mapname);

   FILE *fp = fopen(filename, "rb");
   if (!fp)
      return FALSE;
   fclose(fp);
   return TRUE;
}

void WaypointClear(void)
{
   for (int i = 0; i < MAX_WAYPOINTS; i++)
   {
      waypoints[i].flags = W_FL_DELETED;
      waypoints[i].origin = Vector(0, 0, 0);
      waypoints[i].itemflags = 0;
   }
   num_waypoints = 0;
   num_spawnpoints = 0;
   g_waypoint_updated = TRUE;
   UTIL_ConsolePrintf("jk_botti: waypoints cleared\n");
}

void WaypointSetCellSize(float size)
{
   if (size >= 64.0f && size <= 400.0f)
      WPG_CELL_SIZE = size;
}

// compute map bounds from the points we already know about
// Expand the map bounds using the positions of the map entities. Without this
// a map that has no waypoint file yet would only get the tiny area around the
// few known objects (flags/bases) sampled - the bots would then have no route
// out of the spawn area.
static void WPG_ExpandBoundsWithEntities(Vector &mn, Vector &mx)
{
   edict_t *pent = NULL;
   const float huge_radius = 1.0e9f;

   while ((pent = UTIL_FindEntityInSphere(pent, Vector(0, 0, 0), huge_radius)) != NULL)
   {
      const char *classname = STRING(pent->v.classname);

      if (classname == NULL || classname[0] == 0)
         continue;
      if (strcmp(classname, "worldspawn") == 0)
         continue;

      // skip skybox / lightning entities - they are not placed in the
      // playable area and would blow the bounds up
      if (strcmp(classname, "light") == 0 || strcmp(classname, "lightning") == 0 ||
          strcmp(classname, "trigger_always") == 0)
         continue;

      Vector org = pent->v.origin;

      if (pent->v.model && STRING(pent->v.model)[0] != 0)
      {
         // studio/bsp models have their real origin in the entity
         org = VecBModelOrigin(pent);
      }

      // ignore huge trigger volumes - only their position is of interest
      Vector size = pent->v.maxs - pent->v.mins;
      if (size.Length() > 2048.0f)
         size = Vector(0, 0, 0);

      Vector emn = org - size;
      Vector emx = org + size;

      if (emn.x < mn.x) mn.x = emn.x;
      if (emn.y < mn.y) mn.y = emn.y;
      if (emn.z < mn.z) mn.z = emn.z;
      if (emx.x > mx.x) mx.x = emx.x;
      if (emx.y > mx.y) mx.y = emx.y;
      if (emx.z > mx.z) mx.z = emx.z;
   }
}

// Find the waypoint that belongs to a CTF flag or base entity. Both flags use
// the same model and a flag stands on the very same spot as its base, so the
// team cannot be told apart by the waypoint flags - matching the waypoint to
// the entity position is the only reliable way.
int WaypointFindGoalWaypointForEntity(edict_t *pEntity, int flags, float max_dist)
{
   if (!pEntity)
      return -1;

   int best_index = -1;
   float best_dist = max_dist;

   for (int i = 0; i < num_waypoints; i++)
   {
      if (waypoints[i].flags & (W_FL_DELETED | W_FL_AIMING))
         continue;

      if (flags && !(waypoints[i].flags & flags))
         continue;

      float dist = (waypoints[i].origin - pEntity->v.origin).Length();

      if (dist < best_dist)
      {
         best_dist = dist;
         best_index = i;
      }
   }

   return best_index;
}

//
static float WPG_GetMapSizeMB(void)
{
   const char *mapname = STRING(gpGlobals->mapname);
   if (!mapname || !mapname[0])
      return 0.0f;

   char paths[4][256];
   safevoid_snprintf(paths[0], sizeof(paths[0]), "gearbox/maps/%s.bsp", mapname);
   safevoid_snprintf(paths[1], sizeof(paths[1]), "maps/%s.bsp", mapname);
   safevoid_snprintf(paths[2], sizeof(paths[2]), "valve/maps/%s.bsp", mapname);
   safevoid_snprintf(paths[3], sizeof(paths[3]), "gearbox_downloads/maps/%s.bsp", mapname);

   for (int i = 0; i < 4; i++)
   {
      struct stat st;
      if (stat(paths[i], &st) == 0 && st.st_size > 0)
         return (float)st.st_size / (1024.0f * 1024.0f);
   }
   return 0.0f;
}

qboolean WaypointGenerateStart(void)
{
   Vector mn(1e9f, 1e9f, 1e9f);
   Vector mx(-1e9f, -1e9f, -1e9f);
   qboolean any = FALSE;

   for (int i = 0; i < num_waypoints; i++)
   {
      if (waypoints[i].flags & W_FL_DELETED) continue;
      const Vector &o = waypoints[i].origin;
      if (o.x < mn.x) mn.x = o.x;
      if (o.y < mn.y) mn.y = o.y;
      if (o.z < mn.z) mn.z = o.z;
      if (o.x > mx.x) mx.x = o.x;
      if (o.y > mx.y) mx.y = o.y;
      if (o.z > mx.z) mx.z = o.z;
      any = TRUE;
   }

   for (int i = 0; i < num_spawnpoints; i++)
   {
      const Vector &o = spawnpoints[i].origin;
      if (o.x < mn.x) mn.x = o.x;
      if (o.y < mn.y) mn.y = o.y;
      if (o.z < mn.z) mn.z = o.z;
      if (o.x > mx.x) mx.x = o.x;
      if (o.y > mx.y) mx.y = o.y;
      if (o.z > mx.z) mx.z = o.z;
      any = TRUE;
   }

   if (!any)
   {
      // no waypoints and no known objects yet - try the map entities alone
      WPG_ExpandBoundsWithEntities(mn, mx);

      if (mx.x <= mn.x || mx.y <= mn.y || mx.z <= mn.z)
         return FALSE;
   }
   else
   {
      // Make sure the whole playable area is covered, not just the area around
      // the few objects we know about.
      WPG_ExpandBoundsWithEntities(mn, mx);
   }

   mn -= Vector(WPG_MARGIN, WPG_MARGIN, WPG_MARGIN);
   mx += Vector(WPG_MARGIN, WPG_MARGIN, WPG_MARGIN);

   // Scale waypoint targets by map size (.bsp MB): larger maps get more candidates
   // and a higher minimum waypoint count, while staying within fixed array limits.
   float map_mb = WPG_GetMapSizeMB();
   g_wpg_cand_budget = WPG_CAND_BUDGET_DEFAULT;
   g_wpg_min_waypoints = WPG_MIN_WAYPOINTS_DEFAULT;

   // Start from configured/default cell size, but allow larger maps to use finer
   // sampling (down to a floor) so they don't end up under-waypointed.
   float base_cell = WPG_CELL_SIZE;
   if (map_mb > 0.0f)
   {
      // Heuristic: loosen waypointing more on medium/large maps.
      // ~1MB => ~1.0, 2MB => ~1.6, 4MB => ~2.4, 8MB+ => ~3.2
      float scale = (float)sqrt((double)map_mb * 1.3);
      if (scale < 0.85f) scale = 0.85f;
      if (scale > 3.2f)  scale = 3.2f;

      g_wpg_cand_budget = (int)(WPG_CAND_BUDGET_DEFAULT * scale);
      if (g_is_ctf_map) g_wpg_cand_budget = (int)(g_wpg_cand_budget * 1.25f);
      if (g_wpg_cand_budget < 96) g_wpg_cand_budget = 96;
      if (g_wpg_cand_budget > WPG_MAX_CAND) g_wpg_cand_budget = WPG_MAX_CAND;

      g_wpg_min_waypoints = (int)(WPG_MIN_WAYPOINTS_DEFAULT * scale);
      if (g_is_ctf_map) g_wpg_min_waypoints = (int)(g_wpg_min_waypoints * 1.25f);
      if (g_wpg_min_waypoints < 8) g_wpg_min_waypoints = 8;
      if (g_wpg_min_waypoints > 160) g_wpg_min_waypoints = 160;

      // Larger maps: allow finer grid than the default coarse setting.
      // Small maps keep tighter/coarser behavior.
      float target_cell = base_cell;
      if (map_mb >= 8.0f) target_cell = base_cell * 0.55f;
      else if (map_mb >= 4.0f) target_cell = base_cell * 0.65f;
      else if (map_mb >= 2.0f) target_cell = base_cell * 0.75f;
      else if (map_mb >= 1.0f) target_cell = base_cell * 0.90f;

      if (g_is_ctf_map)
         target_cell *= 0.90f;

      if (target_cell < 220.0f) target_cell = 220.0f;
      base_cell = target_cell;
   }

   UTIL_ConsolePrintf("jk_botti: map size %.2f MB -> cand budget %d, min waypoints %d, base cell %.0f\n",
      map_mb, g_wpg_cand_budget, g_wpg_min_waypoints, base_cell);

   float cell = base_cell;

   for (int tries = 0; tries < 10; tries++)
   {
      int w = (int)((mx.x - mn.x) / cell) + 1;
      int h = (int)((mx.y - mn.y) / cell) + 1;

      if ((double)w * h * 0.45 <= (double)g_wpg_cand_budget)
         break;

      cell *= 1.20f;
   }

   if (cell < 220.0f)
      cell = 220.0f;
   if (cell > 650.0f)
      cell = 650.0f;

   WPG_CELL_SIZE = cell;

   g_wpg_min = mn;
   g_wpg_max = mx;
   g_wpg_width  = (int)((mx.x - mn.x) / WPG_CELL_SIZE) + 1;
   g_wpg_height = (int)((mx.y - mn.y) / WPG_CELL_SIZE) + 1;

   if (g_wpg_width <= 0 || g_wpg_height <= 0)
      return FALSE;

   // Suspend autowaypointing while we generate, otherwise it fills the array
   // with chicken-head waypoints and fights the generator for space.
   g_wpg_saved_autowp = g_auto_waypoint;
   g_auto_waypoint = FALSE;

   // Snapshot the waypoints we already have (map objects carry flag/item flags),
   // then clear the array - the generated set replaces the chicken-head ones.
   // Keep only waypoints that carry meaningful flags (flag/base/item/ladder/door/...).
   // Plain "chicken head" autowaypoint waypoints are dropped - they are what makes
   // a waypoint set bloated.
   // Only functionally required waypoints are kept. Item markers (health/armor/
   // ammo/weapon) and plain spawn points are dropped - bots find items by
   // proximity anyway, and keeping them is what bloats the set.
   const int interesting_flags = W_FL_FLAG | W_FL_FLAG_GOAL | W_FL_LADDER | W_FL_DOOR |
                                W_FL_LIFT_START | W_FL_LIFT_END;

   g_wpg_keep_count = 0;
   for (int i = 0; i < num_waypoints && g_wpg_keep_count < WPG_MAX_KEEP; i++)
   {
      if (waypoints[i].flags & W_FL_DELETED) continue;
      if (!(waypoints[i].flags & interesting_flags))
         continue;   // plain waypoint - drop it
      g_wpg_keep[g_wpg_keep_count] = waypoints[i].origin;
      g_wpg_keep_flags[g_wpg_keep_count] = waypoints[i].flags;
      g_wpg_keep_itemflags[g_wpg_keep_count] = waypoints[i].itemflags;
      g_wpg_keep_count++;
   }

   // The CTF flag and base positions come from the map objects (spawnpoints),
   // not from the waypoint file. On a map that has no waypoint file at all
   // there is nothing above to keep, so the objective would end up without any
   // waypoint - and the bots would have no route to the flag. Add them here so
   // every CTF map gets a waypoint right at the flag and at the base.
   for (int i = 0; i < num_spawnpoints && g_wpg_keep_count < WPG_MAX_KEEP; i++)
   {
      int sflags = spawnpoints[i].flags;

      if (!(sflags & (W_FL_FLAG | W_FL_FLAG_GOAL | W_FL_LADDER | W_FL_DOOR |
                      W_FL_LIFT_START | W_FL_LIFT_END)))
         continue;

      // spawnpoint origins are already lifted off the floor, undo that so the
      // waypoint ends up at the same height as the generated ones
      g_wpg_keep[g_wpg_keep_count] = spawnpoints[i].origin - Vector(0, 0, 18);
      g_wpg_keep_flags[g_wpg_keep_count] = sflags & ~W_FL_SPAWNADD;
      g_wpg_keep_itemflags[g_wpg_keep_count] = spawnpoints[i].itemflags;
      g_wpg_keep_count++;
   }

   // Auto-detect func_ladder entities and seed minimal ladder waypoint chains.
   // This gives the generator a clean baseline for ladder traversal instead of
   // relying on messy/absent ladder waypoints. Runtime learning/breadcrumbs can
   // refine approach/exit links on complex maps.
   {
      edict_t *pent = NULL;
      while ((pent = UTIL_FindEntityByClassname(pent, "func_ladder")) != NULL && g_wpg_keep_count < WPG_MAX_KEEP)
      {
         // Use absolute bounds when available; fall back to model origin + mins/maxs
         Vector absmin = pent->v.absmin;
         Vector absmax = pent->v.absmax;
         if ((absmax - absmin).Length() < 1.0f)
         {
            Vector org = VecBModelOrigin(pent);
            absmin = org + pent->v.mins;
            absmax = org + pent->v.maxs;
         }

         float height = absmax.z - absmin.z;
         if (height < 32.0f)
            continue;

         float cx = (absmin.x + absmax.x) * 0.5f;
         float cy = (absmin.y + absmax.y) * 0.5f;

         // Determine ladder direction (from bottom to top) so we can offset waypoints
         // perpendicular to the climb face. This keeps waypoints off the ladder wall
         // and ensures the backside gets a "squat point" that's not a climb route.
         Vector ladder_dir(absmax.x - absmin.x, absmax.y - absmin.y, 0.0f);
         float ladder_len = ladder_dir.Length();
         if (ladder_len > 0.0f)
         {
            ladder_dir /= ladder_len;  // normalize
         }
         else
         {
            // Fallback: use absolute bounds difference as direction
            ladder_dir = Vector(absmax.x - absmin.x, absmax.y - absmin.y, 0.0f);
            float fl = sqrt(ladder_dir.x * ladder_dir.x + ladder_dir.y * ladder_dir.y);
            if (fl > 0.0f) ladder_dir /= fl;
         }

         // Offset vector: 90 degrees rotated from ladder direction, outward from center
         Vector offset(-ladder_dir.y, ladder_dir.x, 0.0f);

         // How far offset: proportional to ladder height, capped so it doesn't overshoot
         float offset_dist = (height * 0.25f < 64.0f) ? height * 0.25f : 64.0f;

         // Place minimal ladder points: bottom + top on the climbable side.
         // For tall ladders, also add a single "squat point" on the backside
         // (marked W_FL_LADDER but without upward climb links, so bots rest there
         // but don't try to climb from the back).
         int steps = 2; // bottom + top
         if (height > 180.0f) steps = 3; // add squat point for tall ladders

         for (int s = 0; s < steps && g_wpg_keep_count < WPG_MAX_KEEP; s++)
         {
            float t = (steps == 1) ? 0.5f : ((float)s / (float)(steps - 1));
            float z = absmin.z + 24.0f + t * (height - 48.0f);
            if (z < absmin.z + 16.0f) z = absmin.z + 16.0f;
            if (z > absmax.z - 16.0f) z = absmax.z - 16.0f;

            // Climbable-side waypoint: center + offset toward climbable face
            Vector climb_lv(cx + offset.x * offset_dist, cy + offset.y * offset_dist, z);

            // Backside squat point: for tall ladders (steps == 3), place on the
            // opposite side. This gives bots a "not a climb point" position on the
            // backside instead of having them try to climb from the wrong face.
            Vector squat_lv;
            qboolean is_squat = FALSE;
            if (steps == 3 && s == 1)
            {
               // Middle position gets the backside squat point
               squat_lv = Vector(cx - offset.x * offset_dist, cy - offset.y * offset_dist, z);
               is_squat = TRUE;
            }

            // Skip duplicates
            qboolean dup = FALSE;
            for (int k = 0; k < g_wpg_keep_count; k++)
            {
               if ((g_wpg_keep_flags[k] & W_FL_LADDER) &&
                   (g_wpg_keep[k] - (is_squat ? squat_lv : climb_lv)).Length() < 48.0f)
               {
                  dup = TRUE;
                  break;
               }
            }
            if (dup)
               continue;

            if (is_squat)
            {
               // Backside squat point: ladder flag but mark it specially so nav code
               // can distinguish "don't climb from here". We set a custom flag bit
               // W_FL_LADDER_SQUAT (if defined) or just keep it as LADDER and rely
               // on the nav code to not treat it as a climb entry. For now we just
               // keep it as plain LADDER and the existing "bad ladder avoidance" logic
               // will treat it appropriately as a non-climb position.
               g_wpg_keep[g_wpg_keep_count] = squat_lv;
               g_wpg_keep_flags[g_wpg_keep_count] = W_FL_LADDER;
               // Reserve a bit to mark it as a squat/non-climb position if needed later
               g_wpg_keep_itemflags[g_wpg_keep_count] = 0;
            }
            else
            {
               g_wpg_keep[g_wpg_keep_count] = climb_lv;
               g_wpg_keep_flags[g_wpg_keep_count] = W_FL_LADDER;
               g_wpg_keep_itemflags[g_wpg_keep_count] = 0;
            }
            g_wpg_keep_count++;
         }
      }
   }

   for (int i = 0; i < MAX_WAYPOINTS; i++)
   {
      waypoints[i].flags = W_FL_DELETED;
      waypoints[i].origin = Vector(0, 0, 0);
      waypoints[i].itemflags = 0;
   }
   num_waypoints = 0;
   g_waypoint_updated = TRUE;

   g_wpg_cx = 0;
   g_wpg_cy = 0;
   g_wpg_pass = 0;
   g_wpg_added = 0;
   g_wpg_probes = 0;
   g_wpg_cand_count = 0;
   g_wpg_phase = 0;
   g_wpg_prune_cur = 0;
   g_wpg_active = TRUE;

   UTIL_ConsolePrintf("jk_botti: waypoint generation started (grid %dx%d, cell %.0f)\n",
      g_wpg_width, g_wpg_height, WPG_CELL_SIZE);
   return TRUE;
}

qboolean WaypointGenerateActive(void)
{
   return g_wpg_active;
}

int WaypointGenerateAdded(void)
{
   return g_wpg_added;
}

// find the floor below a point; returns FALSE if there is none
static qboolean WPG_FindFloor(const Vector &from, Vector &floor_out)
{
   TraceResult tr;
   Vector dst = from - Vector(0, 0, WPG_MAX_DROP);
   UTIL_TraceMove(from, dst, dont_ignore_monsters, NULL, &tr);

   if (tr.flFraction >= 1.0f)
      return FALSE;         // nothing hit
   if (tr.fAllSolid || tr.fStartSolid)
      return FALSE;
   // only accept near-horizontal surfaces as floors
   if (tr.vecPlaneNormal.z < 0.7f)
      return FALSE;

   floor_out = tr.vecEndPos;
   return TRUE;
}


// ---- adjacency bitset helpers (used by the pruning pass) ----
// is there a kept waypoint (flag/base/ladder) right next to this spot?
static qboolean WPG_NearKeptWaypoint(const Vector &v)
{
   for (int i = 0; i < g_wpg_keep_count; i++)
   {
      if ((g_wpg_keep[i] - v).Length() < 100.0f)
         return TRUE;
   }

   return FALSE;
}

// Find a floor point between two positions - used to bridge a gap in the
// waypoint graph (a corridor that the grid sampling missed).
static qboolean WPG_CanReach(const Vector &a, const Vector &b);
static void WPG_AdjSet(int a, int b);

static qboolean WPG_FindBridge(const Vector &a, const Vector &b, Vector &out)
{
   Vector mid = (a + b) * 0.5f;

   for (int i = 0; i < 6; i++)
   {
      Vector p = mid;

      if (i == 1) p = (a * 0.65f) + (b * 0.35f);
      else if (i == 2) p = (a * 0.35f) + (b * 0.65f);
      else if (i == 3) p = mid + Vector(0, 0, 96);
      else if (i == 4) p = mid - Vector(0, 0, 96);
      else if (i == 5) p = mid + Vector(0, 0, 192);

      for (int h = 0; h < 2; h++)
      {
         Vector start = p + Vector(0, 0, h ? 320.0f : 160.0f);
         Vector floor;

         if (WPG_FindFloor(start, floor))
         {
            // the point has to be between the two ends, otherwise it is
            // just some floor somewhere else
            Vector d1 = floor - a;
            Vector d2 = floor - b;
            if (d1.Length() < (b - a).Length() && d2.Length() < (b - a).Length())
            {
               out = floor;
               return TRUE;
            }
         }
      }
   }

   return FALSE;
}

// label the connected components of the candidate graph
static void WPG_LabelComponents(int *comp, int &num_comps)
{
   int n = g_wpg_cand_count;

   num_comps = 0;
   int words = (n + 7) / 8;

   static int stack[WPG_MAX_CAND];

   for (int s = 0; s < n; s++)
   {
      if (comp[s] != -1)
         continue;

      memset(g_wpg_visit, 0, sizeof(g_wpg_visit));
      int sp = 0;
      stack[sp++] = s;
      g_wpg_visit[s] = 1;
      comp[s] = num_comps;

      while (sp > 0)
      {
         int cur = stack[--sp];

         for (int word = 0; word < words; word++)
         {
            unsigned int bits = g_wpg_adj[cur][word];

            while (bits)
            {
               int bit = 0;
               while (!(bits & (1u << bit)))
                  bit++;

               bits &= ~(1u << bit);

               int i = word * 8 + bit;

               if (i >= n)
                  break;
               if (g_wpg_visit[i])
                  continue;

               g_wpg_visit[i] = 1;
               comp[i] = num_comps;
               stack[sp++] = i;
            }
         }
      }

      num_comps++;
   }
}

// Connect the islands: the sampled floors form separate pieces (a corridor
// that the grid missed, a room that is only reachable through a turn, ...).
// Without a bridge the bots cannot reach the flag on those maps - they walk
// into the wall and circle around. This looks for pairs of candidates that
// are in different pieces but close to each other and puts a waypoint in
// between them.
static int WPG_BridgeComponents(void)
{
   int n = g_wpg_cand_count;

   if (n < 2)
      return 0;

   static int comp[WPG_MAX_CAND];
   for (int i = 0; i < n; i++)
      comp[i] = -1;

   int num_comps = 0;
   WPG_LabelComponents(comp, num_comps);

   if (num_comps < 2)
      return 0;

   int added = 0;

   for (int a = 0; a < n && added < 64; a++)
   {
      for (int b = a + 1; b < n && added < 64; b++)
      {
         if (comp[a] == comp[b])
            continue;

         float dist = (g_wpg_cand[a] - g_wpg_cand[b]).Length();

         if (dist > 700.0f || dist < 60.0f)
            continue;

         Vector bridge;

         if (!WPG_FindBridge(g_wpg_cand[a], g_wpg_cand[b], bridge))
            continue;

         // already have a waypoint there?
         qboolean dup = FALSE;
         for (int i = 0; i < g_wpg_cand_count; i++)
         {
            if ((g_wpg_cand[i] - bridge).Length() < 100.0f)
            {
               dup = TRUE;
               break;
            }
         }
         if (dup)
            continue;

         if (g_wpg_cand_count >= WPG_MAX_CAND)
            return added;

         int idx = g_wpg_cand_count++;
         g_wpg_cand[idx] = bridge;
         g_wpg_cand_used[idx] = TRUE;

         // link it to everything it can reach
         for (int i = 0; i < idx; i++)
         {
            if ((g_wpg_cand[idx] - g_wpg_cand[i]).Length() > REACHABLE_RANGE)
               continue;
            if (WPG_CanReach(g_wpg_cand[idx], g_wpg_cand[i]))
            {
               WPG_AdjSet(idx, i);
               WPG_AdjSet(i, idx);
            }
         }

         comp[idx] = comp[a];
         added++;
      }
   }

   return added;
}

static qboolean WPG_AdjTest(int a, int b)
{
   return (g_wpg_adj[a][b >> 3] & (1 << (b & 7))) ? TRUE : FALSE;
}

static void WPG_AdjSet(int a, int b)
{
   g_wpg_adj[a][b >> 3] |= (1 << (b & 7));
}

// can a player standing at 'a' walk to 'b'?
// Trace at approximate standing height above floor points. Using too low an
// offset (e.g. +4) can clip floor geometry and falsely reject reachable pairs.
static qboolean WPG_CanReach(const Vector &a, const Vector &b)
{
   TraceResult tr;
   // Original offset: single 4.0f trace upward from waypoint positions.
   // This keeps reachability tight enough that bots can actually traverse
   // the reported paths at full height, preventing "ghost connections"
   // that short out gameplay when bots try to follow matrix paths they
   // can't physically navigate.
   Vector src = a + Vector(0, 0, 4.0f);
   Vector dst = b + Vector(0, 0, 4.0f);
   UTIL_TraceMove(src, dst, dont_ignore_monsters, NULL, &tr);
   if (!tr.fAllSolid && !tr.fStartSolid && tr.flFraction >= 1.0f)
      return TRUE;

   // Allow small step/height differences: try tracing from each side's height.
   {
      Vector src = a + Vector(0, 0, 4.0f);
      Vector dst = b + Vector(0, 0, 4.0f);
      dst.z = src.z;
      UTIL_TraceMove(src, dst, dont_ignore_monsters, NULL, &tr);
      if (!tr.fAllSolid && !tr.fStartSolid && tr.flFraction >= 1.0f)
         return TRUE;
   }

   return FALSE;
}

// iterate the direct neighbours of a node in the candidate graph
static int WPG_FloodStep(int cur, int n, int *stack, int &sp, int *comp, int &compn)
{
   int words = (n + 7) / 8;
   int found = 0;

   for (int word = 0; word < words; word++)
   {
      unsigned int bits = g_wpg_adj[cur][word];

      while (bits)
      {
         int bit = 0;
         while (!(bits & (1u << bit)))
            bit++;

         bits &= ~(1u << bit);

         int i = word * 8 + bit;

         if (i >= n)
            break;

         if (!g_wpg_cand_used[i] || g_wpg_visit[i])
            continue;

         g_wpg_visit[i] = 1;
         stack[sp++] = i;
         found++;

         if (comp)
            comp[compn++] = i;
      }
   }

   return found;
}

// Can this candidate be dropped without breaking ITS OWN connected component?
// The sampled floors form separate islands (different levels, rooms that only
// connect via ladders, ...) so a global "everything must be reachable" test
// would never allow a removal. We only require the component of the node to stay
// connected.
static qboolean WPG_CanRemoveNode(int w)
{
   int n = g_wpg_cand_count;
   if (n <= 0 || w < 0 || w >= n)
      return TRUE;

   static int stack[WPG_MAX_CAND];
   static int comp[WPG_MAX_CAND];

   // 1. collect the component of w
   memset(g_wpg_visit, 0, sizeof(g_wpg_visit));
   int sp = 0, compn = 0;
   stack[sp++] = w;
   g_wpg_visit[w] = 1;
   comp[compn++] = w;
   while (sp > 0)
   {
      int cur = stack[--sp];
      WPG_FloodStep(cur, n, stack, sp, comp, compn);
   }

   if (compn <= 1)
      return TRUE;   // isolated node, dropping it is fine

   // 2. drop w and check the rest of the component is still connected
   g_wpg_cand_used[w] = FALSE;
   memset(g_wpg_visit, 0, sizeof(g_wpg_visit));
   sp = 0;
   int reached = 0;
   stack[sp++] = comp[0];
   g_wpg_visit[comp[0]] = 1;
   while (sp > 0)
   {
      int cur = stack[--sp];
      int dummy = 0;
      reached += WPG_FloodStep(cur, n, stack, sp, NULL, dummy);
   }
   g_wpg_cand_used[w] = TRUE;   // caller decides whether to keep it removed

   return (reached == compn - 1);
}

// BFS over the candidate graph: TRUE when every used candidate is reachable
static qboolean WPG_AllConnected(void)
{
   int n = g_wpg_cand_count;
   if (n <= 0)
      return TRUE;

   int root = -1;
   for (int i = 0; i < n; i++)
   {
      if (g_wpg_cand_used[i]) { root = i; break; }
   }
   if (root == -1)
      return TRUE;

   memset(g_wpg_visit, 0, sizeof(g_wpg_visit));
   int stack[WPG_MAX_CAND];
   int sp = 0;
   stack[sp++] = root;
   g_wpg_visit[root] = 1;

   while (sp > 0)
   {
      int cur = stack[--sp];
      for (int i = 0; i < n; i++)
      {
         if (!g_wpg_cand_used[i] || g_wpg_visit[i])
            continue;
         if (WPG_AdjTest(cur, i))
         {
            g_wpg_visit[i] = 1;
            stack[sp++] = i;
         }
      }
   }

   for (int i = 0; i < n; i++)
   {
      if (g_wpg_cand_used[i] && !g_wpg_visit[i])
         return FALSE;
   }
   return TRUE;
}

// process a few grid cells per frame
void WaypointGenerateThink(void)
{
   if (!g_wpg_active)
      return;

   // ---- phase 1: build the reachability graph between candidates ----
   if (g_wpg_phase == 1)
   {
      // every candidate pair is looked at once - the trace only runs for the
      // pairs that are close enough, so a big budget per frame is cheap
      int examined = 0;

      while (examined < 600)
      {
         if (g_wpg_adj_pair >= g_wpg_cand_count * g_wpg_cand_count)
         {
            g_wpg_phase = 4;   // bridge the islands before pruning
            g_wpg_prune_cur = 0;
            {
               int edges = 0;
               for (int a2 = 0; a2 < g_wpg_cand_count; a2++)
                  for (int b2 = a2 + 1; b2 < g_wpg_cand_count; b2++)
                     if (WPG_AdjTest(a2, b2)) edges++;
               UTIL_ConsolePrintf("jk_botti: reachability graph done (%d edges over %d candidates), bridging gaps...\n",
                  edges, g_wpg_cand_count);
            }
            break;
         }
         int a = g_wpg_adj_pair / g_wpg_cand_count;
         int b = g_wpg_adj_pair % g_wpg_cand_count;
         g_wpg_adj_pair++;
         examined++;
         if (a == b) continue;
         if (a > b) continue;
         if ((g_wpg_cand[a] - g_wpg_cand[b]).Length() > REACHABLE_RANGE)
            continue;
         if (WPG_CanReach(g_wpg_cand[a], g_wpg_cand[b]))
         {
            WPG_AdjSet(a, b);
            WPG_AdjSet(b, a);
         }
      }
      if (g_wpg_phase == 1)
         return;
   }

   // ---- phase 4: bridge the islands that the sampling left apart ----
   if (g_wpg_phase == 4)
   {
      int bridges = WPG_BridgeComponents();

      UTIL_ConsolePrintf("jk_botti: added %d gap bridges (%d candidates), pruning to a minimal set...\n",
         bridges, g_wpg_cand_count);

      g_wpg_phase = 2;
      return;
   }

   // ---- phase 2: prune, keeping the graph connected at all times ----
   if (g_wpg_phase == 2)
   {
      int used_count = 0;
      for (int i = 0; i < g_wpg_cand_count; i++)
         if (g_wpg_cand_used[i]) used_count++;

      // Remove nodes while the graph stays connected. A node is dropped when the
      // remaining ones are still all reachable from each other - that keeps the
      // routing intact while cutting the set down to the bare minimum.
      int removed = 0;
      int progress = 1;
      while (progress && removed < 6 && used_count > g_wpg_min_waypoints)
      {
         progress = 0;
         for (int i = 0; i < g_wpg_cand_count && removed < 6 && used_count > g_wpg_min_waypoints; i++)
         {
            if (!g_wpg_cand_used[i]) continue;

            if (!WPG_CanRemoveNode(i))
               continue;                    // needed for connectivity - keep it
            g_wpg_cand_used[i] = FALSE;
            removed++;
            used_count--;
            progress = 1;
         }
      }

      // final: add map objects + survivors
      for (int i = 0; i < g_wpg_keep_count; i++)
      {
         int idx = WaypointAddAtOrigin(g_wpg_keep[i], g_wpg_keep_flags[i], g_wpg_keep_itemflags[i]);
         if (idx >= 0)
            g_wpg_added++;
      }

      int added = 0;
      for (int i = 0; i < g_wpg_cand_count; i++)
      {
         if (!g_wpg_cand_used[i]) continue;
         // do not put a plain waypoint on top of the flag/base waypoint
         if (WPG_NearKeptWaypoint(g_wpg_cand[i])) continue;
         if (WaypointAddAtOrigin(g_wpg_cand[i], 0) >= 0)
            added++;
      }
      g_wpg_added += added;
      g_wpg_phase = 3;
      g_auto_waypoint = g_wpg_saved_autowp;
      UTIL_ConsolePrintf("jk_botti: waypoint generation done (%d map objects + %d minimal of %d candidates = %d total)\n",
         g_wpg_keep_count, added, g_wpg_cand_count, num_waypoints);

      // Calculate minimum expected waypoints for this map (same logic as WaypointLoad)
      float map_mb = WPG_GetMapSizeMB();
      int min_expected = 24;
      if (map_mb >= 8.0f) min_expected = 180;
      else if (map_mb >= 4.0f) min_expected = 120;
      else if (map_mb >= 2.0f) min_expected = 80;
      else if (map_mb >= 1.0f) min_expected = 48;
      else min_expected = 24;

      // CTF/team objective maps usually need more connectivity.
      if (g_is_ctf_map)
      {
         if (map_mb >= 4.0f && min_expected < 160) min_expected = 160;
         else if (map_mb >= 2.0f && min_expected < 120) min_expected = 120;
         else if (min_expected < 80) min_expected = 80;
      }

      // in automatic mode, write the result straight away and reload the map so the
      // fresh waypoint graph is loaded cleanly (similar to CZ navmesh regeneration).
      // Guard: skip reload when the generated set is too sparse to prevent infinite
      // generation/reload loops (e.g. beach_head-like maps).
      if (bot_auto_gen_waypoints && num_waypoints >= min_expected)
      {
         WaypointSave();
         UTIL_ConsolePrintf("jk_botti: waypoints saved automatically (%d >= %d min expected), reloading map to apply...\n",
            num_waypoints, min_expected);
         char cmd[128];
         safevoid_snprintf(cmd, sizeof(cmd), "changelevel %s\n", STRING(gpGlobals->mapname));
         SERVER_COMMAND(cmd);
      }
      else if (bot_auto_gen_waypoints && num_waypoints < min_expected)
      {
         UTIL_ConsolePrintf("jk_botti: waypoint generation produced %d waypoints, but %d minimum expected for %.2f MB map (auto-gen reload suppressed to prevent loop). Map will continue; adjust wp_cell/waypoints or run generation again later.\n",
            num_waypoints, min_expected, map_mb);
      }
      return;
   }

   // ---- phase 0: sample the floors ----
   if (g_wpg_phase != 0)
      return;

   int processed = 0;

   while (processed < WPG_PER_FRAME)
   {
      if (g_wpg_cy >= g_wpg_height)
      {
         // this sampling pass is done - go on with the next one
         g_wpg_pass++;
         g_wpg_cx = 0;
         g_wpg_cy = 0;

         if (g_wpg_pass > 0)
         {
            // Minimal stock: one coarse sampling pass is enough. Fewer, well
            // placed waypoints are better than dense coverage.
            g_wpg_phase = 1;
            g_wpg_adj_pair = 0;
            g_wpg_prune_cur = 0;
            memset(g_wpg_adj, 0, sizeof(g_wpg_adj));
            UTIL_ConsolePrintf("jk_botti: sampled %d candidate floors (%d probes), building reachability graph...\n",
               g_wpg_cand_count, g_wpg_probes);
            return;
         }
         continue;
      }

      // Coarse sampling: every second cell keeps the count low while still
      // covering the map.
      if (g_wpg_pass == 0 && ((g_wpg_cx % 2) || (g_wpg_cy % 2)))
      {
         g_wpg_cx++;
         if (g_wpg_cx >= g_wpg_width) { g_wpg_cx = 0; g_wpg_cy++; }
         continue;
      }

      float x = g_wpg_min.x + g_wpg_cx * WPG_CELL_SIZE;
      float y = g_wpg_min.y + g_wpg_cy * WPG_CELL_SIZE;

      // walk down the column, finding every floor level
      float z = g_wpg_max.z;
      while (z > g_wpg_min.z)
      {
         Vector start(x, y, z);
         Vector floor;
         if (!WPG_FindFloor(start, floor))
         {
            z -= WPG_MAX_DROP * 0.5f;
            g_wpg_probes++;
            continue;
         }

         // headroom check with the standing hull
         {
            TraceResult tr;
            Vector h_src = floor + Vector(0, 0, 4);
            Vector h_dst = floor + Vector(0, 0, 68);
            UTIL_TraceHull(h_src, h_dst, dont_ignore_monsters, head_hull, NULL, &tr);
            if (tr.fStartSolid || tr.flFraction < 1.0f)
            {
               // no standing room - try crouch height
               Vector c_src = floor + Vector(0, 0, 2);
               Vector c_dst = floor + Vector(0, 0, 40);
               UTIL_TraceMove(c_src, c_dst, dont_ignore_monsters, NULL, &tr);
               if (tr.fStartSolid || tr.flFraction < 1.0f)
               {
                  z = floor.z - WPG_MIN_LEVEL;
                  g_wpg_probes++;
                  continue;
               }
            }
         }

         // do we already have a waypoint close to this spot?
         qboolean dup = FALSE;
         for (int i = 0; i < num_waypoints; i++)
         {
            if (waypoints[i].flags & W_FL_DELETED) continue;
            if ((waypoints[i].origin - floor).Length() < WPG_CELL_SIZE * 0.5f)
            {
               dup = TRUE;
               break;
            }
         }

         if (!dup)
         {
            // collect as candidate; the pruning pass decides which ones stay
            if (g_wpg_cand_count < g_wpg_cand_budget)
            {
               g_wpg_cand[g_wpg_cand_count] = floor;
               g_wpg_cand_used[g_wpg_cand_count] = TRUE;
               g_wpg_cand_count++;
               g_wpg_added++;
            }
         }

         z = floor.z - WPG_MIN_LEVEL;
         g_wpg_probes++;
      }

      // next cell
      g_wpg_cx++;
      if (g_wpg_cx >= g_wpg_width)
      {
         g_wpg_cx = 0;
         g_wpg_cy++;
      }

      processed++;
   }
}


// public wrapper so console commands can add waypoints at a bot's position
int WaypointAddAt(edict_t *pEntity)
{
   return WaypointAdd(pEntity);
}

static int WaypointAdd(edict_t *pEntity)
{
   int index;
   int player_index = ENTINDEX(pEntity) - 1;

   index = WaypointFindFreeSlot();
   if (index < 0)
      return -1;

   // save on mapchange
   g_waypoint_updated = TRUE;

   // ladder check
   waypoints[index].flags = (pEntity->v.movetype == MOVETYPE_FLY) ? W_FL_LADDER : 0;

   waypoints[index].itemflags = 0;

   // store the origin (location) of this waypoint (use entity origin)
   waypoints[index].origin = pEntity->v.origin;

   // store the last used waypoint for the auto waypoint code...
   if(player_index >= 0 && player_index < gpGlobals->maxClients)
      players[player_index].last_waypoint = index;

   // set the time that this waypoint was originally displayed...
   wp_display_time[index] = gpGlobals->time;


   Vector start, end;

   start = pEntity->v.origin - Vector(0, 0, 34);
   end = start + Vector(0, 0, 68);

   if ((pEntity->v.flags & FL_DUCKING) == FL_DUCKING && (pEntity->v.flags & FL_ONGROUND) == FL_ONGROUND)
   {
      TraceResult tr;

      Vector v_src = waypoints[index].origin;
      Vector v_dest = waypoints[index].origin;

      /*
      ---
      | |
      |a| ---
      | | |b|
      --- ---
      a = player standing hull, height 72
      b = player ducking hull, height 72/2=36

      Trace ducking hull from ducking origin to top of standing hull + 1 extra unit.

      73 -         ---
      72 -  ^      |X|
            |      ---
      36 - ---  ->
      or.- |X|
       0 - ---
      */

      v_dest.z += 36 + 1;

      UTIL_TraceDuck(v_src, v_dest, ignore_monsters, NULL, &tr);

      // no room to stand up
      if (tr.fAllSolid || tr.fStartSolid || tr.flFraction < 1.0f)
      {
         waypoints[index].flags |= W_FL_CROUCH;  // crouching waypoint

         start = pEntity->v.origin - Vector(0, 0, 17);
         end = start + Vector(0, 0, 34);
      }
      else
      {
         waypoints[index].origin.z += 36/2;

         start = waypoints[index].origin - Vector(0, 0, 34);
         end = start + Vector(0, 0, 68);
      }
   }

   if (pEntity->v.movetype == MOVETYPE_FLY)
      waypoints[index].flags |= W_FL_LADDER;  // waypoint on a ladder


   // search the area near the waypoint for items (HEALTH, AMMO, WEAPON, etc.)
   WaypointSearchItems(pEntity, waypoints[index].origin, index);


   // draw a blue waypoint
   WaypointDrawBeam(pEntity, start, end, 30, 0, 0, 0, 255, 250, 5);

   if(g_waypoint_on)
      EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "weapons/xbow_hit1.wav", 1.0,
                   ATTN_NORM, 0, 100);

   // increment total number of waypoints if adding at end of array...
   if (index == num_waypoints)
      num_waypoints++;

   // calculate all the paths to this new waypoint
   WaypointMakePathsWith(index);

   return index;
}

// For runtime self-heal/breadcrumb waypoints: make links bidirectional when the
// connection is plausibly traversable both ways (flat-ish). This helps gates/
// doorways and return routes without forcing impossible drop reversals.
void WaypointSymmetrizeLinksFlat(int index)
{
   if (index < 0 || index >= num_waypoints)
      return;
   if (waypoints[index].flags & W_FL_DELETED)
      return;

   // Ensure outgoing links have reverse on flat-ish connections.
   PATH &p = paths[index];
   for (int i = 0; i < p.last_idx_used; i++)
   {
      int j = p.index[i];
      if (j < 0 || j >= num_waypoints || j == index)
         continue;
      if (waypoints[j].flags & W_FL_DELETED)
         continue;

      float dz = fabsf(waypoints[j].origin.z - waypoints[index].origin.z);
      if (dz <= 45.0f)
         WaypointAddPath(j, index);
   }

   // Also ensure incoming flat-ish links get outgoing reverse.
   for (int j = 0; j < num_waypoints; j++)
   {
      if (j == index)
         continue;
      if (waypoints[j].flags & W_FL_DELETED)
         continue;

      PATH &pj = paths[j];
      qboolean has_to_index = FALSE;
      for (int k = 0; k < pj.last_idx_used; k++)
      {
         if (pj.index[k] == index) { has_to_index = TRUE; break; }
      }
      if (!has_to_index)
         continue;

      float dz = fabsf(waypoints[j].origin.z - waypoints[index].origin.z);
      if (dz <= 45.0f)
         WaypointAddPath(index, j);
   }
}


#if 0
static int WaypointAddTesting(const Vector &vecOrigin, int flags, int itemflags, qboolean MakePaths)
{
   int index = 0;

   // find the next available slot for the new waypoint...
   while (index < num_waypoints)
   {
      if (waypoints[index].flags & W_FL_DELETED)
         break;

      index++;
   }

   if (index >= MAX_WAYPOINTS)
      return(-1);

   // block saving test waypoints
   g_waypoint_testing = TRUE;

   // ladder check
   waypoints[index].flags = flags;

   waypoints[index].itemflags = itemflags;

   // store the origin (location) of this waypoint
   waypoints[index].origin = vecOrigin;

   // set the time that this waypoint was originally displayed...
   wp_display_time[index] = gpGlobals->time - 10.0f;

   // increment total number of waypoints if adding at end of array...
   if (index == num_waypoints)
      num_waypoints++;

   // calculate all the paths to this new waypoint
   if(MakePaths)
      WaypointMakePathsWith(index);

   return(index);
}


static void WaypointAddAiming(edict_t *pEntity)
{
   int index;

   index = 0;

   // find the next available slot for the new waypoint...
   while (index < num_waypoints)
   {
      if (waypoints[index].flags & W_FL_DELETED)
         break;

      index++;
   }

   if (index >= MAX_WAYPOINTS)
      return;

   // save on mapchange
   g_waypoint_updated = TRUE;

   //..
   waypoints[index].flags = W_FL_AIMING;  // aiming waypoint

   waypoints[index].itemflags = 0;

   Vector v_angle;

   v_angle.y = pEntity->v.v_angle.y;
   v_angle.x = 0;  // reset pitch to horizontal
   v_angle.z = 0;  // reset roll to level

   // store the origin (location) of this waypoint (use entity origin)
   waypoints[index].origin = pEntity->v.origin + UTIL_AnglesToForward(v_angle) * 25;

   // set the time that this waypoint was originally displayed...
   wp_display_time[index] = gpGlobals->time;


   Vector start, end;

   start = pEntity->v.origin - Vector(0, 0, 10);
   end = start + Vector(0, 0, 14);

   // draw a blue waypoint
   WaypointDrawBeam(pEntity, start, end, 30, 0, 0, 0, 255, 250, 5);

   if(g_waypoint_on)
      EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "weapons/xbow_hit1.wav", 1.0,
                   ATTN_NORM, 0, 100);

   // increment total number of waypoints if adding at end of array...
   if (index == num_waypoints)
      num_waypoints++;
}


static void WaypointDelete(edict_t *pEntity)
{
   int index;

   if (num_waypoints < 1)
      return;

   index = WaypointFindNearest(pEntity, 50.0);

   if (index == -1)
      return;

   //..

   if (/*waypoints[index].flags & W_FL_SNIPER ||*/ waypoints[index].flags & W_FL_JUMP)
   {
      int i;
      int min_index = -1;
      float min_distance = 99999.0;
      float distance;

      // search for nearby aiming waypoint and delete it also...
      for (i=0; i < num_waypoints; i++)
      {
         if (waypoints[i].flags & W_FL_DELETED)
            continue;  // skip any deleted waypoints

         if ((waypoints[i].flags & W_FL_AIMING) == 0)
            continue;  // skip any NON aiming waypoints

         distance = (waypoints[i].origin - waypoints[index].origin).Length();

         if ((distance < min_distance) && (distance < 40))
         {
            min_index = i;
            min_distance = distance;
         }
      }

      if (min_index != -1)
      {
         // save on mapchange
         g_waypoint_updated = TRUE;

         waypoints[min_index].flags = W_FL_DELETED;  // not being used
         waypoints[min_index].origin = Vector(0,0,0);
         waypoints[min_index].itemflags = 0;

         wp_display_time[min_index] = 0.0;
      }
   }

   // delete any paths that lead to this index...
   WaypointDeletePath(index);

   // free the path for this index...
   memset(&paths[index], 0, sizeof(paths[index]));

   // save on mapchange
   g_waypoint_updated = TRUE;

   waypoints[index].flags = W_FL_DELETED;  // not being used
   waypoints[index].origin = Vector(0,0,0);
   waypoints[index].itemflags = 0;

   wp_display_time[index] = 0.0;

   if(g_waypoint_on)
      EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "weapons/mine_activate.wav", 1.0, ATTN_NORM, 0, 100);
}


static void WaypointUpdate(edict_t *pEntity)
{
   int index;
   int mask;

   mask = W_FL_HEALTH | W_FL_ARMOR | W_FL_AMMO | W_FL_WEAPON | W_FL_LONGJUMP;

   for (index=0; index < num_waypoints; index++)
   {
      int oldflags = waypoints[index].flags;

      waypoints[index].flags &= ~mask;  // clear the mask bits

      WaypointSearchItems(NULL, waypoints[index].origin, index);

      // flags can be recheck on mapchange
      if(oldflags != waypoints[index].flags)
         g_waypoint_updated = TRUE;
   }
}


// allow player to manually create a path from one waypoint to another
static void WaypointCreatePath(edict_t *pEntity, int cmd)
{
   static int waypoint1 = -1;  // initialized to unassigned
   static int waypoint2 = -1;  // initialized to unassigned

   if (cmd == 1)  // assign source of path
   {
      waypoint1 = WaypointFindNearest(pEntity, 50.0);

      if (waypoint1 == -1)
      {
         // play "cancelled" sound...
         if(g_waypoint_on)
            EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "common/wpn_moveselect.wav", 1.0, ATTN_NORM, 0, 100);

         return;
      }

      // play "start" sound...
      if(g_waypoint_on)
          EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "common/wpn_hudoff.wav", 1.0, ATTN_NORM, 0, 100);

      return;
   }

   if (cmd == 2)  // assign dest of path and make path
   {
      waypoint2 = WaypointFindNearest(pEntity, 50.0);

      if ((waypoint1 == -1) || (waypoint2 == -1))
      {
         // play "error" sound...
         if(g_waypoint_on)
            EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "common/wpn_denyselect.wav", 1.0, ATTN_NORM, 0, 100);

         return;
      }

      g_waypoint_updated = TRUE;
      WaypointAddPath(waypoint1, waypoint2);

      // play "done" sound...
      if(g_waypoint_on)
          EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "common/wpn_hudon.wav", 1.0, ATTN_NORM, 0, 100);
   }
}


// allow player to manually remove a path from one waypoint to another
static void WaypointRemovePath(edict_t *pEntity, int cmd)
{
   static int waypoint1 = -1;  // initialized to unassigned
   static int waypoint2 = -1;  // initialized to unassigned

   if (cmd == 1)  // assign source of path
   {
      waypoint1 = WaypointFindNearest(pEntity, 50.0);

      if (waypoint1 == -1)
      {
         // play "cancelled" sound...
         if(g_waypoint_on)
            EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "common/wpn_moveselect.wav", 1.0, ATTN_NORM, 0, 100);

         return;
      }

      // play "start" sound...
      if(g_waypoint_on)
         EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "common/wpn_hudoff.wav", 1.0, ATTN_NORM, 0, 100);

      return;
   }

   if (cmd == 2)  // assign dest of path and make path
   {
      waypoint2 = WaypointFindNearest(pEntity, 50.0);

      if ((waypoint1 == -1) || (waypoint2 == -1))
      {
         // play "error" sound...
         if(g_waypoint_on)
            EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "common/wpn_denyselect.wav", 1.0, ATTN_NORM, 0, 100);

         return;
      }

      g_waypoint_updated = TRUE;
      WaypointDeletePath(waypoint1, waypoint2);

      // play "done" sound...
      if(g_waypoint_on)
         EMIT_SOUND_DYN2(pEntity, CHAN_WEAPON, "common/wpn_hudon.wav", 1.0, ATTN_NORM, 0, 100);
   }
}
#endif


// Make crouch waypoints normal waypoints where there is room to stand
static int WaypointFixOldConvertCrouching(void)
{
   int count = 0;
   TraceResult tr;

   for(int k = 0; k < num_waypoints; k++)
   {
      if(waypoints[k].flags & W_FL_AIMING || waypoints[k].flags & W_FL_DELETED)
         continue;

      if(!(waypoints[k].flags & W_FL_CROUCH))
         continue;

      Vector v_src = waypoints[k].origin;
      Vector v_dest = waypoints[k].origin;

      v_dest.z += 36 + 1;

      UTIL_TraceDuck(v_src, v_dest, ignore_monsters, NULL, &tr);

      // check if we didn't hit anything, if not then there is room to stand up
      if (!tr.fAllSolid && !tr.fStartSolid && tr.flFraction > 0.999999f)
      {
         count++;

         waypoints[k].flags &= ~W_FL_CROUCH;
         waypoints[k].origin.z += 36/2;

         g_waypoint_updated = TRUE;
      }
   }

   return count;
}


// Remove waypoints floating in mid-air
static int WaypointFixOldRemoveMidAir(void)
{
   int count = 0;
   TraceResult tr;

   for(int k = 0; k < num_waypoints; k++)
   {
      if(waypoints[k].flags & W_FL_AIMING || waypoints[k].flags & W_FL_DELETED || waypoints[k].flags & W_FL_LADDER)
         continue;

      if(POINT_CONTENTS(waypoints[k].origin) == CONTENTS_WATER)
         continue;

      Vector v_src = waypoints[k].origin;
      Vector v_dest = waypoints[k].origin;

      if(waypoints[k].flags & W_FL_CROUCH)
      {
         v_dest.z -= 72/2 + 1;

         UTIL_TraceMove(v_src, v_dest, ignore_monsters, NULL, &tr);
      }
      else
      {
         v_dest.z -= 72/2 - 36/2 + 1;

         UTIL_TraceDuck(v_src, v_dest, ignore_monsters, NULL, &tr);
      }

      // check if we didn't hit anything, if not then it's in mid-air
      if (!tr.fAllSolid && !tr.fStartSolid && tr.flFraction > 0.999999f)
      {
         // delete any paths that lead to this index...
         WaypointDeletePath(k);

         // free the path for this index...
         memset(&paths[k], 0, sizeof(paths[k]));

         g_waypoint_updated = TRUE;

         waypoints[k].flags = W_FL_DELETED;  // not being used
         waypoints[k].origin = Vector(0,0,0);
         waypoints[k].itemflags = 0;

         count++;
      }
   }

   return count;
}


// Remove paths to deleted or unreachable destinations
static int WaypointFixOldRemoveInvalidPaths(void)
{
   int count = 0;

   for(int k = 0; k < num_waypoints; k++)
   {
      if(waypoints[k].flags & (W_FL_AIMING | W_FL_DELETED))
         continue;

      PATH &p = paths[k];
      qboolean Modified = FALSE;
      for(int i = 0; i < p.last_idx_used; i++)
      {
         if(p.index[i] == -1)
            continue;

         if(waypoints[p.index[i]].flags & W_FL_DELETED || p.index[i] == k ||
             !WaypointReachable(waypoints[k].origin, waypoints[p.index[i]].origin, GetReachableFlags(k, p.index[i])))
         {
            count++;

            // remove
            p.index[i] = -1;
            Modified = TRUE;
         }
      }

      if(Modified)
      {
          g_waypoint_updated = TRUE;
      }
   }

   return count;
}


static qboolean WaypointFixOldWaypoints(void)
{
   int crouch_to_normal_count = WaypointFixOldConvertCrouching();
   int midair_count = WaypointFixOldRemoveMidAir();
   int unreachable_path_count = WaypointFixOldRemoveInvalidPaths();

   qboolean Changed = (crouch_to_normal_count || midair_count || unreachable_path_count) ? TRUE : FALSE;

   if(Changed)
   {
      UTIL_ConsolePrintf("Detected pre-1.10 waypoint file, fixed buggy autowaypoints:");

      if(crouch_to_normal_count)
         UTIL_ConsolePrintf("- Convert %d crouch waypoints to normal waypoints.", crouch_to_normal_count);

      if(midair_count)
         UTIL_ConsolePrintf("- Pruned %d mid-air waypoints.", midair_count);

      if(unreachable_path_count)
         UTIL_ConsolePrintf("- Removed %d broken waypoint paths.", unreachable_path_count);
   }

   return(Changed);
}


qboolean WaypointLoad(edict_t *pEntity)
{
   gzFile bfp;
   char mapname[64];
   char filename[256];
   WAYPOINT_HDR header;
   int index, i;
   short int num;
   short int path_index;
   qboolean Changed;

   g_waypoint_updated = FALSE;
   g_waypoint_testing = FALSE;

   safevoid_snprintf(mapname, sizeof(mapname), "%s.wpt", STRING(gpGlobals->mapname));

   UTIL_BuildFileName_N(filename, sizeof(filename), "addons/jk_botti/waypoints", mapname);

   UTIL_ConsolePrintf("Loading waypoint file: %s\n", filename);

   bfp = gzopen(filename, "rb");

   // if file exists, read the waypoint structure from it
   if (bfp != NULL)
   {
      gzread(bfp, &header, sizeof(header));

      header.filetype[7] = 0;
      if (strcmp(header.filetype, WAYPOINT_MAGIC) == 0)
      {
         if (header.waypoint_file_version != WAYPOINT_VERSION)
         {
            UTIL_ConsolePrintf("Incompatible jk_botti waypoint file version!\n");
            UTIL_ConsolePrintf("Waypoints not loaded!\n");

            gzclose(bfp);
            return FALSE;
         }

         // Expunge waypoint files that have not been renewed/pruned to current
         // jk_botti standards so they can be regenerated/updated.
         if (!(header.waypoint_file_flags & WPF_FLAG_RENEWED) ||
             header.waypoint_file_subversion < WPF_SUBVERSION_CURRENT)
         {
            gzclose(bfp);
            UTIL_ConsolePrintf("Waypoint file %s is outdated/not renewed, moving aside for regeneration...\n", filename);
            {
               char bakname[280];
               safevoid_snprintf(bakname, sizeof(bakname), "%s.bak", filename);
               if (rename(filename, bakname) != 0)
                  remove(filename);
            }
            return FALSE;
         }

         header.mapname[31] = 0;

#ifdef WPT_MUST_MATCH_MAPNAME
         if (strcmp(header.mapname, STRING(gpGlobals->mapname)) == 0)
#endif
         {
            WaypointInit();  // remove any existing waypoints

            if (header.number_of_waypoints > MAX_WAYPOINTS)
            {
               UTIL_ConsolePrintf("Waypoint file has too many waypoints (%d > %d)!\n",
                  header.number_of_waypoints, MAX_WAYPOINTS);
               gzclose(bfp);
               return FALSE;
            }

            int count_wp = 0, count_paths = 0;

            for (i=0; i < header.number_of_waypoints; i++)
            {
               gzread(bfp, &waypoints[i], sizeof(waypoints[0]));
               num_waypoints++;

               if(!(waypoints[i].flags & W_FL_DELETED))
                  count_wp++;
            }

            // read and add waypoint paths...
            for (index=0; index < num_waypoints; index++)
            {
               // read the number of paths from this node...
               gzread(bfp, &num, sizeof(num));
               count_paths += num;

               for (i=0; i < num; i++)
               {
                  gzread(bfp, &path_index, sizeof(path_index));

                  if (path_index >= 0 && path_index < MAX_WAYPOINTS)
                     WaypointAddPath(index, path_index);
               }
            }

            g_waypoint_paths = TRUE;  // keep track so path can be freed

            UTIL_ConsolePrintf("- loaded: %d waypoints, %d paths\n", count_wp, count_paths);
         }
#ifdef WPT_MUST_MATCH_MAPNAME
         else
         {
            UTIL_ConsolePrintf("%s jk_botti waypoints are not for this map!\n", filename);

            gzclose(bfp);
            return FALSE;
         }
#endif
      }
      else
      {
         UTIL_ConsolePrintf("%s is not a jk_botti waypoint file!\n", filename);

         gzclose(bfp);
         return FALSE;
      }

      gzclose(bfp);

      Changed = false;

      // very early pre-1.00 version waypoints(v0) had __reserved[4] and no itemflags
      if(header.waypoint_file_subversion < WPF_SUBVERSION_1_00)
      {
         for(int i = 0; i < num_waypoints; i++)
         {
            waypoints[i].itemflags = 0;
         }
      }

      // Check if this waypoint file is already fixed
      if(header.waypoint_file_subversion < WPF_SUBVERSION_1_10)
      {
         Changed = WaypointFixOldWaypoints();
      }

      // Reserved slots in waypoints are not used in WPF_SUBVERSION_1_00 and WPF_SUBVERSION_1_10
      // clean up
      if(header.waypoint_file_subversion <= WPF_SUBVERSION_1_10)
      {
         for(int i = 0; i < num_waypoints; i++)
         {
            waypoints[i].__reserved[0] = 0;
            waypoints[i].__reserved[1] = 0;
            waypoints[i].__reserved[2] = 0;
         }
      }

      // Auto-expunge inadequate waypoint sets so map-size-aware generation can rebuild
      // them (prevents sparse/bad files from persisting when auto-gen is enabled).
      if (num_waypoints > 0 && bot_auto_gen_waypoints)
      {
         float map_mb = WPG_GetMapSizeMB();
         int min_expected = 24;
         if (map_mb >= 8.0f) min_expected = 180;
         else if (map_mb >= 4.0f) min_expected = 120;
         else if (map_mb >= 2.0f) min_expected = 80;
         else if (map_mb >= 1.0f) min_expected = 48;
         else min_expected = 24;

         // CTF/team objective maps usually need more connectivity.
         if (g_is_ctf_map)
         {
            if (map_mb >= 4.0f && min_expected < 160) min_expected = 160;
            else if (map_mb >= 2.0f && min_expected < 120) min_expected = 120;
            else if (min_expected < 80) min_expected = 80;
         }

         if (num_waypoints < min_expected)
         {
            UTIL_ConsolePrintf("Waypoint file %s has too few waypoints (%d < %d expected for %.2f MB, auto-gen), moving aside for regeneration...\n",
               filename, num_waypoints, min_expected, map_mb);
            {
               char bakname[280];
               safevoid_snprintf(bakname, sizeof(bakname), "%s.bak", filename);
               if (rename(filename, bakname) != 0)
                  remove(filename);
            }
            WaypointInit();
            return FALSE;
         }
      }

      WaypointRouteInit(Changed);
   }
   else
   {
      UTIL_ConsolePrintf("Waypoint file %s not found!\n", filename);

      return FALSE;
   }

   return TRUE;
}


static int WaypointNumberOfPaths(int index)
{
   // count the number of paths from this node...
   PATH &p = paths[index];
   int num = 0;

   for(int i = 0; i < p.last_idx_used; i++)
      if (p.index[i] != -1)
         num++;

   return(num);
}


static int WaypointIncomingPathsCount(int index, int exit_count)
{
   int num = 0;

   for(int k = 0; k < num_waypoints; k++)
   {
      PATH &p = paths[k];

      for(int i = 0; i < p.last_idx_used; i++)
      {
         if (p.index[i] == index)
         {
            num++;
            break;
         }
      }

      // exit early if we just want to know if specific number of path point to this waypoint
      if(exit_count > 0 && num >= exit_count)
         return(num);

      continue;
   }

   return(num);
}


// remove dummy waypoints, waypoints that have no paths in or out
static void WaypointTrim(void)
{
   int orphan_count = 0;

   for(int i = 0; i < num_waypoints; i++)
   {
      if(waypoints[i].flags & (W_FL_DELETED | W_FL_AIMING | W_FL_SPAWNADD) )
         continue;

      // get number of paths out from wp
      if(WaypointNumberOfPaths(i) > 0)
         continue;

      // get number of paths to wp
      if(WaypointIncomingPathsCount(i, 1) > 0)
         continue;

      g_waypoint_updated = TRUE;

      waypoints[i].flags = W_FL_DELETED;  // not being used
      waypoints[i].origin = Vector(0,0,0);
      waypoints[i].itemflags = 0;

      orphan_count++;
   }

   if(orphan_count)
      UTIL_ConsolePrintf("Removed %d orphan waypoints.\n", orphan_count);
}


void WaypointSave(void)
{
   char filename[256];
   char mapname[64];
   WAYPOINT_HDR header;
   int index, i;
   short int num;

   if(g_waypoint_testing || !g_waypoint_updated)
      return;

   //
   WaypointTrim();

   safe_strcopy(header.filetype, sizeof(header.filetype), WAYPOINT_MAGIC);

   header.waypoint_file_version = WAYPOINT_VERSION;
   header.waypoint_file_subversion = WPF_SUBVERSION_CURRENT;
   header.waypoint_file_flags = WPF_FLAG_RENEWED;

   header.number_of_waypoints = num_waypoints;

   memset(header.mapname, 0, sizeof(header.mapname));
   safe_strcopy(header.mapname, sizeof(header.mapname), STRING(gpGlobals->mapname));

   safevoid_snprintf(mapname, sizeof(mapname), "%s.wpt", STRING(gpGlobals->mapname));
   UTIL_BuildFileName_N(filename, sizeof(filename), "addons/jk_botti/waypoints", mapname);

   // Automatic backup: keep previous waypoint file as .bak before overwriting.
   {
      char bakname[280];
      safevoid_snprintf(bakname, sizeof(bakname), "%s.bak", filename);
      if (rename(filename, bakname) == 0)
         UTIL_ConsolePrintf("Waypoint backup: %s -> %s\n", filename, bakname);
   }

   UTIL_ConsolePrintf("Saving waypoint file: %s\n", filename);

   gzFile bfp = gzopen(filename, "wb6");
   if (!bfp)
   {
      UTIL_ConsolePrintf("Error: could not open waypoint file for writing: %s\n", filename);
      return;
   }

   // write the waypoint header to the file...
   gzwrite(bfp, &header, sizeof(header));

   int count_wp=0, count_paths=0;

   // write the waypoint data to the file...
   for (index=0; index < num_waypoints; index++)
   {
      gzwrite(bfp, &waypoints[index], sizeof(waypoints[0]));

      if(!(waypoints[index].flags & W_FL_DELETED))
         count_wp++;
   }

   // save the waypoint paths...
   for (index=0; index < num_waypoints; index++)
   {
      // count the number of paths from this node...
      num = WaypointNumberOfPaths(index);
      count_paths += num;

      gzwrite(bfp, &num, sizeof(num));  // write the count

      // now write out each path index...
      PATH &p = paths[index];

      for(i = 0; i < p.last_idx_used; i++)
         if (p.index[i] != -1)  // save path node if it's used
            gzwrite(bfp, &p.index[i], sizeof(p.index[i]));
   }

   UTIL_ConsolePrintf("- saved: %d waypoints, %d paths\n", count_wp, count_paths);

   gzclose(bfp);
}


// Trace downward 1000 units from v_check, compute height adjusted for waterlevel.
// Returns FALSE if trace stuck.
static qboolean WaypointReachableTraceGround(const Vector &v_check, float waterlevel, float &height)
{
   TraceResult tr;
   Vector v_down = v_check;
   v_down.z = v_down.z - 1000.0;  // straight down 1000 units

   UTIL_TraceMove(v_check, v_down, ignore_monsters, NULL, &tr);

   if(tr.fAllSolid || tr.fStartSolid)
   {
      //BUG BUG! what should we do?
      return FALSE;
   }

   height = tr.flFraction * 1000.0;  // height from ground

   //check against waterlevel
   if(v_check.z - height < waterlevel)
   {
      height = v_check.z - waterlevel;
   }

   return TRUE;
}


// Handle ladder (2D dist), very close, underwater, mid-air special cases.
// Returns 1=reachable, 0=unreachable, -1=continue to ground check.
static int WaypointReachableCheckSpecialCases(const Vector &v_src, const Vector &v_dest, const int reachable_flags)
{
   TraceResult tr;

   // special ladder case, if both on same ladder -> ok
   if((reachable_flags & W_FL_LADDER) && (v_src.Make2D() - v_dest.Make2D()).Length() <= 32.0f)
   {
      return 1;
   }

   // very close..
   if((v_dest - v_src).Length() <= 32.0f)
      return 1;

   // check for special case of both waypoints being underwater...
   if ((POINT_CONTENTS( v_src ) == CONTENTS_WATER) &&
       (POINT_CONTENTS( v_dest ) == CONTENTS_WATER))
   {
      return 1;
   }

   // check for special case of waypoint being suspended in mid-air...

   // is dest waypoint higher than src? (45 is max jump height)
   if (v_dest.z > (v_src.z + 45.0))
   {
      Vector v_new_src = v_dest;
      Vector v_new_dest = v_dest;

      v_new_dest.z = v_new_dest.z - 50;  // straight down 50 units

      UTIL_TraceMove(v_new_src, v_new_dest, ignore_monsters, NULL, &tr);

      if(tr.fAllSolid || tr.fStartSolid)
      {
         //BUG BUG! what should we do?
         return 0;
      }

      // check if we didn't hit anything, if not then it's in mid-air
      if (tr.flFraction > 0.999999f)
      {
         return 0;  // can't reach this one
      }
   }

   return -1;  // continue to ground check
}


// Step 10 units at a time, trace ground height, check jump limit (45 units).
static qboolean WaypointReachableCheckGroundPath(const Vector &v_src, const Vector &v_dest, float waterlevel)
{
   float curr_height, last_height;

   Vector v_direction = (v_dest - v_src).Normalize();  // 1 unit long
   Vector v_check = v_src + v_direction * 16.0f;
   Vector v_check_dest = v_dest - v_direction * 16.0f;

   if(!WaypointReachableTraceGround(v_check, waterlevel, last_height))
      return FALSE;

   last_height += v_direction.z * 16.0f;  // we skipped 16 units, add height to calculations

   float distance = (v_check_dest - v_check).Length();  // distance from goal

   while (distance > 10.0f)
   {
      // move 10 units closer to the goal...
      v_check = v_check + (v_direction * 10.0f);

      if(!WaypointReachableTraceGround(v_check, waterlevel, curr_height))
         return FALSE;

      // is the difference in the last height and the current height
      // higher that the jump height?
      if ((last_height - curr_height) > 45.0f)
      {
         // can't get there from here...
         return FALSE;
      }

      last_height = curr_height;

      distance = (v_check_dest - v_check).Length();  // distance from goal
   }

   // we skipped last 16 units and there still is some distance left
   // NOTE: original code intentionally(?) omits waterlevel adjustment here
   {
      TraceResult tr;
      Vector v_down = v_dest;
      v_down.z = v_down.z - 1000.0;  // straight down 1000 units

      UTIL_TraceMove(v_dest, v_down, ignore_monsters, NULL, &tr);

      if(tr.fAllSolid || tr.fStartSolid)
      {
         //BUG BUG! what should we do?
         return FALSE;
      }

      curr_height = tr.flFraction * 1000.0;  // height from ground
   }

   // is the difference in the last height and the current height
   // higher that the jump height?
   if ((last_height - curr_height) > 45.0f)
   {
      // can't get there from here...
      return FALSE;
   }

   return TRUE;
}


static qboolean WaypointReachable(const Vector &v_src, const Vector &v_dest, const int reachable_flags)
{
   TraceResult tr;
   float waterlevel;

   float distance = (v_dest - v_src).Length();

   // is the destination close enough?
   if (distance < REACHABLE_RANGE)
   {
      // check if this waypoint is "visible"...
      if(reachable_flags & (W_FL_LADDER | W_FL_CROUCH))
         UTIL_TraceMove( v_src, v_dest, ignore_monsters, NULL, &tr );
      else
         UTIL_TraceHull( v_src, v_dest, ignore_monsters, head_hull, NULL, &tr );

      // if waypoint is visible from current position (even behind head)...
      if (!tr.fAllSolid && !tr.fStartSolid && tr.flFraction > 0.999999f)
      {
         int special = WaypointReachableCheckSpecialCases(v_src, v_dest, reachable_flags);
         if(special >= 0)
            return special ? TRUE : FALSE;

         // get source water level
         if(POINT_CONTENTS( v_src ) == CONTENTS_WATER)
         {
            waterlevel = -99999;

            Vector v_direction = (v_dest - v_src).Normalize();  // 1 unit long
            Vector v_check = v_src;

            if(v_direction.z > 0.0f)
            {
               // go upwards until get to air
               while((v_dest - v_check).Length() <= (v_dest - v_src).Length())
               {
                  // advance one unit upwards
                  v_check = v_check + v_direction * (1.0f / v_direction.z);

                  if(POINT_CONTENTS( v_check ) == CONTENTS_EMPTY)
                  {
                     waterlevel = round(v_check.z);
                     break;
                  }
               }
            }
         }
         else
         {
            // outside map area (lowest level on map is -4096)
            waterlevel = -99999;
         }

         return WaypointReachableCheckGroundPath(v_src, v_dest, waterlevel);
      }
   }

   return FALSE;
}


// find the nearest reachable waypoint
int WaypointFindReachable(edict_t *pEntity, float range)
{
   int i, min_index=-1;
   float distance;
   float min_distance;
   TraceResult tr;

   // find the nearest waypoint...

   min_distance = 99999.0;

   for (i=0; i < num_waypoints; i++)
   {
      if (waypoints[i].flags & (W_FL_DELETED | W_FL_AIMING))
         continue;  // skip any deleted & aiming waypoints

      distance = (waypoints[i].origin - pEntity->v.origin).Length();

      if (distance < min_distance)
      {
         // if waypoint is visible from current position (even behind head)...
         UTIL_TraceMove( pEntity->v.origin + pEntity->v.view_ofs, waypoints[i].origin,
                         ignore_monsters, pEntity->v.pContainingEntity, &tr );

         if (tr.flFraction > 0.999999f)
         {
            if (WaypointReachable(pEntity->v.origin, waypoints[i].origin, GetReachableFlags(pEntity, i)))
            {
               min_index = i;
               min_distance = distance;
            }
         }
      }
   }

   // if not close enough to a waypoint then just return
   if (min_distance > range)
      return -1;

   return min_index;

}


#if _DEBUG
void WaypointPrintInfo(edict_t *pEntity)
{
   char msg[80];
   int index;
   int flags;

   // find the nearest waypoint...
   index = WaypointFindNearest(pEntity, 50.0);

   if (index == -1)
      return;

   safevoid_snprintf(msg, sizeof(msg), "Waypoint %d of %d total\n", index, num_waypoints);
   ClientPrint(pEntity, HUD_PRINTNOTIFY, msg);

   flags = waypoints[index].flags;

   if (flags & W_FL_LIFT_START)
      ClientPrint(pEntity, HUD_PRINTNOTIFY, "This waypoint is start of lift\n");

   if (flags & W_FL_LIFT_END)
      ClientPrint(pEntity, HUD_PRINTNOTIFY, "This waypoint is end of lift\n");

   if (flags & W_FL_LADDER)
      ClientPrint(pEntity, HUD_PRINTNOTIFY, "This waypoint is on a ladder\n");

   if (flags & W_FL_DOOR)
      ClientPrint(pEntity, HUD_PRINTNOTIFY, "This is a door waypoint\n");

   if (flags & W_FL_HEALTH)
      ClientPrint(pEntity, HUD_PRINTNOTIFY, "There is health near this waypoint\n");

   if (flags & W_FL_ARMOR)
      ClientPrint(pEntity, HUD_PRINTNOTIFY, "There is armor near this waypoint\n");

   if (flags & W_FL_AMMO)
      ClientPrint(pEntity, HUD_PRINTNOTIFY, "There is ammo near this waypoint\n");

   if (flags & W_FL_WEAPON)
      ClientPrint(pEntity, HUD_PRINTNOTIFY, "There is a weapon near this waypoint\n");

   if (flags & W_FL_JUMP)
      ClientPrint(pEntity, HUD_PRINTNOTIFY, "Bot will jump here\n");

//   if (flags & W_FL_SNIPER)
//      ClientPrint(pEntity, HUD_PRINTNOTIFY, "This is a sniper waypoint\n");
}
#endif


// Search all waypoints for nearest reachable one. Also finds one-path waypoint
// candidate via onepath_wpt ref. Returns min_distance.
static float WaypointAutowayFindNearest(int idx, edict_t *pEntity, float target_distance, int &onepath_wpt)
{
   float min_distance = 99999.0f;
   onepath_wpt = -1;

   for (int i=0; i < num_waypoints; i++)
   {
      if (waypoints[i].flags & (W_FL_DELETED|W_FL_AIMING|W_FL_LIFT_END))
         continue;

      if (!WaypointReachable(pEntity->v.origin, waypoints[i].origin, GetReachableFlags(pEntity, i)))
         continue;

      float distance = (waypoints[i].origin - pEntity->v.origin).Length();
      if (distance < min_distance)
      {
         min_distance = distance;
      }

      // special code that does linking of two waypoints that are unreachable to each other
      // and are reachable to this location. Other end is waypoint with one or none path.
      if(distance < target_distance && distance >= 64.0f && onepath_wpt == -1 && i != players[idx].last_waypoint && WaypointNumberOfPaths(i) <= 1)
      {
         onepath_wpt = i;
      }
   }

   return min_distance;
}


// Check if two isolated waypoints can be bridged through current position.
// Returns TRUE if waypoint added.
static qboolean WaypointAutowayCheckBridge(int idx, edict_t *pEntity, float target_distance, int onepath_wpt)
{
   for (int i=0; i < num_waypoints; i++)
   {
      if (waypoints[i].flags & (W_FL_DELETED|W_FL_AIMING|W_FL_LIFT_END))
         continue;

      // distance between isn't too much
      if ((waypoints[i].origin - waypoints[onepath_wpt].origin).Length() >= 350.0f)
         continue;

      // need to be reachable to current player location
      if (!WaypointReachable(pEntity->v.origin, waypoints[i].origin, GetReachableFlags(pEntity, i)))
         continue;

      // waypoints are unreachable to each other
      if (!WaypointReachable(waypoints[i].origin, waypoints[onepath_wpt].origin, GetReachableFlags(onepath_wpt, i)))
      {
         WaypointAdd(pEntity);
         WaypointAddBlock(pEntity->v.origin);
         return TRUE;
      }
   }

   return FALSE;
}


// Check for long routes that can be shortcut by a new waypoint.
// Returns TRUE if waypoint added.
static qboolean WaypointAutowayCheckPathCut(edict_t *pEntity)
{
   for (int i=0; i < num_waypoints; i++)
   {
      if (waypoints[i].flags & (W_FL_DELETED|W_FL_AIMING|W_FL_LIFT_END))
         continue;

      if((waypoints[i].origin - pEntity->v.origin).Length() < 64.0f)
         continue;

      // need to be reachable to current player location
      if (!WaypointReachable(pEntity->v.origin, waypoints[i].origin, GetReachableFlags(pEntity, i)) ||
          !WaypointReachable(waypoints[i].origin, pEntity->v.origin, GetReachableFlags(i, pEntity)))
         continue;

      for (int k=0; k < num_waypoints; k++)
      {
         if (waypoints[k].flags & (W_FL_DELETED|W_FL_AIMING|W_FL_LIFT_END))
            continue;

         if((waypoints[k].origin - pEntity->v.origin).Length() < 64.0f)
            continue;

         // valid?
         if (!WaypointIsRouteValid(i, k))
            continue;

         // is it long route?
         if (WaypointDistanceFromTo(i, k) < 1600.0f)
            continue;

         // need to be reachable to current player location
         if (!WaypointReachable(pEntity->v.origin, waypoints[k].origin, GetReachableFlags(pEntity, k)) ||
             !WaypointReachable(waypoints[k].origin, pEntity->v.origin, GetReachableFlags(k, pEntity)))
            continue;

         WaypointAdd(pEntity);
         WaypointAddBlock(pEntity->v.origin);
         return TRUE;
      }
   }

   return FALSE;
}


static void WaypointAutowaypointing(int idx, edict_t *pEntity)
{
   float distance;

   // only if on ground or on ladder or under water
   if((pEntity->v.flags & FL_ONGROUND) != FL_ONGROUND && pEntity->v.movetype != MOVETYPE_FLY && pEntity->v.waterlevel == 0)
      return;

   // on moving platform or train?
   if(!FNullEnt(pEntity->v.groundentity) && (pEntity->v.groundentity->v.speed > 0.0f || pEntity->v.groundentity->v.avelocity != Vector(0, 0, 0)))
      return;

   // moving with grapple (op4)
   if(pEntity->v.movetype == MOVETYPE_FLY && pEntity->v.flags & FL_IMMUNE_LAVA)
      return;

   // more waypoints on ladders
   float target_distance = (pEntity->v.movetype == MOVETYPE_FLY) ? 65.0f : 200.0f;

   // find the distance from the last used waypoint
   if(players[idx].last_waypoint == -1)
      distance = 99999.0f;
   else
      distance = (waypoints[players[idx].last_waypoint].origin - pEntity->v.origin).Length();

   if (distance < target_distance)
      return;

   int onepath_wpt;
   float min_distance = WaypointAutowayFindNearest(idx, pEntity, target_distance, onepath_wpt);

   // make sure nearest waypoint is far enough away...
   if (min_distance >= target_distance)
   {
      WaypointAdd(pEntity);
      WaypointAddBlock(pEntity->v.origin);
      return;
   }

   if(onepath_wpt != -1 && min_distance >= 64.0f)
   {
      if(WaypointAutowayCheckBridge(idx, pEntity, target_distance, onepath_wpt))
         return;
   }

   // checking index 0 twice -> is matrix initialized?
   // make sure we are not too close to resently added route/path-cutting waypoint
   if(WaypointIsRouteValid(0, 0) && !WaypointInBlockRadius(pEntity->v.origin))
   {
      // check waypoints around this area, then add waypoint if route between waypoints is more than 1000.0 units
      WaypointAutowayCheckPathCut(pEntity);
   }
}


void WaypointThink(edict_t *pEntity)
{
   float distance, min_distance;
   Vector start, end;
   int i, idx, index=0;

   idx = ENTINDEX(pEntity) - 1;
   if(idx < 0 || idx >= gpGlobals->maxClients)
      return;

   // is auto waypoint on?
   // is player on ground, underwater or ladder?
   if(g_auto_waypoint)
   {
      WaypointAutowaypointing(idx, pEntity);
   }

   min_distance = 99999.0f;

   if (g_waypoint_on)  // display the waypoints if turned on...
   {
      for (i=0; i < num_waypoints; i++)
      {
         if (waypoints[i].flags & (W_FL_DELETED|W_FL_AIMING))
            continue;

         distance = (waypoints[i].origin - pEntity->v.origin).Length();

         if (distance < 500.0f)
         {
            if (distance < min_distance)
            {
               index = i; // store index of nearest waypoint
               min_distance = distance;
            }

            if ((wp_display_time[i] + 1.0) < gpGlobals->time)
            {
               if (waypoints[i].flags & W_FL_CROUCH)
               {
                  start = waypoints[i].origin - Vector(0, 0, 17);
                  end = start + Vector(0, 0, 34);
               }
               else if (waypoints[i].flags & W_FL_AIMING)
               {
                  start = waypoints[i].origin + Vector(0, 0, 10);
                  end = start + Vector(0, 0, 14);
               }
               else
               {
                  start = waypoints[i].origin - Vector(0, 0, 34);
                  end = start + Vector(0, 0, 68);
               }

               if(waypoints[i].flags & W_FL_CROUCH)
               {
                  // draw a yellow waypoint
                  WaypointDrawBeam(pEntity, start, end, 30, 0, 250, 250, 0, 250, 5);
               }
               else if(waypoints[i].flags & W_FL_LADDER)
               {
                  // draw a purple waypoint
                  WaypointDrawBeam(pEntity, start, end, 30, 0, 250, 0, 250, 250, 5);
               }
               else if(waypoints[i].flags & W_FL_LIFT_START)
               {
                  // draw a red waypoint
                  WaypointDrawBeam(pEntity, start, end, 30, 0, 255, 0, 0, 250, 5);
               }
               else if(waypoints[i].flags & W_FL_LIFT_END)
               {
                  // draw a green waypoint
                  WaypointDrawBeam(pEntity, start, end, 30, 0, 0, 255, 0, 250, 5);
               }
               else
               {
                  // draw a blue waypoint
                  WaypointDrawBeam(pEntity, start, end, 30, 0, 0, 0, 255, 250, 5);
               }

               wp_display_time[i] = gpGlobals->time;
            }
         }
      }

      // check if path waypointing is on...
      if (g_path_waypoint)
      {
         // check if player is close enough to a waypoint and time to draw path...
         if ((min_distance <= 50.0f) && (f_path_time <= gpGlobals->time))
         {
            f_path_time = gpGlobals->time + 1.0;

            PATH &p = paths[index];

            for(i = 0; i < p.last_idx_used; i++)
            {
               if (p.index[i] != -1)
               {
                  Vector v_src = waypoints[index].origin;
                  Vector v_dest = waypoints[p.index[i]].origin;

                  // draw a white line to this index's waypoint
                  WaypointDrawBeam(pEntity, v_src, v_dest, 10, 2, 250, 250, 250, 200, 10);
               }
            }
         }
      }
   }
}


static void WaypointSaveFloydsMatrix(unsigned short *shortest_path, unsigned short *from_to)
{
   char filename[256];
   char mapname[64];
   int num_items;
   gzFile bfp;
   int array_size;

   array_size = route_num_waypoints * route_num_waypoints;

   //
   safevoid_snprintf(mapname, sizeof(mapname), "%s.matrix", STRING(gpGlobals->mapname));

   UTIL_BuildFileName_N(filename, sizeof(filename), "addons/jk_botti/waypoints", mapname);

   bfp = gzopen(filename, "wb6");

   if (bfp != NULL)
   {
      num_items = gzwrite(bfp, "jkbotti_matrixA\0", 16);
      if (num_items != 16)
      {
         // if couldn't write enough data, close file and delete it
         gzclose(bfp);
         unlink(filename);

         UTIL_ConsolePrintf("[matrix save] - Error writing waypoint matrix (code: %d)!\n", 1);
      }
      else
      {
         num_items = gzwrite(bfp, shortest_path, sizeof(unsigned short) * array_size) / sizeof(unsigned short);

         if (num_items != array_size)
         {
            // if couldn't write enough data, close file and delete it
            gzclose(bfp);
            unlink(filename);

            UTIL_ConsolePrintf("[matrix save] - Error writing waypoint matrix (code: %d)!\n", 2);
         }
         else
         {
            num_items = gzwrite(bfp, "jkbotti_matrixB\0", 16);
            if (num_items != 16)
            {
               // if couldn't write enough data, close file and delete it
               gzclose(bfp);
               unlink(filename);

               UTIL_ConsolePrintf("[matrix save] - Error writing waypoint matrix (code: %d)!\n", 3);
            }
            else
            {
               num_items = gzwrite(bfp, from_to, sizeof(unsigned short) * array_size) / sizeof(unsigned short);

               gzclose(bfp);

               if (num_items != array_size)
               {
                  // if couldn't write enough data, delete file
                  unlink(filename);

                  UTIL_ConsolePrintf("[matrix save] - Error writing waypoint matrix (code: %d)!\n", 4);
               }
               else
               {
                  UTIL_ConsolePrintf("[matrix save] Waypoint matrix '%s' saved.\n", filename);
               }
            }
         }
      }
   }
   else
   {
      UTIL_ConsolePrintf("[matrix save] - Error writing waypoint matrix (code: %d)!\n", 0);
   }
}


void WaypointSaveFloydsMatrix(void)
{
   return WaypointSaveFloydsMatrix(shortest_path, from_to);
}


static struct {
   int state;
   unsigned int x, y, z;
   int changed;
   int escaped;
} slow_floyds = {-1,0,0,0,0,0};

static void WaypointSlowFloydsStop(void)
{
   slow_floyds.state = -1;
}

int WaypointSlowFloydsState(void)
{
   return(slow_floyds.state);
}

static int WaypointSlowFloyds(unsigned short *shortest_path, unsigned short *from_to)
{
   unsigned int x, y, z;
   int changed;
   int distance;

   if(slow_floyds.state == -1)
      return -1;

   // The state machine can outlive the matrix it was started for (for example
   // when a sparse waypoint file is expunged mid-load or the map changes while
   // the matrix is still being calculated). Never write through a cleared
   // matrix pointer.
   if(unlikely(shortest_path == NULL || from_to == NULL))
   {
      slow_floyds.state = -1;
      return -1;
   }

   if(slow_floyds.state == 0)
   {
      // the begining
      wp_matrix_initialized = FALSE;
      slow_floyds.x = 0;
      slow_floyds.y = 0;
      slow_floyds.z = 0;
      slow_floyds.changed = 1;
      slow_floyds.escaped = 0;

      slow_floyds.state = 1;

      for (y=0; y < route_num_waypoints; y++)
      {
         for (z=0; z < route_num_waypoints; z++)
         {
            from_to[y * route_num_waypoints + z] = z;
         }
      }

      return 1;
   }

   if(slow_floyds.state == 1)
   {
      // middle, the slowest part
      int max_count = 50;

      x = slow_floyds.x;
      y = slow_floyds.y;
      z = slow_floyds.z;
      changed = slow_floyds.changed;

      if(slow_floyds.escaped)
      {
         slow_floyds.escaped = 0;
         goto escape_return;
      }

      while(changed)
      {
         changed = 0;

         for (x=0; x < route_num_waypoints; x++)
         {
            for (y=0; y < route_num_waypoints; y++)
            {
               if(max_count-- <= 0)
               {
                  slow_floyds.x = x;
                  slow_floyds.y = y;
                  slow_floyds.z = z;
                  slow_floyds.changed = changed;
                  slow_floyds.escaped = 1;
                  return 1;
               }
               z = 0;  // reset z for normal iteration
escape_return:

               for (; z < route_num_waypoints; z++)
               {
                  if ((shortest_path[y * route_num_waypoints + x] == WAYPOINT_UNREACHABLE) ||
                      (shortest_path[x * route_num_waypoints + z] == WAYPOINT_UNREACHABLE))
                     continue;

                  distance = shortest_path[y * route_num_waypoints + x] +
                             shortest_path[x * route_num_waypoints + z];

                  if (distance > WAYPOINT_MAX_DISTANCE)
                     distance = WAYPOINT_MAX_DISTANCE;

                  if ((distance < shortest_path[y * route_num_waypoints + z]) ||
                      (shortest_path[y * route_num_waypoints + z] == WAYPOINT_UNREACHABLE))
                  {
                     shortest_path[y * route_num_waypoints + z] = distance;
                     from_to[y * route_num_waypoints + z] = from_to[y * route_num_waypoints + x];
                     changed = 1;
                  }
               }
            }
         }
      }

      if(changed == 0)
      {
         // we have hit the end
         slow_floyds.state = -1;

         for (x=0; x < route_num_waypoints; x++)
         {
            for (y=0; y < route_num_waypoints; y++)
               if (shortest_path[x * route_num_waypoints + y] == WAYPOINT_UNREACHABLE)
                  from_to[x * route_num_waypoints + y] = WAYPOINT_UNREACHABLE;
         }

         wp_matrix_initialized = TRUE;
         wp_matrix_save_on_mapend = TRUE;

         UTIL_ConsolePrintf("[matrix calc] - waypoint path calculations complete!\n");

         return -1;
      }

      slow_floyds.x = x;
      slow_floyds.y = y;
      slow_floyds.z = z;
      slow_floyds.changed = changed;

      return 1;
   }

   slow_floyds.state = -1;
   return -1;
}


int WaypointSlowFloyds(void)
{
   return WaypointSlowFloyds(shortest_path, from_to);
}


// Try loading .matrix file: check timestamps, validate headers, read data.
// Returns TRUE if loaded successfully.
static qboolean WaypointRouteInitLoadCached(qboolean ForceRebuild, unsigned int array_size)
{
   char filename2[256];
   char mapname[64];

   safevoid_snprintf(mapname, sizeof(mapname), "%s.matrix", STRING(gpGlobals->mapname));
   UTIL_BuildFileName_N(filename2, sizeof(filename2), "addons/jk_botti/waypoints", mapname);

   // does the ".matrix" file exist?
   if (ForceRebuild || access(filename2, 0) != 0)
      return FALSE;

   char filename[256];
   safevoid_snprintf(mapname, sizeof(mapname), "%s.wpt", STRING(gpGlobals->mapname));
   UTIL_BuildFileName_N(filename, sizeof(filename), "addons/jk_botti/waypoints", mapname);

   int file1 = open(filename, O_RDONLY);
   int file2 = open(filename2, O_RDONLY);

   if (file1 < 0 || file2 < 0)
   {
      if (file1 >= 0) close(file1);
      if (file2 >= 0) close(file2);
      return FALSE;
   }

   struct stat stat1, stat2;
   fstat(file1, &stat1);
   fstat(file2, &stat2);

   close(file1);
   close(file2);

   if (stat1.st_mtime > stat2.st_mtime)  // is ".wpt" newer than ".matrix" file?
   {
      UTIL_ConsolePrintf("[matrix load] - Waypoint file is newer than matrix file, recalculating...\n");
      return FALSE;
   }

   UTIL_ConsolePrintf("[matrix load] - loading jk_botti waypoint path matrix\n");

   shortest_path = waypoint_matrix_mem_array_shortest_path;
   memset(shortest_path, 0, sizeof(unsigned short) * array_size);

   from_to = waypoint_matrix_mem_array_from_to_array;
   memset(from_to, 0, sizeof(unsigned short) * array_size);

   gzFile bfp = gzopen(filename2, "rb");

   if (bfp != NULL)
   {
      char header[16];
      unsigned int num_items;
      qboolean ok = FALSE;

      // first read header 'jkbotti_matrixA\0', 16 bytes
      num_items = gzread(bfp, header, 16);
      if(num_items != 16 || strcmp(header, "jkbotti_matrixA") != 0)
      {
         UTIL_ConsolePrintf("[matrix load] - error reading first matrix file header, recalculating...\n");
      }
      else
      {
         num_items = gzread(bfp, shortest_path, sizeof(unsigned short) * array_size) / sizeof(unsigned short);

         if (num_items != array_size)
         {
            UTIL_ConsolePrintf("[matrix load] - error reading enough path items, recalculating...\n");
         }
         else
         {
            // read header 'jkbotti_matrixB\0', 16 bytes
            num_items = gzread(bfp, header, 16);
            if(num_items != 16 || strcmp(header, "jkbotti_matrixB") != 0)
            {
               UTIL_ConsolePrintf("[matrix load] - error reading second matrix file header, recalculating...\n");
            }
            else
            {
               num_items = gzread(bfp, from_to, sizeof(unsigned short) * array_size) / sizeof(unsigned short);

               if (num_items != array_size)
               {
                  UTIL_ConsolePrintf("[matrix load] - error reading enough path items, recalculating...\n");
               }
               else
               {
                  ok = TRUE;
               }
            }
         }
      }

      gzclose(bfp);

      if (ok)
      {
         wp_matrix_initialized = TRUE;
         wp_matrix_save_on_mapend = FALSE;
         return TRUE;
      }

      // Bad/corrupt/incompatible matrix cache: delete it so it won't spam on every load.
      unlink(filename2);
      shortest_path = NULL;
      from_to = NULL;
      wp_matrix_initialized = FALSE;
      return FALSE;
   }
   else
   {
      UTIL_ConsolePrintf("[matrix load] - Error reading waypoint paths!\n");
      unlink(filename2);
      shortest_path = NULL;
      from_to = NULL;
      wp_matrix_initialized = FALSE;
      return FALSE;
   }
}


// Initialize shortest_path from WAYPOINT_UNREACHABLE, zero diagonal, populate from waypoint paths.
static void WaypointRouteInitBuildDirectPaths(unsigned int array_size)
{
   unsigned int index, row;
   int i, offset;
   float distance;

   UTIL_ConsolePrintf("[matrix calc] - calculating jk_botti waypoint path matrix\n");

   shortest_path = waypoint_matrix_mem_array_shortest_path;
   memset(shortest_path, 0, sizeof(unsigned short) * array_size);

   from_to = waypoint_matrix_mem_array_from_to_array;
   memset(from_to, 0, sizeof(unsigned short) * array_size);

   unsigned short *pShortestPath = shortest_path;

   for (index=0; index < array_size; index++)
      pShortestPath[index] = WAYPOINT_UNREACHABLE;

   for (index=0; index < route_num_waypoints; index++)
      pShortestPath[index * route_num_waypoints + index] = 0;  // zero diagonal

   for (row=0; row < route_num_waypoints; row++)
   {
      PATH &p = paths[row];

      for(i = 0; i < p.last_idx_used; i++)
      {
         if(p.index[i] == -1)
            continue;

         index = p.index[i];

         distance = (waypoints[row].origin - waypoints[index].origin).Length();

         if(waypoints[row].flags & W_FL_DELETED || waypoints[index].flags & W_FL_DELETED)
            UTIL_ConsolePrintf("[matrix calc] - ERROR: Path to deleted waypoint detected.\n");

         if (distance > WAYPOINT_MAX_DISTANCE)
            distance = WAYPOINT_MAX_DISTANCE;

         if (!(waypoints[row].flags & W_FL_LIFT_START && waypoints[index].flags & W_FL_LIFT_END) && distance > REACHABLE_RANGE)
         {
            UTIL_ConsolePrintf("[matrix calc] - Waypoint path distance %4.1f > %4.1f at from %d to %d:\n", distance, (float)REACHABLE_RANGE, row, index);
         }
         else
         {
            offset = row * route_num_waypoints + index;
            pShortestPath[offset] = (unsigned short)distance;
         }
      }
   }
}


static void WaypointRouteInit(qboolean ForceRebuild)
{
   wp_matrix_initialized = FALSE;
   wp_matrix_save_on_mapend = FALSE;

   if (num_waypoints == 0)
      return;

   // save number of current waypoints in case waypoints get added later
   route_num_waypoints = num_waypoints;
   unsigned int array_size = route_num_waypoints * route_num_waypoints;

   JKASSERT(array_size > MAX_WAYPOINT_MATRIX);

   if (!WaypointRouteInitLoadCached(ForceRebuild, array_size))
   {
      WaypointRouteInitBuildDirectPaths(array_size);

      // Initialize run of Floyd's Algorithm to generate the from_to matrix...
      wp_matrix_save_on_mapend = FALSE;
      wp_matrix_initialized = FALSE;

      // activate state machine
      slow_floyds.state = 0;
   }
}


int WaypointRouteFromTo(int src, int dest)
{
   // new waypoints come effective on mapchange
   if(!WaypointIsRouteValid(src, dest))
      return WAYPOINT_UNREACHABLE;

   return (int)from_to[src * route_num_waypoints + dest];
}


float WaypointDistanceFromTo(int src, int dest)
{
   // new waypoints come effective on mapchange
   if(!WaypointIsRouteValid(src, dest))
      return (float)WAYPOINT_MAX_DISTANCE;

   return (float)(shortest_path[src * route_num_waypoints + dest]);
}
