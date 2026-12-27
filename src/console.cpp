// SONIC ROBO BLAST 2
//-----------------------------------------------------------------------------
// Copyright (C) 1998-2000 by DooM Legacy Team.
// Copyright (C) 1999-2024 by Sonic Team Junior.
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------
/// \file  console.c
/// \brief Console drawing and input

#ifdef __GNUC__
#include <unistd.h>
#endif

#include <vector>
#include <string>
#include <algorithm>

extern "C"
{
#include "doomdef.h"
#include "console.h"
#include "g_game.h"
#include "g_input.h"
#include "hu_stuff.h"
#include "keys.h"
#include "r_main.h"
#include "r_defs.h"
#include "sounds.h"
#include "st_stuff.h"
#include "s_sound.h"
#include "v_video.h"
#include "i_video.h"
#include "z_zone.h"
#include "i_system.h"
#include "i_threads.h"
#include "d_main.h"
#include "m_menu.h"
#include "filesrch.h"
#include "m_misc.h"
#include "m_easing.h"

#ifdef _WINDOWS
#include "win32/win_main.h"
#endif

#ifdef HWRENDER
#include "hardware/hw_main.h"
#endif
}

I_mutex con_mutex;

#  define Lock_state()    I_lock_mutex(&con_mutex)
#  define Unlock_state() I_unlock_mutex(con_mutex)

static boolean con_started = false; // console has been initialised
	   boolean con_startup = false; // true at game startup
	   boolean con_refresh = false; // screen needs refreshing

static boolean consoletoggle; // true when console key pushed, ticker will handle
boolean console_on;  // console prompt is ready

// console text output

// hold 32 last lines of input for history
#define CON_MAXPROMPTCHARS 256
#define CON_PROMPTCHAR "\x86" "$" "\x80"
#define CON_PROMPTCHAR_LENGTH 3

// notice: input does NOT include the "$" at the start of the line. - 11/3/16

// protos.
// static void CON_DrawBackpic(void);

//======================================================================
//                   CONSOLE VARS AND COMMANDS
//======================================================================

static std::vector<std::string> console_log = {}; // shows on the console
static std::vector<std::pair<std::string, fixed_t>> hud_log = {}; // shows on the hud (top-left)

// input
static std::string console_input = ""; // current input
static std::pair<INT32, INT32> console_input_cursor = { 0, 0 };

static std::vector<std::string> console_input_history = {}; // previously executed commands
static INT32 console_input_history_line = -1; // scrolled line number
constexpr INT32 MAX_CONSOLEINPUT_HISTORY = 128; // arbitrary history limit

static INT32 console_input_completion_num = -1; // selected completion (completions bar)
static std::string console_input_completion_base = console_input; // unmodified string for completions
static std::vector<std::pair<std::string, INT32>> console_input_completions = {}; // displayed suggestions, refreshed on character typed

static INT32 console_scroll = 0; // total console scrolling
static INT32 console_scroll_velocity = 0; // scroll velocity


// how many seconds the hud messages lasts on the screen
// CV_Unsigned can overflow when multiplied by TICRATE later, so let's use a 3-year limit instead
static CV_PossibleValue_t hudtime_cons_t[] = {{0, "MIN"}, {99999999, "MAX"}, {0, NULL}};
static consvar_t cons_hudtime = CVAR_INIT ("con_hudtime", "5", CV_SAVE, hudtime_cons_t, NULL);

// number of lines displayed on the HUD
static CV_PossibleValue_t hudlines_cons_t[] = {{0, "MIN"}, {100, "MAX"}, {0, NULL}};
static consvar_t cons_hudlines = CVAR_INIT ("con_hudlines", "5", CV_SAVE, hudlines_cons_t, NULL);

// console animation speed
static CV_PossibleValue_t speed_cons_t[] = {{1, "MIN"}, {100, "MAX"}, {0, NULL}};
static consvar_t cons_speed = CVAR_INIT ("con_speed", "8", CV_SAVE, speed_cons_t, NULL);

// percentage of screen height to use for console
static consvar_t cons_height = CVAR_INIT ("con_height",
#ifdef TOUCHINPUTS
	"40"
#else
	"50"
#endif
	, CV_SAVE, CV_Unsigned, NULL);

static CV_PossibleValue_t backpic_cons_t[] = {{0, "translucent"}, {1, "picture"}, {0, NULL}};
// whether to use console background picture, or translucent mode
static consvar_t cons_backpic = CVAR_INIT ("con_backpic", "translucent", CV_SAVE, backpic_cons_t, NULL);

static CV_PossibleValue_t backcolor_cons_t[] = {{0, "White"}, 		{1, "Black"},		{2, "Sepia"},
												{3, "Brown"},		{4, "Pink"},		{5, "Raspberry"},
												{6, "Red"},			{7, "Creamsicle"},	{8, "Orange"},
												{9, "Gold"},		{10,"Yellow"},		{11,"Emerald"},
												{12,"Green"},		{13,"Cyan"},		{14,"Steel"},
												{15,"Periwinkle"},	{16,"Blue"},		{17,"Purple"},
												{18,"Lavender"},	{19,"Gray"},
												{0, NULL}};


consvar_t cons_backcolor = CVAR_INIT ("con_backcolor", "Green", CV_SAVE, backcolor_cons_t, NULL);


// spacing of the console between edges
static consvar_t cons_spacing = CVAR_INIT("con_spacing", "On", CV_SAVE | CV_CLIENT, CV_OnOff, NULL);

