// SONIC ROBO BLAST 2
//-----------------------------------------------------------------------------
// Copyright (C) 2026 by GLide KS, romoney5.
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------
/// \file  lua_banpyura.c
/// \brief Custom Lua functions for SRB2 Banpyura

#include "lua_script.h"
#include "lua_libs.h"

// romoney5 TODO: don't always include this
#include "hardware/hw_glob.h"
#include "hardware/hw_drv.h"

angle_t Banpyura_SpriteShadow_Angle = 0;
boolean Banpyura_SpriteShadow_SnapToCamera = true;

///////////////
// FUNCTIONS //
///////////////

// Banpyura.SpriteShadow_SetAngle(angle_t angle?)
static int lib_SpriteShadow_SetAngle(lua_State *L)
{
	if (!lua_isnoneornil(L, 1))
	{
		Banpyura_SpriteShadow_Angle = luaL_checkangle(L, 1);
		Banpyura_SpriteShadow_SnapToCamera = false;
	}
	else
	{
		Banpyura_SpriteShadow_Angle = 0;
		Banpyura_SpriteShadow_SnapToCamera = true;
	}

	return 0;
}

// Banpyura.Shader_PushUniform(string shader_name, string uniform_name, fixed_t value1, ...)
static int lib_Shader_PushUniform(lua_State *L)
{
	// TODO: support passing in arrays (pglUniform1fv)

	const char *shader_name = luaL_checkstring(L, 1);
	const char *uniform_name = luaL_checkstring(L, 2);

	INT32 shader_id;

	if (!shader_name)
	{
		return luaL_error(L, "expected shader target name");
	}
	else if (!stricmp(shader_name, "all"))
	{
		shader_id = -1;
	}
	else
	{
		shader_id = HWR_GetShaderID(shader_name);

		if (shader_id == -1)
		{
			return luaL_error(L, "invalid shader target name");
		}
	}

	if (!uniform_name)
	{
		return luaL_error(L, "expected uniform name");
	}

	if (lua_isnoneornil(L, 3))
	{
		return luaL_error(L, "expected uniform value(s)");
	}

#ifdef HWRENDER
	INT32 num_values = lua_gettop(L) - 2;
	float values[4];

	for (size_t i = 0; i < num_values; i++)
	{
		values[i] = FixedToFloat(luaL_checkfixed(L, i + 3));
	}
	
	if (shader_id != -1)
	{
		INT32 shader = HWR_GetShaderFromTarget(shader_id);

		if (!HWD.pfnPushShaderUniforms(shader, uniform_name, num_values, values))
			return luaL_error(L, "failed to set uniform name");
	}
	else
	{
		for (size_t i = 0; i < NUMSHADERTARGETS; i++)
		{
			INT32 shader = HWR_GetShaderFromTarget(i);

			HWD.pfnPushShaderUniforms(shader, uniform_name, num_values, values);
		}
	}
#endif // HWRENDER

	return 0;
}


static luaL_Reg Banpyura[] = {
	{"SpriteShadow_SetAngle", lib_SpriteShadow_SetAngle},
	{"Shader_PushUniform", lib_Shader_PushUniform},
	{NULL, NULL}
};

int LUA_BanpyuraLib(lua_State *L)
{
	luaL_register(L, "Banpyura", Banpyura);

	lua_pushboolean(L, true);
	lua_setfield(L, -2, "Chocolate");

	return 0;
}
