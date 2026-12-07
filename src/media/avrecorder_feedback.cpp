// RING RACERS
//-----------------------------------------------------------------------------
// Copyright (C) 2023 by James Robert Roman
//
// This program is free software distributed under the
// terms of the GNU General Public License, version 2.
// See the 'LICENSE' file for more details.
//-----------------------------------------------------------------------------

#include <filesystem>
#include <sstream>
#include <string>

#include <format>

#include "../cxxutil.hpp"
#include "avrecorder_impl.hpp"

extern "C" {

#include "../v_video.h"

}

using namespace srb2::media;

using Impl = AVRecorder::Impl;

namespace
{

constexpr float kMb = 1024.f * 1024.f;

}; // namespace

void Impl::container_dtor_handler(const MediaContainer& container) const
{
	// Note that because this method is called from
	// container_'s destructor, any member variables declared
	// after Impl::container_ should not be accessed by now
	// (since they would have already destructed).

	if (max_size_ && container.size() > *max_size_)
	{
		const std::string line = std::format(
			"Video size has exceeded limit {} > {} ({}%)."
			" This should not happen, please report this bug.\n",
			container.size(),
			*max_size_,
			100.f * (*max_size_ / static_cast<float>(container.size()))
		);

		CONS_Alert(CONS_WARNING, "%s\n", line.c_str());
	}

	std::ostringstream msg;

	msg << "Video saved: " << std::filesystem::path(container.file_name()).filename().string()
		<< std::format(" ({:.2f}", container.size() / kMb);

	if (max_size_)
	{
		msg << std::format("/{:.2f}", *max_size_ / kMb);
	}

	msg << std::format(" MB, {:.1f}", container.duration().count());

	if (max_duration_config_)
	{
		msg << std::format("/{:.1f}", max_duration_config_->count());
	}

	msg << " seconds)";

	CONS_Printf("%s\n", msg.str().c_str());
}

void AVRecorder::print_configuration() const
{
	if (impl_->audio_encoder_)
	{
		const auto& a = *impl_->audio_encoder_;

		CONS_Printf("Audio: %s %dch %d Hz\n", a.name(), a.channels(), a.sample_rate());
	}

	if (impl_->video_encoder_)
	{
		const auto& v = *impl_->video_encoder_;

		CONS_Printf(
			"Video: %s %dx%d %d fps %d threads\n",
			v.name(),
			v.width(),
			v.height(),
			v.frame_rate(),
			v.thread_count()
		);
	}
}
