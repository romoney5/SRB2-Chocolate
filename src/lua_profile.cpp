// DR. ROBOTNIK'S RING RACERS
//-----------------------------------------------------------------------------
// Copyright (C) 2023 by James Robert Roman
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------

#include <algorithm>
#include <cstddef>
#include <unordered_map>
#include <string>
#include <string_view>
#include <vector>

#include <format>

extern "C" {
#include "blua/lua.h"

#include "v_video.h"
#include "netcode/d_netcmd.h"

#include "command.h"
#include "doomtype.h"
#include "i_system.h"
#include "m_perfstats.h"
};
#include "lua_profile.h"

extern "C" consvar_t cv_lua_profile;

namespace
{

precise_t g_time_reference;
int g_tics_counted;

double g_running_tic_time;
double g_avg_tic_time;

bool g_invalid;

}; // namespace

struct lua_timer_t
{
	struct Stat
	{
		double calls = 0;
		double time = 0.0;
	};

	Stat running, avg;
};

namespace
{

std::unordered_map<std::string, lua_timer_t> g_tic_timers;

}; // namespace

lua_timer_t* LUA_BeginFunctionTimer(lua_State* L, int fn_idx, const char* name)
{
	lua_Debug ar;

	lua_pushvalue(L, fn_idx);
	lua_getinfo(L, ">S", &ar);

	auto label = [&]
	{
		using sv = std::string_view;
		sv view{ar.source};

		switch (view.front())
		{
		case '@': // file
		{
			if (std::size_t p = view.rfind('/'); p != sv::npos) // lump or base
			{
				int addon_sep = view.find('|'); // separator between path/addon.pk3 and lua/main.lua
				int start = view.substr(0, addon_sep).rfind(PATHSEP) + 1; // everything before addon_sep and after the last \

				sv addon_name = view.substr(start, addon_sep - start); // romoney5: i despise how c++ substr is start and COUNT instead of end
				sv lua_name = view.substr(p + 1);

				return std::string(addon_name) + " | " + std::string(lua_name);
			}
			break;

		}
		case '=': // ??
			view.remove_prefix(1);
			break;
		}

		return std::string(view);
	};

	auto [it, ins] = g_tic_timers.try_emplace(std::format("{}:{} ({})", label(), ar.linedefined, name));
	auto& [key, timer] = *it;

	g_time_reference = I_GetPreciseTime();

	return &timer;
}

void LUA_EndFunctionTimer(lua_timer_t* timer)
{
	precise_t t = I_GetPreciseTime() - g_time_reference;
	double precision = I_GetPrecisePrecision();

	timer->running.time += t / precision;
	timer->running.calls += 1.0;
}

void LUA_ResetTicTimers(void)
{
	if (cv_lua_profile.value <= 0)
	{
		return;
	}

	if (g_tics_counted < cv_lua_profile.value)
	{
		g_tics_counted++;

		double precision = I_GetPrecisePrecision();
		g_running_tic_time += ps_prevtictime / precision;
	}
	else
	{
		double counted = g_tics_counted;

		for (auto& [key, timer] : g_tic_timers)
		{
			timer.avg = {timer.running.calls / counted, timer.running.time / counted};
			timer.running = {};
		}

		g_avg_tic_time = g_running_tic_time / counted;
		g_running_tic_time = 0.0;

		g_tics_counted = 1;

		g_invalid = false;
	}
}

void LUA_RenderTimers(void)
{
	//using srb2::Draw;

	// romoney5: not a constant anymore but i can't be bothered to change the name
	int kRowHeight = 4;
	int flags = V_ALLOWLOWERCASE;

	V_DrawSmallString(0, -kRowHeight, flags, std::format("-- AVERAGES PER TIC (over {} tics) --", cv_lua_profile.value).c_str());

	if (g_invalid)
	{
		//row.flags(V_GRAYMAP).text("  <Data pending>");
		V_DrawSmallString(0, kRowHeight, flags | V_GRAYMAP, "  <Data pending>");
		return;
	}

	std::vector<decltype(g_tic_timers)::iterator> view;
	view.reserve(g_tic_timers.size());

	auto color_flag = [](double t)
	{
		if (t < 10.0)
		{
			return V_GRAYMAP;
		}
		else if (t >= 100.0)
		{
			return V_YELLOWMAP;
		}
		else
		{
			return 0;
		}
	};

	{
		double cumulative = 0.0;

		for (auto it = g_tic_timers.begin(); it != g_tic_timers.end(); ++it)
		{
			auto& [key, timer] = *it;

			cumulative += timer.avg.time;

			if (timer.avg.time > 0.0)
			{
				view.push_back(it);
			}
		}

		V_DrawRightAlignedSmallString(35, kRowHeight, flags | V_GREENMAP,
			std::format("{:.2f} us", cumulative * 1'000'000.0).c_str());
		V_DrawSmallString(35, kRowHeight, flags | V_GREENMAP,
			std::format(" - TOTAL", cumulative * 1'000'000.0).c_str());

		kRowHeight += 4;

		V_DrawRightAlignedSmallString(35, kRowHeight, flags | V_GREENMAP,
			std::format("{:.2f} ms", cumulative * 1000.0).c_str());

		kRowHeight += 4;

		V_DrawRightAlignedSmallString(25, kRowHeight, flags | V_GREENMAP,
			std::format(
				"{:.2f}",
				(cumulative / g_avg_tic_time) * 100.0
			).c_str());
		V_DrawSmallString(25, kRowHeight, flags | V_GREENMAP,
			std::format(
				"% Lua overhead ({:.2f} / {:.2f}) (w/o render time)",
				cumulative * TICRATE,
				g_avg_tic_time * TICRATE
			).c_str());

		kRowHeight += 8;
	}

	std::sort(
		view.rbegin(),
		view.rend(),
		[](auto a, auto b)
		{
			auto& [k1, t1] = *a;
			auto& [k2, t2] = *b;
			return t1.avg.time < t2.avg.time;
		}
	);

	int displayed = 0;
	int limit = 20;

	for (auto it : view)
	{
		auto& [key, timer] = *it;

		double t = timer.avg.time * 1'000'000.0;

		V_DrawRightAlignedSmallThinString(35, kRowHeight, flags | color_flag(t),
			std::format(
				"{:.2f} us",
				t,
				timer.avg.calls,
				key
			).c_str());

		V_DrawSmallThinString(40, kRowHeight, flags | color_flag(t),
			std::format(
				"{:.1f} calls - {}",
				timer.avg.calls,
				key
			).c_str());

		kRowHeight += 5;
		displayed++;

		if (displayed >= limit)
		{
			V_DrawRightAlignedSmallThinString(35, kRowHeight, flags | V_GRAYMAP,
				std::format(
					"..."
				).c_str());

			break;
		}
	}
}

void lua_profile_OnChange(void)
{
	g_invalid = true;

	if (cv_lua_profile.value == 0)
	{
		g_tic_timers = {};
	}
}
