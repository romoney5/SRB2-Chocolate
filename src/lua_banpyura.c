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
#include "z_zone.h"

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
	INT32 num_components;
	INT32 num_items;
	float *values;

	if (!lua_istable(L, 3)) // standard 1-4 arguments
	{
		num_components = lua_gettop(L) - 2;
		num_items = 1;

		values = Z_Malloc(num_components * sizeof(float), PU_STATIC, NULL);

		for (size_t i = 0; i < num_components; i++)
		{
			if (!lua_isnumber(L, i + 3))
			{
				Z_Free(values); // it's going to error anyway
				values = NULL; // i'm not confident in my c code though, so ensure a segfault
			}

			values[i] = FixedToFloat(luaL_checkfixed(L, i + 3));
		}
	}
	else // array
	{
		num_items = lua_objlen(L, 3);

		lua_pushnumber(L, 1); // index 1 of table
		lua_gettable(L, 3);

		if (!lua_istable(L, -1))
		{
			return luaL_error(L, "uniform array contains non-tables");
		}

		num_components = lua_objlen(L, -1);

		if (num_components == 0)
		{
			return luaL_error(L, "zero components in first array item");
		}
		
		lua_pop(L, 1);

		values = Z_Malloc(num_items * num_components * sizeof(float), PU_STATIC, NULL);

		for (size_t i = 0; i < num_items; i++)
		{
			lua_pushnumber(L, i + 1);
			lua_gettable(L, 3);

			for (size_t ii = 0; ii < num_components; ii++)
			{
				lua_pushnumber(L, ii + 1);
				lua_gettable(L, 4);

				if (!lua_isnumber(L, -1)) // same case as before
				{
					Z_Free(values);
					values = NULL;
				}

				values[i * num_components + ii] = FixedToFloat(luaL_checkfixed(L, -1));

				lua_pop(L, 1); // pop the gettable
			}

			lua_pop(L, 1); // pop the gettable
		}
	}
	
#define PUSH_UNIFORM(target) \
{ \
	INT32 shader = HWR_GetShaderFromTarget(target); \
	 \
	HWD.pfnPushShaderUniform(shader, uniform_name, num_items, num_components, values); \
}

	if (shader_id != -1)
	{
		PUSH_UNIFORM(shader_id);
	}
	else
	{
		for (size_t i = 0; i < NUMSHADERTARGETS; i++)
			PUSH_UNIFORM(i);
	}

	Z_Free(values);

#undef PUSH_UNIFORM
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