// font style (thin or normal)
static CV_PossibleValue_t fontstyle_cons_t[] = { {0, "Thin"}, {1, "Normal"}, {0, NULL} };
static consvar_t cons_fontstyle = CVAR_INIT("con_fontstyle", "Thin", CV_SAVE | CV_CLIENT, fontstyle_cons_t, NULL);

// easing style
static CV_PossibleValue_t animationstyle_cons_t[] = {
	{0, "Linear"},
	{1, "Cubic Out"},
	//{2, "Cubic Out (reversed)"},
	{2, "Cubic In-Out"},
	{3, "Quart Out"},
	{4, "Quint Out"},
	{5, "Back Out"},
	{0, NULL}
};
static consvar_t cons_animationstyle = CVAR_INIT("con_animationstyle", "Cubic Out", CV_SAVE | CV_CLIENT, animationstyle_cons_t, NULL);


static void CON_Print(char *msg);

#ifdef VIRTUAL_KEYBOARD
static void CON_ScreenKeyboardInput(char *text, size_t length);
#endif

// Clear console text buffer
//
static void CONS_Clear_f(void)
{
	Lock_state();

	console_log.clear();

	Unlock_state();
}

// Clear time of console heads up messages
//
void CON_ClearHUD(void)
{
	Lock_state();

	hud_log.clear();

	Unlock_state();
}

// Force console to move out immediately
void CON_ToggleOff(void)
{
	if (!console_on)
		return;

	Lock_state();

	console_on = false;
	I_SetTextInputMode(false);

	CON_ClearHUD();

	I_UpdateMouseGrab();

#ifdef VIRTUAL_KEYBOARD
	if (I_KeyboardOnScreen())
		I_CloseScreenKeyboard();
#endif

	Unlock_state();
}

boolean CON_Ready(void)
{
	boolean ready;
	Lock_state();
	{
		ready = console_on;
	}
	Unlock_state();
	return ready;
}

boolean CON_Allowed(void)
{
	return (!modeattacking && !metalrecording && !marathonmode && !chat_on);
}

void CON_Toggle(void)
{
	consoletoggle = true;
	console_on = !console_on;
	I_SetTextInputMode(console_on); // inverse, since this is changed next tic.

#ifdef VIRTUAL_KEYBOARD
	if (!console_on)
	{
		if (I_KeyboardOnScreen())
			I_CloseScreenKeyboard();
	}
	else if (!I_KeyboardOnScreen())
	{
		// Show the virtual keyboard
		I_ShowVirtualKeyboard(NULL, 0);
		I_SetVirtualKeyboardCallback(CON_ScreenKeyboardInput);
	}
#endif

	CON_ClearHUD();
}

static char *bindtable[NUMINPUTS];

static void CONS_Bind_f(void)
{
	size_t na;
	char *newcmd = NULL;
	//size_t newlen = 0;
	unsigned int i;
	INT32 key;

	na = COM_Argc();

	if (na < 2)
	{
		CONS_Printf(M_GetText("bind <keyname> [<command>] [<arg1>] [...]: create shortcut keys to command(s)\n"));
		CONS_Printf("\x82%s", M_GetText("Bind table :\n"));
		na = 0;
		for (key = 0; key < NUMINPUTS; key++)
			if (bindtable[key])
			{
				CONS_Printf("%s : \"%s\"\n", G_KeyNumToName(key), bindtable[key]);
				na = 1;
			}
		if (!na)
			CONS_Printf(M_GetText("(empty)\n"));
		return;
	}

	key = G_KeyNameToNum(COM_Argv(1));
	if (key <= 0 || key >= NUMINPUTS)
	{
		CONS_Alert(CONS_NOTICE, M_GetText("Invalid key name\n"));
		return;
	}

	Z_Free(bindtable[key]);
	bindtable[key] = NULL;

	if (na < 3)
		return;

	for (i = 2; i < na; ++i)
	{
		const char *arg = COM_Argv(i);

		// on the second iteration, and after
		if (i > 2)
		{
			size_t newlen = strlen(bindtable[key]) + strlen(arg) + 1; // new length, allow space for ' ' and '\0'
			size_t curpos = newcmd - bindtable[key]; // offset from newcmd to original pointer

			newcmd = bindtable[key] = (char *)Z_Realloc(bindtable[key], newlen, PU_STATIC, NULL);
			newcmd += curpos; // reapply offset

			newcmd[0] = ' '; // replace previous '\0' w/ ' '
			++newcmd; // make sure later strcpy doesnt overwrite ' '
		}
		// first iteration
		else
			// allocate space for argument and a ' ' or '\0'
			newcmd = bindtable[key] = (char *)Z_Calloc(strlen(arg) + 1, PU_STATIC, NULL);

		// the copy
		strcpy(newcmd, arg);

		// move window past copied argument for next iteration
		newcmd += strlen(arg);
	}
}

//======================================================================
//                          CONSOLE SETUP
//======================================================================

// Font colormap colors
// TODO: This could probably be improved somehow...
// These colormaps are 99% identical, with just a few changed bytes
// This could EASILY be handled by modifying a centralised colormap
// for software depending on the prior state - but yknow, OpenGL...
UINT8 *yellowmap, *magentamap, *lgreenmap, *bluemap, *graymap, *redmap, *orangemap, *skymap, *purplemap, *aquamap, *peridotmap, *azuremap, *brownmap, *rosymap, *invertmap;

// Console BG color
UINT8 *promptbgmap = NULL;
static UINT8 promptbgcolor = UINT8_MAX;

