/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include "caihong-af/caihong_af_runtime.h"
#include <fstream>
#include <iterator>
#include <sys/utsname.h>
#include <libcamera/base/file.h>
#include "libcamera/internal/yaml_parser.h"

namespace libcamera {

struct CaihongAfProfile {
	caihong::FocusRuntime::Configuration photo;
	caihong::FocusRuntime::Configuration video;
	bool defaultContinuous;
	int32_t minimum, maximum;

	template<size_t N>
	static std::optional<std::array<int32_t, N>> array(const ValueNode &node)
	{
		if (!node.isList() || node.size() != N)
			return std::nullopt;
		std::array<int32_t, N> out;
		for (size_t i = 0; i < N; ++i) {
			auto value = node[i].get<int32_t>();
			if (!value)
				return std::nullopt;
			out[i] = *value;
		}
		return out;
	}
	static std::optional<caihong::FocusStepTable> steps(const ValueNode &node)
	{
		auto thresholds = array<4>(node["thresholds"]);
		auto coarse = array<5>(node["coarse"]);
		auto fine = array<5>(node["fine"]);
		if (!thresholds || !coarse || !fine)
			return std::nullopt;
		return caihong::FocusStepTable{ *thresholds, *coarse, *fine };
	}

	static std::optional<CaihongAfProfile> load(const char *path, const std::string &sensor,
						 const std::string &actuator)
	{
		if (!path || !*path)
			return std::nullopt;
		File file(path);
		if (!file.open(File::OpenModeFlag::ReadOnly) || file.size() <= 0 || file.size() > 16384)
			return std::nullopt;
		auto root = YamlParser::parse(file);
		if (!root)
			return std::nullopt;
		const auto &r = *root;
		auto version = r["version"].get<unsigned int>();
		auto expectedSensor = r["sensor"].get<std::string>();
		auto expectedActuator = r["actuator"].get<std::string>();
		auto serial = r["soc_serial"].get<std::string>();
		auto kernel = r["kernel_release"].get<std::string>();
		auto buildId = r["actuator_build_id"].get<std::string>();
		if (!version || *version != 1 || !expectedSensor || *expectedSensor != sensor ||
		    !expectedActuator || actuator != *expectedActuator ||
		    !serial || serial->empty() || !kernel || !buildId || buildId->size() != 40)
			return std::nullopt;
		std::ifstream identity("/sys/devices/soc0/serial_number");
		std::string currentSerial;
		if (!std::getline(identity, currentSerial) || currentSerial != *serial)
			return std::nullopt;
		struct utsname uts;
		if (uname(&uts) || *kernel != uts.release)
			return std::nullopt;
		std::ifstream note("/sys/module/gt9772/notes/.note.gnu.build-id", std::ios::binary);
		std::string bytes((std::istreambuf_iterator<char>(note)), std::istreambuf_iterator<char>());
		if (bytes.size() != 36 || bytes.substr(12, 4) != std::string("GNU\0", 4))
			return std::nullopt;
		std::string actualId;
		static constexpr char hex[] = "0123456789abcdef";
		for (size_t i = 16; i < bytes.size(); ++i) {
			unsigned char value = bytes[i];
			actualId += hex[value >> 4];
			actualId += hex[value & 15];
		}
		if (actualId != *buildId)
			return std::nullopt;

		auto infinity = r["infinity_dac"].get<int32_t>();
		auto macro = r["macro_dac"].get<int32_t>();
		auto im = r["infinity_margin"].get<float>();
		auto mm = r["macro_margin"].get<float>();
		auto count = r["logical_steps"].get<unsigned int>();
		auto photoSteps = steps(r["photo"]), videoSteps = steps(r["video"]);
		auto photoBroadSteps = steps(r["photo_broad"]), videoBroadSteps = steps(r["video_broad"]);
		auto drop = r["coarse_drop_ratio"].get<float>();
		auto prominence = r["minimum_prominence"].get<float>();
		auto verification = r["verification_ratio"].get<float>();
		auto contrastChange = r["contrast_change"].get<float>();
		auto appearanceChange = r["appearance_change"].get<float>();
		auto exposureChange = r["exposure_change"].get<float>();
		auto comparisonExposureChange = r["comparison_exposure_change"].get<float>();
		auto lumaChange = r["luma_change"].get<float>();
		auto stable = r["stable_frames"].get<unsigned int>();
		auto cooldown = r["cooldown_frames"].get<unsigned int>();
		auto cap = r["max_dac_step"].get<unsigned int>();
		auto interval = r["write_interval_us"].get<unsigned int>();
		auto guard = r["minimum_guard_us"].get<unsigned int>();
		auto timeout = r["search_timeout_ms"].get<unsigned int>();
		auto continuous = r["default_continuous"].get<bool>();
		if (!infinity || !macro || !im || !mm || !count || !photoSteps || !videoSteps || !photoBroadSteps || !videoBroadSteps ||
		    !drop || !prominence || !verification || !contrastChange || !appearanceChange || !exposureChange || !comparisonExposureChange ||
		    !lumaChange || !stable || !cooldown || !cap || !interval || !guard || !timeout || !continuous ||
		    *cap > 12 || *interval < 34000 || *interval > 1000000 ||
		    *guard < 100000 || *guard > 1000000 || *timeout > 60000)
			return std::nullopt;
		auto lens = caihong::FocusLensMap::create(*infinity, *macro, *im, *mm, *count);
		if (!lens)
			return std::nullopt;
		caihong::FocusSceneMonitor::Configuration monitor{ *contrastChange, *exposureChange, *lumaChange, *stable, *cooldown, *appearanceChange };
		caihong::FocusRuntime::Configuration photo{ *lens, {*photoSteps, *count, *drop, *prominence, *verification}, monitor, *cap, uint64_t(*interval) * 1000, uint64_t(*guard) * 1000, uint64_t(*timeout) * 1000000 };
		photo.search.broadSteps = *photoBroadSteps;
		photo.comparisonExposureChange = *comparisonExposureChange;
		auto video = photo;
		video.search.steps = *videoSteps;
		video.search.broadSteps = *videoBroadSteps;
		if (!caihong::FocusRuntime::create(photo) || !caihong::FocusRuntime::create(video))
			return std::nullopt;
		return CaihongAfProfile{ photo, video, *continuous, lens->positions().back(), lens->positions().front() };
	}
};

} /* namespace libcamera */
