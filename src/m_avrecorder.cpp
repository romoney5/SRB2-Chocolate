// RING RACERS
//-----------------------------------------------------------------------------
// Copyright (C) 2023 by James Robert Roman
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <exception>
#include <memory>
#include <stdexcept>

#include <format>
#include <span>

#include "cxxutil.hpp"
#include "m_avrecorder.hpp"
#include "media/options.hpp"

extern "C" {

#include "command.h"
#include "i_sound.h"
#include "m_avrecorder.h"
#include "m_fixed.h"
#include "m_misc.h"   // movie cap cvars
#include "screen.h"	  // vid global
#include "st_stuff.h" // st_palette
#include "v_video.h"  // pLocalPalette

#include "hardware/hw_main.h"

}

#ifdef min
#undef min
#undef max
#endif

using namespace srb2::media;

namespace
{

namespace Res
{

// Using an unscoped enum here so it can implicitly cast to
// int (in CV_PossibleValue_t). Wrap this in a namespace so
// access is still scoped. E.g. Res::kGame

enum : int32_t
{
	kGame, // user chosen resolution, vid.width
	kBase, // smallest version maintaining aspect ratio, vid.width / vid.dupx
	kBase2x,
	kBase4x,
	kCustom, // webm_custom_resolution
};

}; // namespace Res

CV_PossibleValue_t webm_resolution_cons_t[] = {
	{Res::kGame, "Native"},
	{Res::kBase, "Small"},
	{Res::kBase2x, "Medium"},
	{Res::kBase4x, "Large"},
	{Res::kCustom, "Custom"},
	{0, NULL}};

}; // namespace

consvar_t cv_webm_resolution = CVAR_INIT("webm_resolution", "Medium", CV_SAVE, webm_resolution_cons_t, NULL);
consvar_t cv_webm_custom_resolution = CVAR_INIT("webm_custom_resolution", "640x400", CV_SAVE, NULL, NULL);

consvar_t cv_webm_fps = CVAR_INIT("webm_fps", "60", CV_SAVE, CV_Natural, NULL);

consvar_t cv_webm_sound = CVAR_INIT("webm_sound", "On", CV_SAVE, CV_OnOff, NULL);

std::shared_ptr<AVRecorder> g_av_recorder;

void M_AVRecorder_AddCommands(void)
{
	CV_RegisterVar(&cv_webm_custom_resolution);
	CV_RegisterVar(&cv_webm_fps);
	CV_RegisterVar(&cv_webm_resolution);
	CV_RegisterVar(&cv_webm_sound);

	srb2::media::Options::register_all();
}

static AVRecorder::Config configure()
{
	AVRecorder::Config cfg {};

	if (cv_movie_duration.value > 0)
	{
		cfg.max_duration = std::chrono::duration<float>(FixedToFloat(cv_movie_duration.value));
	}

	if (cv_movie_size.value > 0)
	{
		cfg.max_size = FixedToFloat(cv_movie_size.value) * 1024 * 1024;
	}

	if (sound_started && cv_webm_sound.value)
	{
		cfg.audio = AVRecorder::Config::Audio { 44100 };
	}

	cfg.video = AVRecorder::Config::Video { };
	AVRecorder::Config::Video& v = *cfg.video;
	v.frame_rate = cv_webm_fps.value;

	auto basex = [&v](int scale)
	{
		v.width = vid.width / vid.dup * scale;
		v.height = vid.height / vid.dup * scale;
	};

	switch (cv_webm_resolution.value)
	{
	case Res::kGame:
		v.width = vid.width;
		v.height = vid.height;
		break;

	case Res::kBase:
		basex(1);
		break;

	case Res::kBase2x:
		basex(2);
		break;

	case Res::kBase4x:
		basex(4);
		break;

	case Res::kCustom:
		if (sscanf(cv_webm_custom_resolution.string, "%dx%d", &v.width, &v.height) != 2)
		{
			throw std::invalid_argument(std::format(
				"Bad webm_custom_resolution '{}', should be <width>x<height> (e.g. 640x400)",
				cv_webm_custom_resolution.string
			));
		}
		break;

	default:
		SRB2_ASSERT(false);
	}

	return cfg;
}