static UINT8 GetConsoleBackgroundColor(INT32 color)
{
	UINT8 palindex;

	switch (color)
	{
	case 0:		palindex = 15; 	break; 	// White
	case 1:		palindex = 31;	break; 	// Black
	case 2:		palindex = 251;	break;	// Sepia
	case 3:		palindex = 239;	break; 	// Brown
	case 4:		palindex = 215; break; 	// Pink
	case 5:		palindex = 37;	break; 	// Raspberry
	case 6:		palindex = 47;	break; 	// Red
	case 7:		palindex = 53;	break;	// Creamsicle
	case 8:		palindex = 63;	break; 	// Orange
	case 9:		palindex = 56;	break; 	// Gold
	case 10:	palindex = 79;	break; 	// Yellow
	case 11:	palindex = 119; break; 	// Emerald
	case 12:	palindex = 111;	break; 	// Green
	case 13:	palindex = 136;	break; 	// Cyan
	case 14:	palindex = 175; break; 	// Steel
	case 15:	palindex = 166;	break; 	// Periwinkle
	case 16:	palindex = 159;	break; 	// Blue
	case 17:	palindex = 187; break; 	// Purple
	case 18:	palindex = 199; break; 	// Lavender
	case 19:	palindex = 15;	break; 	// Gray
		// Default green
	default:	palindex = 111; break;
	}

	return palindex;
}

void CON_SetupBackColormapEx(INT32 color)
{
	UINT16 i, palsum;
	UINT8 j, palindex;
	UINT8 *pal = (UINT8 *)W_CacheLumpName(GetPalette(), PU_CACHE);
	INT32 shift = 6; // 12 colors -- shift of 7 means 6 colors

	if (color == INT32_MAX)
		color = cons_backcolor.value;

	shift = 6;

	palindex = GetConsoleBackgroundColor(color);

	if (!promptbgmap)
		promptbgmap = (UINT8 *)Z_Malloc(256, PU_STATIC, NULL);

	if (color == promptbgcolor)
		return;
	else
		promptbgcolor = color;

	// setup background colormap
	for (i = 0, j = 0; i < 768; i += 3, j++)
	{
		palsum = (pal[i] + pal[i+1] + pal[i+2]) >> shift;

		promptbgmap[j] = (UINT8)(palindex - palsum);
	}
}

void CON_SetupBackColormap(void)
{
	CON_SetupBackColormapEx(1); // default to gray
}

static void CON_SetupColormaps(void)
{
	INT32 i;
	UINT8 *memorysrc = (UINT8 *)Z_Malloc((256*15), PU_STATIC, NULL);

	magentamap = memorysrc;
	yellowmap  = (magentamap+256);
	lgreenmap  = (yellowmap+256);
	bluemap    = (lgreenmap+256);
	redmap     = (bluemap+256);
	graymap    = (redmap+256);
	orangemap  = (graymap+256);
	skymap     = (orangemap+256);
	purplemap  = (skymap+256);
	aquamap    = (purplemap+256);
	peridotmap = (aquamap+256);
	azuremap   = (peridotmap+256);
	brownmap   = (azuremap+256);
	rosymap    = (brownmap+256);
	invertmap  = (rosymap+256);

	// setup the other colormaps, for console text

	// these don't need to be aligned, unless you convert the
	// V_DrawMappedPatch() into optimised asm.

	for (i = 0; i < (256*15); i++, ++memorysrc)
		*memorysrc = (UINT8)(i & 0xFF); // remap each color to itself...

#define colset(map, a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p) \
	map[0x0] = (UINT8)a;\
	map[0x1] = (UINT8)b;\
	map[0x2] = (UINT8)c;\
	map[0x3] = (UINT8)d;\
	map[0x4] = (UINT8)e;\
	map[0x5] = (UINT8)f;\
	map[0x6] = (UINT8)g;\
	map[0x7] = (UINT8)h;\
	map[0x8] = (UINT8)i;\
	map[0x9] = (UINT8)j;\
	map[0xA] = (UINT8)k;\
	map[0xB] = (UINT8)l;\
	map[0xC] = (UINT8)m;\
	map[0xD] = (UINT8)n;\
	map[0xE] = (UINT8)o;\
	map[0xF] = (UINT8)p;

	// Tried to keep the colors vanilla while adding some shades in between them ~SonicX8000

	//                      0x1       0x3                           0x9                           0xF
	colset(magentamap, 177, 177, 178, 178, 178, 180, 180, 180, 182, 182, 182, 182, 184, 184, 184, 185);
	colset(yellowmap,   82,  82,  73,  73,  73,  74,  74,  74,  66,  66,  66,  66,  67,  67,  67,  68);
	colset(lgreenmap,   96,  96,  98,  98,  98, 100, 100, 100, 103, 103, 103, 103, 105, 105, 105, 107);
	colset(bluemap,    146, 146, 147, 147, 147, 148, 148, 148, 149, 149, 149, 149, 150, 150, 150, 151);
	colset(redmap,      32,  32,  33,  33,  33,  34,  34,  34,  35,  35,  35,  35,  37,  37,  37,  39);
	colset(graymap,      8,   9,  10,  11,  12,  13,  14,  15,  16,  17,  18,  19,  20,  21,  22,  23);
	colset(orangemap,   50,  50,  52,  52,  52,  54,  54,  54,  56,  56,  56,  56,  59,  59,  59,  60);
	colset(skymap,     129, 129, 130, 130, 130, 131, 131, 131, 133, 133, 133, 133, 135, 135, 135, 136);
	colset(purplemap,  160, 160, 161, 161, 161, 162, 162, 162, 163, 163, 163, 163, 164, 164, 164, 165);
	colset(aquamap,    120, 120, 121, 121, 121, 122, 122, 122, 123, 123, 123, 123, 124, 124, 124, 125);
	colset(peridotmap,  73,  73, 188, 188, 188, 189, 189, 189, 190, 190, 190, 190, 191, 191, 191,  94);
	colset(azuremap,   144, 144, 145, 145, 145, 146, 146, 146, 170, 170, 170, 170, 171, 171, 171, 172);
	colset(brownmap,   219, 219, 221, 221, 221, 222, 222, 222, 224, 224, 224, 224, 227, 227, 227, 229);
	colset(rosymap,    200, 200, 201, 201, 201, 202, 202, 202, 203, 203, 203, 203, 204, 204, 204, 205);

#undef colset

	// Yeah just straight up invert it like a normal person
	for (i = 0x00; i <= 0x1F; i++)
		invertmap[0x1F - i] = i;

	// Init back colormap
	CON_SetupBackColormap();
}

