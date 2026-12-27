// SONIC ROBO BLAST 2
//-----------------------------------------------------------------------------
// Copyright (C) 1993-1996 by id Software, Inc.
// Copyright (C) 1998-2000 by DooM Legacy Team.
// Copyright (C) 1999-2024 by Sonic Team Junior.
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------
/// \file  m_config.cpp
/// \brief configuration file saving/loading

//
// DEFAULTS
//

extern "C"
{
#include "m_config.h"
#include "w_wad.h"
#include "g_input.h"
#include "m_misc.h"
#include "m_argv.h"
#include "netcode/d_clisrv.h"
#include "d_main.h"
#include "z_zone.h"
#include "g_game.h"
#include "doomstat.h"

// Android
#include "android/apk_main.h"

}

char configfile[MAX_WADPATH];
char bnpconfigfile[MAX_WADPATH];

// ==========================================================================
//                          CONFIGURATION
// ==========================================================================
static boolean gameconfig_loaded = false; // true once config.cfg loaded AND executed
// archiNiko: now also waits until CV_CLIENT stuff is set (bnpconfig.cfg)

/** Saves a player's config, possibly to a particular file.
  *
  * \sa Command_LoadConfig_f
  * \todo bnpconfig support probably (will do eventually)
  */
void Command_SaveConfig_f(void)
{
	char tmpstr[MAX_WADPATH];

	if (COM_Argc() < 2)
	{
		CONS_Printf(M_GetText("saveconfig <filename[.cfg]> [-silent] : save config to a file\n"));
		return;
	}

	APK_CHECK_FOR_STORAGE_ACCESS({ return; })

	strcpy(tmpstr, COM_Argv(1));
	FIL_ForceExtension(tmpstr, ".cfg");

	M_SaveConfig(tmpstr, false);
	if (stricmp(COM_Argv(2), "-silent"))
		CONS_Printf(M_GetText("config saved as %s\n"), configfile);
}

/** Loads a game config, possibly from a particular file.
  *
  * \sa Command_SaveConfig_f, Command_ChangeConfig_f
  * \todo bnpconfig support probably (will do eventually)
  */
void Command_LoadConfig_f(void)
{
	if (COM_Argc() != 2)
	{
		CONS_Printf(M_GetText("loadconfig <filename[.cfg]> : load config from a file\n"));
		return;
	}

	strcpy(configfile, COM_Argv(1));
	FIL_ForceExtension(configfile, ".cfg");

	// load default control
	G_ClearAllControlKeys();
	G_CopyControls(gamecontrol, gamecontroldefault[gcs_fps], NULL, 0);
	G_CopyControls(gamecontrolbis, gamecontrolbisdefault[gcs_fps], NULL, 0);

	// temporarily reset execversion to default
	CV_ToggleExecVersion(true);
	COM_BufInsertText(va("%s \"%s\"\n", cv_execversion.name, cv_execversion.defaultvalue));
	CV_InitFilterVar();

	// exec the config
	COM_BufInsertText(va("exec \"%s\"\n", configfile));

	// don't filter anymore vars and don't let this convsvar be changed
	COM_BufInsertText(va("%s \"%d\"\n", cv_execversion.name, EXECVERSION));
	CV_ToggleExecVersion(false);
}

/** Saves the current configuration and loads another.
  *
  * \sa Command_LoadConfig_f, Command_SaveConfig_f
  */
void Command_ChangeConfig_f(void)
{
	if (COM_Argc() != 2)
	{
		CONS_Printf(M_GetText("changeconfig <filename[.cfg]> : save current config and load another\n"));
		return;
	}

	COM_BufAddText(va("saveconfig \"%s\"\n", configfile));
	COM_BufAddText(va("loadconfig \"%s\"\n", COM_Argv(1)));
}

/** Loads the default config file.
  *
  * \sa Command_LoadConfig_f
  */