boolean M_AVRecorder_Open(const char* filename)
{
	try
	{
		AVRecorder::Config cfg = configure();

		cfg.file_name = filename;

		g_av_recorder = std::make_shared<AVRecorder>(cfg);

		I_UpdateAudioRecorder();

		return true;
	}
	catch (const std::exception& ex)
	{
		CONS_Alert(CONS_ERROR, "Exception starting video recorder: %s\n", ex.what());
		return false;
	}
}

void M_AVRecorder_Close(void)
{
	g_av_recorder.reset();

	I_UpdateAudioRecorder();
}

const char* M_AVRecorder_GetFileExtension(void)
{
	return AVRecorder::file_extension();
}

const char* M_AVRecorder_GetCurrentFormat(void)
{
	SRB2_ASSERT(g_av_recorder != nullptr);

	return g_av_recorder->format_name();
}

void M_AVRecorder_PrintCurrentConfiguration(void)
{
	SRB2_ASSERT(g_av_recorder != nullptr);

	g_av_recorder->print_configuration();
}

boolean M_AVRecorder_IsExpired(void)
{
	SRB2_ASSERT(g_av_recorder != nullptr);

	return g_av_recorder->invalid();
}


float M_AVRecorder_GetSize(void)
{
	if (!g_av_recorder)
	{
		return 0.f;
	}

	return g_av_recorder->size();
}

INT32 M_AVRecorder_GetFrames(void)
{
	if (!g_av_recorder)
	{
		return 0;
	}

	return (INT32)(g_av_recorder->duration() * TICRATE);
}

void M_AVRecorder_CopySoftwareScreen(void)
{
	SRB2_ASSERT(g_av_recorder != nullptr);

	// downscale it here so that the avrecorder doesn't struggle doing it
	INT32 downscale = g_av_recorder->get_downscale();
	INT32 width = vid.width / downscale, height = vid.height / downscale;

	auto frame = g_av_recorder->new_staging_video_frame(width, height);

	if (!frame)
	{
		return;
	}

	std::span<RGBA_t> pal(&pLocalPalette[std::max(st_palette, 0) * 256], 256);
	UINT8 *screen = screens[0];
	std::span<uint8_t> linear((UINT8 *)malloc(3 * width * height), 3 * width * height);

	// convert palette indexes to rgb8
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			int index = y * width + x;
			int screen_index = (y * downscale) * vid.width + (x * downscale);

			const RGBA_t &c = pal[screen[screen_index]];

			linear[index * 3] = c.s.red;
			linear[index * 3 + 1] = c.s.green;
			linear[index * 3 + 2] = c.s.blue;
		}
	}

	std::copy(linear.begin(), linear.end(), frame->screen.begin());

	free(linear.data());
	g_av_recorder->push_staging_video_frame(std::move(frame));
}

void M_AVRecorder_CopyOpenGLScreen(void)
{
	SRB2_ASSERT(g_av_recorder != nullptr);

	INT32 downscale = g_av_recorder->get_downscale();
	INT32 width = vid.width / downscale, height = vid.height / downscale;

	auto frame = g_av_recorder->new_staging_video_frame(width, height);

	if (!frame)
	{
		return;
	}
	UINT8 *linear = HWR_GetScreenshot(downscale);
	std::span data = std::as_bytes(std::span(linear, 3 * width * height));

	auto data_begin = reinterpret_cast<const uint8_t *>(data.data());
	auto data_end = reinterpret_cast<const uint8_t *>(data.data() + data.size_bytes());
	std::copy(data_begin, data_end, frame->screen.begin());
	g_av_recorder->push_staging_video_frame(std::move(frame));

	free(linear);
}

void M_AVRecorder_RecordAudio(INT16 *stream, int len)
{
	if (g_av_recorder)
		g_av_recorder->push_audio_samples(std::span{ (srb2::audio::Sample<2> *)stream, (size_t)len / 2 });
}