// Setup the console text buffer
//
void CON_Init(void)
{
	INT32 i;

	for (i = 0; i < NUMINPUTS; i++)
		bindtable[i] = NULL;

	CON_SetupColormaps();

	// register our commands
	//
	COM_AddCommand("cls", CONS_Clear_f, (com_flags_t)0);

	if (!dedicated)
	{
		Lock_state();

		con_started = true;
		con_startup = true;
		con_refresh = true; // needs explicit screen refresh until we are in the main game loop
		consoletoggle = false;

		Unlock_state();

		CV_RegisterVar(&cons_hudtime);
		CV_RegisterVar(&cons_hudlines);
		CV_RegisterVar(&cons_speed);
		CV_RegisterVar(&cons_height);
		CV_RegisterVar(&cons_backpic);
		CV_RegisterVar(&cons_backcolor);

		CV_RegisterVar(&cons_spacing);
		CV_RegisterVar(&cons_fontstyle);
		CV_RegisterVar(&cons_animationstyle);

		COM_AddCommand("bind", CONS_Bind_f, (com_flags_t)0);
	}
	else
	{
		Lock_state();

		con_started = true;
		con_startup = false;
		con_refresh = false; // disable explicit screen refresh
		console_on = true;

		Unlock_state();
	}
}

void CON_StartRefresh(void)
{
	if (con_startup)
		con_refresh = true;
}

void CON_StopRefresh(void)
{
	if (con_startup)
		con_refresh = false;
}

//
// ----
//

static boolean Selection_Delete(void)
{
	if (console_input_cursor.first != console_input_cursor.second)
	{
		INT32 start = min(console_input_cursor.first, console_input_cursor.second);
		INT32 end = max(console_input_cursor.first, console_input_cursor.second);

		console_input.erase(start, end - start);

		console_input_cursor.first = console_input_cursor.second = start;

		return true;
	}
	
	return false;
}