void M_FirstLoadConfig(void)
{
	// configfile is initialised by d_main when searching for the wad?

	// check for a custom config file
	if (M_CheckParm("-config") && M_IsNextParm())
	{
		strcpy(configfile, M_GetNextParm());
		CONS_Printf(M_GetText("SRB2 Config file: %s\n"), configfile);
	}

	// ditto for Banpyura
	if (M_CheckParm("-bnpconfig") && M_IsNextParm())
	{
		strcpy(bnpconfigfile, M_GetNextParm());
		CONS_Printf(M_GetText("SRB2-Banpyura Config file: %s\n"), bnpconfigfile); // archiNiko: maybe rephrase this?
	}

	// load default control
	G_DefineDefaultControls();
	G_CopyControls(gamecontrol, gamecontroldefault[gcs_fps], NULL, 0);
	G_CopyControls(gamecontrolbis, gamecontrolbisdefault[gcs_fps], NULL, 0);

	// register execversion here before we load any configs
	CV_RegisterVar(&cv_execversion);

	// temporarily reset execversion to default
	// we shouldn't need to do this, but JUST in case...
	CV_ToggleExecVersion(true);
	COM_BufInsertText(va("%s \"%s\"\n", cv_execversion.name, cv_execversion.defaultvalue));
	CV_InitFilterVar();

	// load config, make sure those commands doesnt require the screen...
	COM_BufInsertText(va("exec \"%s\"\n", configfile));
	// no COM_BufExecute() needed; that does it right away

	// don't filter anymore vars and don't let this convsvar be changed
	COM_BufInsertText(va("%s \"%d\"\n", cv_execversion.name, EXECVERSION));
	CV_ToggleExecVersion(false);

	// load config again except for SRB2-Banpyura client cvars
	COM_BufInsertText(va("exec \"%s\"\n", bnpconfigfile));

	// make sure I_Quit() will write back the correct config
	// (do not write back the config if it crash before)
	gameconfig_loaded = true;

	// reset to default player stuff
	if (!dedicated)
	{
		COM_BufAddText(va("%s \"%s\"\n", cv_skin.name, cv_defaultskin.string));
		COM_BufAddText(va("%s \"%s\"\n", cv_playercolor.name, cv_defaultplayercolor.string));
		COM_BufAddText(va("%s \"%s\"\n", cv_skin2.name, cv_defaultskin2.string));
		COM_BufAddText(va("%s \"%s\"\n", cv_playercolor2.name, cv_defaultplayercolor2.string));
	}
}

/** Saves the game configuration.
  * [SRB2-Banpyura] OR Banpyura config
  *
  * \sa Command_SaveConfig_f
  */
void M_SaveConfig(const char *filename, boolean forbanpyura)
{
#define THISCONFIG (forbanpyura ? bnpconfigfile : configfile)
	FILE *f;
	char *filepath;

	// make sure not to write back the config until it's been correctly loaded
	if (!gameconfig_loaded)
		return;

	// can change the file name
	if (filename)
	{
		if (!strstr(filename, ".cfg"))
		{
			CONS_Alert(CONS_NOTICE, M_GetText("Config filename must be .cfg\n"));
			return;
		}

		// append srb2home to beginning of filename
		// but check if srb2home or srb2path aren't already there, first
		if (strstr(filename, srb2home) || strstr(filename, srb2path))
			filepath = Z_StrDup(filename);
		else
			filepath = va(pandf, srb2home, filename);

		f = fopen(filepath, "w");
		// change it only if valid
		if (f)
			strcpy(THISCONFIG, filepath);
		else
		{
			CONS_Alert(CONS_ERROR, M_GetText("Couldn't save game config file %s\n"), filepath);
			return;
		}
	}
	else
	{
		if (!strstr(THISCONFIG, ".cfg"))
		{
			CONS_Alert(CONS_NOTICE, M_GetText("Config filename must be .cfg\n"));
			return;
		}

		f = fopen(THISCONFIG, "w");
		if (!f)
		{
			CONS_Alert(CONS_ERROR, M_GetText("Couldn't save game config file %s\n"), THISCONFIG);
			return;
		}
	}

	// header message
	fprintf(f, "// SRB2%sconfiguration file.\n", (forbanpyura ? "-Banpyura " : " "));

	if (!forbanpyura)
	{
		// print execversion FIRST, because subsequent consvars need to be filtered
		// always print current EXECVERSION
		fprintf(f, "%s \"%d\"\n", cv_execversion.name, EXECVERSION);
	}

	// FIXME: save key aliases if ever implemented..

	if ((tutorialmode && tutorialgcs) && !forbanpyura)
	{
		CV_SetValue(&cv_usemouse, tutorialusemouse);
		CV_SetValue(&cv_alwaysfreelook, tutorialfreelook);
		CV_SetValue(&cv_mousemove, tutorialmousemove);
		CV_SetValue(&cv_analog[0], tutorialanalog);
		CV_SaveVariables(f, false);
		CV_Set(&cv_usemouse, cv_usemouse.defaultvalue);
		CV_Set(&cv_alwaysfreelook, cv_alwaysfreelook.defaultvalue);
		CV_Set(&cv_mousemove, cv_mousemove.defaultvalue);
		CV_Set(&cv_analog[0], cv_analog[0].defaultvalue);
	}
	else
		CV_SaveVariables(f, forbanpyura);

	if (!dedicated && !forbanpyura)
	{
		if (tutorialmode && tutorialgcs)
			G_SaveKeySetting(f, gamecontroldefault[gcs_custom], gamecontrolbis); // using gcs_custom as temp storage
		else
			G_SaveKeySetting(f, gamecontrol, gamecontrolbis);
	}

	fclose(f);
#undef THISCONFIG
}