// Handles console key input
//
boolean CON_Responder(event_t *ev)
{
	INT32 key;

	if (chat_on)
		return false;

	// let go keyup events, don't eat them
	if (ev->type != ev_keydown && ev->type != ev_text && ev->type != ev_console)
	{
		return false;
	}

	key = ev->key;

	std::string old_console_input = console_input;

	// check for console toggle key
	if (ev->type == ev_keydown)
	{
		if (modeattacking || metalrecording || marathonmode)
			return false;

		if ((key == gamecontrol[GC_CONSOLE][0] || key == gamecontrol[GC_CONSOLE][1]) && !shiftdown)
		{
			CON_Toggle();

			return true;
		}

		// check other keys only if console prompt is active
		if (!console_on && key < NUMINPUTS) // metzgermeister: boundary check!!
		{
			if (!menuactive && bindtable[key])
			{
				COM_BufAddText(bindtable[key]);
				COM_BufAddText("\n");
				return true;
			}
			return false;
		}

		// escape key toggle off console
		if (key == KEY_ESCAPE && console_on)
		{
			CON_ToggleOff();

			return true;
		}
	}

	if ((ev->type == ev_text || ev->type == ev_console) && key >= FONTSTART)
	{
		if (!consoletoggle && console_on)
		{
			Selection_Delete();

			console_input.insert(console_input_cursor.first, (char *)(&key));

			console_input_cursor.first++;
			console_input_cursor.second = console_input_cursor.first;
		}
	}
	// Always eat ctrl/shift/alt if console open, so the menu doesn't get ideas
	else if (console_on)
	{
		switch (key)
		{
		case KEY_BACKSPACE:
		case KEY_DEL:
			// backspace/del
			if (console_input_cursor.first > 0)
			{
				if (Selection_Delete())
					break;

				if (key == KEY_DEL)
				{
					console_input.erase(console_input_cursor.first, 1);
				}
				else
				{
					console_input.erase(console_input_cursor.first - 1, 1);
					console_input_cursor.first--;
				}

				console_input_cursor.second = console_input_cursor.first;

				break;
			}

			break;
		case KEY_ENTER:
			// command enter
			if (console_input.empty())
				break;

			CONS_Printf("%s%s\n", CON_PROMPTCHAR, console_input.c_str());

			// push the command
			COM_BufAddText((console_input + '\n').c_str());

			// add to history
			console_input_history.emplace(console_input_history.begin(), console_input.c_str());
			console_input_history_line = -1;

			if (console_input_history.size() > MAX_CONSOLEINPUT_HISTORY)
			{
				console_input_history.pop_back();
			}

			console_input.clear();

			console_input_cursor.first = 0;
			console_input_cursor.second = console_input_cursor.first;

			break;
		case 'a': case 'A':
			// select all
			if (ctrldown)
			{
				console_input_cursor.second = 0;
				console_input_cursor.first = console_input.length();
			}

			break;
		case 'c': case 'C':
		case 'x': case 'X':
			// copy/cut
			if (ctrldown)
			{
				INT32 start = min(console_input_cursor.first, console_input_cursor.second);
				INT32 end = max(console_input_cursor.first, console_input_cursor.second);

				std::string cut = console_input.substr(start, end - start);

				I_ClipboardCopy(cut.c_str(), cut.length());

				if (key == 'x' || key == 'X')
				{
					Selection_Delete();
				}
			}

			break;
		case 'v': case 'V':
			// paste
			if (ctrldown)
			{
				const char *pasted = I_ClipboardPaste();

				if (pasted)
				{
					Selection_Delete();

					console_input.insert(console_input_cursor.first, pasted);

					console_input_cursor.first += strlen(pasted);
					console_input_cursor.second = console_input_cursor.first;
				}
			}

			break;
		case KEY_HOME: case KEY_END:
		{
			INT32 destination = key == KEY_HOME ? 0 : console_input.length();

			// snap to the start/end of the input
			console_input_cursor.first = destination;

			if (!shiftdown)
			{
				console_input_cursor.second = console_input_cursor.first;
			}

			break;
		}
		case KEY_LEFTARROW: case KEY_RIGHTARROW:
		{
			INT32 amount = key == KEY_LEFTARROW ? -1 : 1;
			
			// snap word
			if (ctrldown)
			{
				if (amount == 1) amount = M_JumpWord(console_input.c_str() + console_input_cursor.first);
				else if (amount == -1) amount = M_JumpWordReverse(console_input.c_str(), console_input_cursor.first) - console_input_cursor.first;
			}

			// snap to the start/end of the selection
			if (!shiftdown && console_input_cursor.first != console_input_cursor.second)
			{
				console_input_cursor.first = key == KEY_LEFTARROW ? min(console_input_cursor.first, console_input_cursor.second)
					: max(console_input_cursor.first, console_input_cursor.second);
			}
			else
			{
				console_input_cursor.first += amount;
				console_input_cursor.first = std::clamp(console_input_cursor.first, 0, (int)console_input.length());
			}

			if (!shiftdown)
			{
				console_input_cursor.second = console_input_cursor.first;
			}

			break;
		}
		case KEY_DOWNARROW: case KEY_UPARROW:
		{
			INT32 amount = key == KEY_DOWNARROW ? -1 : 1;

			console_input_history_line += amount;

			// snap to the start/end of the selection
			if (console_input_history_line >= -1 && console_input_history_line <= (int)console_input_history.size() - 1)
			{
				if (console_input_history_line == -1)
					console_input.clear();
				else
					console_input = console_input_history[console_input_history_line];

				console_input_cursor.first = console_input_cursor.second = console_input.length();
			}
			else
			{
				console_input_history_line = std::clamp(console_input_history_line, -1, (int)console_input_history.size() - 1);
			}

			break;
		}
		case KEY_TAB:
		{
			if (ctrldown)
			{
				COM_BufInsertText(("find " + console_input).c_str());

				break;
			}

			if (console_input_completions.empty())
			{
				break;
			}

			INT32 amount = shiftdown ? -1 : 1;

			console_input_completion_num += amount;

			if (console_input_completion_num < 0)
				console_input_completion_num = (int)console_input_completions.size() - 1;
			else if (console_input_completion_num >= (int)console_input_completions.size())
				console_input_completion_num = 0;

			console_input = console_input_completions[console_input_completion_num].first + " ";

			old_console_input = console_input;

			console_input_cursor.first = console_input_cursor.second = console_input.length();

			break;
		}
		case KEY_MOUSEWHEELUP: case KEY_PGUP:
			console_scroll_velocity = FRACUNIT * 5;
			break;
		case KEY_MOUSEWHEELDOWN: case KEY_PGDN:
			console_scroll_velocity = -FRACUNIT * 5;
			break;
		}
	}

	consoletoggle = false;

	if (old_console_input != console_input)
	{
		// recalculate completions
		console_input_completions.clear();
		console_input_completion_num = -1;

		console_input_completion_base = console_input;

		int completion_type = 0;

		for (int i = 0; true; i++)
		{
			const char *completion = NULL;

			switch (completion_type)
			{
			case 0: completion = COM_CompleteCommand(console_input.c_str(), i); break;
			case 1: completion = CV_CompleteVar(console_input.c_str(), i); break;
			case 2: completion = COM_CompleteAlias(console_input.c_str(), i); break;

			default: completion_type = -1; break;
			}

			if (completion_type == -1)
				break;
			else if (completion)
				console_input_completions.push_back({ completion, -1 });
			else
			{
				completion_type++;
				i = -1;
			}
		}
	}

	return true;
}

#ifdef VIRTUAL_KEYBOARD
static void CON_ScreenKeyboardInput(char *text, size_t length)
{
	if (!consoletoggle && console_on)
	{
		Selection_Delete();

		console_input.insert(console_input_cursor.first, text);

		console_input_cursor.first += length;
		console_input_cursor.second = console_input_cursor.first;
	}
}
#endif

// Outputs text into the console log
static void CON_Print(char *msg)
{
	fixed_t default_time = FRACUNIT * cons_hudtime.value;

	if (msg == NULL)
		return;

	if (*msg == '\3') // chat text, makes ding sound
		S_StartSound(NULL, sfx_radio);
	else if (*msg == '\4') // chat action, dings and is in yellow
	{
		*msg = '\x82'; // yellow
		S_StartSound(NULL, sfx_radio);
	}
	
	// add new items if there's nothing, otherwise we index an empty list
	if (console_log.empty())
		console_log.push_back("");

	if (hud_log.empty())
		hud_log.push_back(std::pair("", default_time));

	for (size_t i = 0; i < strlen(msg); i++)
	{
		char character = msg[i];
		
		// add a new line to the console log
		if (character == '\n')
		{
			// just in case it's not fully registered
			hud_log.back().second = default_time;

			if ((INT32)hud_log.size() > cons_hudlines.value + 1)
			{
				hud_log.erase(hud_log.begin());
			}

			console_log.emplace(console_log.begin(), "");
			hud_log.push_back(std::pair("", default_time));
		}
		else
		{
			console_log.front() += character;
			hud_log.back().first += character;
		}
	}
}

void CON_LogMessage(const char *msg)
{
	char txt[8192], *t;
	const char *p = msg, *e = txt+sizeof (txt)-2;

	for (t = txt; *p != '\0'; p++)
	{
		if (*p == '\n' || *p >= ' ') // don't log or console print CON_Print's control characters
			*t++ = *p;

		if (t >= e)
		{
			*t = '\0'; //end of string
			I_OutputMsg("%s", txt); //print string
			t = txt; //reset t pointer
			memset(txt,'\0', sizeof (txt)); //reset txt
		}
	}
	*t = '\0'; //end of string
	I_OutputMsg("%s", txt);
}

// Console print! Wahooo! Lots o fun!
//

void CONS_Printf(const char *fmt, ...)
{
	va_list argptr;
	static char *txt = NULL;
	boolean refresh;

	if (txt == NULL)
		txt = (char *)malloc(8192);

	va_start(argptr, fmt);
	//vsprintf(txt, fmt, argptr);
	M_vsnprintf(txt, 8192, fmt, argptr);
	va_end(argptr);

	// echo console prints to log file
	DEBFILE(txt);

	// write message in con text buffer
	if (con_started)
		CON_Print(txt);

	CON_LogMessage(txt);

	Lock_state();

	// make sure new text is visible
	//con_scrollup = 0;
	refresh = con_refresh;

	Unlock_state();

	// if not in display loop, force screen update
	if (refresh && !I_AppOnBackground())
	{
		CON_Drawer(); // here we display the console text
		I_FinishUpdate(); // page flip or blit buffer
	}
}

void CONS_Alert(alerttype_t level, const char *fmt, ...)
{
	va_list argptr;
	static char *txt = NULL;

	if (txt == NULL)
		txt = (char *)malloc(8192);

	va_start(argptr, fmt);
	//vsprintf(txt, fmt, argptr);
	M_vsnprintf(txt, 8192, fmt, argptr);
	va_end(argptr);

	// romoney5: only display the color in the in-game console,
	// the log still gets text for easier searching
	switch (level)
	{
		case CONS_NOTICE:
			// no notice for notices, hehe
			CON_LogMessage(M_GetText("NOTICE: "));
			CONS_Printf("\x83");
			break;
		case CONS_WARNING:
			refreshdirmenu |= REFRESHDIR_WARNING;
			CON_LogMessage(M_GetText("WARNING: "));
			CONS_Printf("\x82");
			break;
		case CONS_ERROR:
			refreshdirmenu |= REFRESHDIR_ERROR;
			CON_LogMessage(M_GetText("ERROR: "));
			CONS_Printf("\x85");
			break;
	}

	// I am lazy and I feel like just letting CONS_Printf take care of things.
	// Is that okay?
	CONS_Printf("%s\x80", txt);
}

void CONS_Debug(INT32 debugflags, const char *fmt, ...)
{
	va_list argptr;
	static char *txt = NULL;

	if ((cv_debug & debugflags) != debugflags)
		return;

	if (txt == NULL)
		txt = (char *)malloc(8192);

	va_start(argptr, fmt);
	//vsprintf(txt, fmt, argptr);
	M_vsnprintf(txt, 8192, fmt, argptr);
	va_end(argptr);

	// Again I am lazy, oh well
	CONS_Printf("%s", txt);
}

//======================================================================
//                          CONSOLE DRAW
//======================================================================

// Lactozilla: Draws the console's background picture.
// romoney5: unused until i re-add picture support
/*
static void CON_DrawBackpic(void)
{
	patch_t *con_backpic;
	lumpnum_t piclump;
	int x, w, h;

	// Get the lumpnum for CONSBACK, STARTUP (Only during game startup) or fallback into MISSING.
	if (con_startup)
		piclump = W_CheckNumForPatchName("STARTUP");
	else
		piclump = W_CheckNumForPatchName("CONSBACK");

	if (piclump == LUMPERROR)
		piclump = W_GetNumForPatchName("MISSING");

	// Cache the patch.
	con_backpic = (patch_t *)W_CachePatchNum(piclump, PU_PATCH);

	// Center the backpic, and draw a vertically cropped patch.
	w = con_backpic->width * vid.dup;
	x = (vid.width / 2) - (w / 2);
	h = vid.height/vid.dup;

	// Draw the patch.
	V_DrawCroppedPatch(x << FRACBITS, 0, FRACUNIT, FRACUNIT, V_NOSCALESTART, con_backpic, NULL,
			0, (BASEVIDHEIGHT - h) << FRACBITS, BASEVIDWIDTH << FRACBITS, h << FRACBITS);

	// Unlock the cached patch.
	W_UnlockCachedPatch(con_backpic);
}
*/

static fixed_t console_animation = 0;

static fontdef_t GetCurrentFont(void)
{
	switch (cons_fontstyle.value)
	{
	case 0: return tny_font;
	case 1: return hu_font;

	default: return hu_font;
	}
}

// return a pointer to the selected easing function to be used later
static fixed_t (*GetCurrentEasingFunction(void))(fixed_t, fixed_t, fixed_t)
{
	switch (cons_animationstyle.value)
	{
	case 0: return Easing_Linear;
	case 1: return Easing_OutCubic;
	case 2: return Easing_InOutCubic;
	case 3: return Easing_OutQuart;
	case 4: return Easing_OutQuint;
	case 5: return Easing_OutBack;

	//case 4: return console_on ? Easing_OutCubic : Easing_InCubic;

	default: return Easing_Linear;
	}
}

// wrap an std::string by character
static std::vector<std::string> WrapString(std::string string, INT32 length, INT32 text_scale, fontdef_t font)
{
	INT32 width = 0;
	std::vector<std::string> final_lines = { "" };

	// preserve color across lines
	char color_char = 0x80;

	for (size_t i = 0; i < string.length(); i++)
	{
		char character_id = string[i];

		if (character_id & 0x80)
		{
			final_lines.front() += character_id;
			color_char = character_id;

			continue;
		}

		patch_t *character = font.chars[character_id - FONTSTART];

		if (character && character_id >= FONTSTART)
			width += character->width * text_scale;
		else
			width += font.spacewidth * text_scale;

		if (width >= length || character_id == '\n')
		{
			width = 0;

			// new line
			final_lines.emplace(final_lines.begin(), "");
			final_lines.front() += color_char;
			final_lines.front() += character_id;
		}
		else
		{
			final_lines.front() += character_id;
		}
	}

	return final_lines;
}

// draw the console background, text, and prompt if enough place
//
static void CON_DrawConsole(void)
{
	fixed_t delta = std::clamp(renderdeltatics, 0, FRACUNIT);

	if (console_on)
		console_animation += delta * cons_speed.value / 100;
	else
		console_animation -= delta * cons_speed.value / 72;

	console_animation = std::clamp(console_animation, 0, FRACUNIT);

#ifdef VIRTUAL_KEYBOARD
	// Close the console if the screen keyboard is not visible
	if (console_on && !I_KeyboardOnScreen())
		CON_Toggle();
#endif

	if (console_animation > 0.f)
	{
		fixed_t background_height = vid.height * cons_height.value / 100;
		fixed_t spacing_side = cons_spacing.value * 4 * vid.dup;

		// Competent C programming.
		fixed_t (*easing)(fixed_t, fixed_t, fixed_t) = GetCurrentEasingFunction();

		fixed_t console_animation_eased = easing(console_animation, -background_height, 0);
		fixed_t scrim_fade = easing(console_animation, FRACUNIT * 10 - 1, FRACUNIT * 5) / FRACUNIT;

		// scrim
		V_DrawFill(0, 0, vid.width, vid.height, 31 | V_NOSCALEPATCH | V_NOSCALESTART | (scrim_fade << V_ALPHASHIFT));

		V_DrawFill(spacing_side, console_animation_eased, vid.width - spacing_side * 2, background_height, GetConsoleBackgroundColor(cons_backcolor.value) | V_NOSCALEPATCH | V_NOSCALESTART | V_30TRANS);

		// text
		fontdef_t font = GetCurrentFont();

		fixed_t text_scale = vid.meddup;
		fixed_t text_spacing = (font.linespacing - 2) * text_scale;
		fixed_t text_height = 8 * text_scale;

		fixed_t background_padding = (cons_spacing.value * 4 + 2) * vid.dup;
		fixed_t text_x = spacing_side + background_padding, text_y = console_animation_eased + background_height - text_height - background_padding;
		fixed_t log_text_y = text_y + console_scroll - text_height;

		console_scroll += FixedMul(console_scroll_velocity * 4, delta) / FRACUNIT;
		console_scroll = max(console_scroll, 0);

		if (console_scroll_velocity > 0)
		{
			console_scroll_velocity = max(console_scroll_velocity - delta, 0);
		}
		else
		{
			console_scroll_velocity = min(console_scroll_velocity + delta, 0);
		}

		INT32 small_background_height = text_height * 2 + (4 * text_scale);
		INT32 small_background_y = console_animation_eased + background_height - small_background_height;

		INT32 flags = V_NOSCALESTART | V_ALLOWLOWERCASE | V_MEDSCALEPATCH;

		for (std::string line : console_log)
		{
			// don't go off screen
			if (log_text_y < 0)
				break;

			// skip the unfinished line
			if (line == console_log.front())
				continue;

			// now, i WOULD use V_FontWordWrap but it has issues that require a custom version
			std::vector wrapped = WrapString(line, vid.width - spacing_side - background_padding - text_x, text_scale, font);

			for (std::string sub_line : wrapped)
			{
				if (log_text_y - text_height < small_background_y)
					V_DrawFontString(text_x, log_text_y - text_height, flags, FRACUNIT, FRACUNIT, sub_line.c_str(), font);

				log_text_y -= text_spacing;
			}
		}

		std::string display_input = CON_PROMPTCHAR + console_input;
		std::string display_placeholder = CON_PROMPTCHAR "Type a command...";

		V_DrawFill(spacing_side, small_background_y, vid.width - spacing_side * 2, small_background_height, GetConsoleBackgroundColor(cons_backcolor.value) | V_NOSCALEPATCH | V_NOSCALESTART);

		if (console_input.empty())
		{
			V_DrawFontString(text_x, text_y + (2 * text_scale), flags | V_40TRANS, FRACUNIT, FRACUNIT, display_placeholder.c_str(), font);
		}
		else
		{
			V_DrawFontString(text_x, text_y + (2 * text_scale), flags, FRACUNIT, FRACUNIT, display_input.c_str(), font);
		}

		// cursor
		std::string cut = display_input.substr(0, console_input_cursor.first + CON_PROMPTCHAR_LENGTH);
		INT32 cut_position = V_FontStringWidth(cut.c_str(), flags, font);

		// selection box
		if (console_input_cursor.first != console_input_cursor.second)
		{
			std::string cut_tail = display_input.substr(0, console_input_cursor.second + CON_PROMPTCHAR_LENGTH);
			INT32 cut_tail_position = V_FontStringWidth(cut_tail.c_str(), flags, font);


			V_DrawFill(text_x + min(cut_position, cut_tail_position), text_y, CON_PROMPTCHAR_LENGTH + abs(cut_tail_position - cut_position), text_spacing, cv_menubgcolor.value | V_NOSCALEPATCH | V_NOSCALESTART | V_TRANSLUCENT);
		}

		V_DrawFontString(text_x + cut_position, text_y + (2 * text_scale), flags, FRACUNIT, FRACUNIT, "|", font);

		// scam autocompleters
		if (!console_input_completions.empty())
		{
			INT32 completion_text_position = V_FontStringWidth(console_input_completion_base.c_str(), flags, font);
			fixed_t completion_width = 0;

			for (size_t i = 0; i < console_input_completions.size(); i++)
			{
				auto completion = console_input_completions[i];

				if (completion.second == -1)
					completion.second = V_FontStringWidth(completion.first.c_str(), flags, font);

				completion_width = max(completion_width, completion.second);
			}

			fixed_t completion_x = text_x + completion_text_position + text_height / 2;
			fixed_t completion_y = text_y + text_spacing;
			fixed_t completion_height = console_input_completions.size() * text_spacing;

			// snap to bottom
			completion_y -= max(completion_y + completion_height - vid.height, 0);

			completion_width += text_scale * 2;
			completion_height += text_scale;

			V_DrawFill(completion_x, completion_y, completion_width, completion_height, cv_menubgcolor.value | V_NOSCALEPATCH | V_NOSCALESTART | V_30TRANS);

			if (console_input_completion_num >= 0)
				V_DrawFill(completion_x, completion_y + text_scale + (console_input_completion_num * text_spacing),
					completion_width, text_height, (cv_menubgcolor.value - 2) | V_NOSCALEPATCH | V_NOSCALESTART);

			for (auto const &[completion, width] : console_input_completions)
			{
				V_DrawFontString(completion_x + text_scale, completion_y + (2 * text_scale), flags, FRACUNIT, FRACUNIT, completion.c_str(), font);

				completion_y += text_spacing;
			}
		}
	}
}

static void CON_DrawHudlines(void)
{
	// text
	fontdef_t font = GetCurrentFont();

	fixed_t delta = std::clamp(renderdeltatics, 0, FRACUNIT);

	fixed_t spacing_side = cons_spacing.value * 4 * vid.dup;

	fixed_t text_scale = vid.meddup;
	fixed_t text_spacing = (font.linespacing - 2) * text_scale;

	fixed_t text_x = spacing_side, text_y = spacing_side;

	auto i = hud_log.begin();

	while (i != hud_log.end())
	{
		auto line = *i;

		fixed_t fade = 0;

		fixed_t fade_out_threshold = FRACUNIT / 3;

		fixed_t effective_spacing = text_spacing;

		if (line.second <= fade_out_threshold)
		{
			fade = Easing_Linear(FixedDiv(line.second, fade_out_threshold), FRACUNIT * 10, FRACUNIT * 0) / FRACUNIT;
			effective_spacing = Easing_InCubic(FixedDiv(line.second, fade_out_threshold), 0, FRACUNIT * effective_spacing) / FRACUNIT;
		}

		V_DrawFontString(text_x, text_y, V_NOSCALESTART | V_ALLOWLOWERCASE | V_MEDSCALEPATCH | (fade << V_ALPHASHIFT), FRACUNIT, FRACUNIT, line.first.c_str(), font);
		text_y += effective_spacing;

		// decrease in seconds
		(*i).second -= delta / TICRATE;

		if ((*i).second <= 0)
		{
			i = hud_log.erase(i);
		}
		else
		{
			i++;
		}
	}
}

// Console refresh drawer, call each frame
//
void CON_Drawer(void)
{
	if (!con_started || !graphics_started)
	{
		return;
	}

	Lock_state();

	if (!console_on && (gamestate == GS_LEVEL || gamestate == GS_INTERMISSION || gamestate == GS_CREDITS
	|| gamestate == GS_EVALUATION || gamestate == GS_ENDING || gamestate == GS_CUTSCENE
	|| gamestate == GS_WAITINGPLAYERS || cv_debug))
		CON_DrawHudlines();

	CON_DrawConsole();

	Unlock_state();
}
