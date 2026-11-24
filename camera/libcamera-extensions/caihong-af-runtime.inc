/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* Included inside namespace libcamera after SimpleCameraData's definition. */

static_assert(controls::AfModeManual == 0 && controls::AfModeAuto == 1 && controls::AfModeContinuous == 2);

static uint64_t caihongFocusNow()
{
	return std::chrono::duration_cast<std::chrono::nanoseconds>(utils::clock::now().time_since_epoch()).count();
}

void SimpleCameraData::loadCalibratedFocusProfile()
{
	const char *path = utils::secure_getenv("LIBCAMERA_CAIHONG_AF_PROFILE");
	if (!path || sensor_->model() != "sc1320cs")
		return;
	calibratedAfRequested_ = true;
	calibratedAfProfile_ = CaihongAfProfile::load(path, sensor_->model(), focusLens_->model());
	if (!calibratedAfProfile_) {
		LOG(SimplePipeline, Warning) << "Calibrated autofocus profile rejected; automatic movement disabled";
		return;
	}
	calibratedAfTimer_.timeout.disconnect(this);
	calibratedAfTimer_.timeout.connect(this, &SimpleCameraData::advanceCalibratedFocus);
	focusMinimum_ = calibratedAfProfile_->minimum;
	focusMaximum_ = calibratedAfProfile_->maximum;
	ControlInfoMap::Map revised(controlInfo_.begin(), controlInfo_.end());
	revised.insert_or_assign(&controls::draft::FocusAbsolute,
		ControlInfo(focusMinimum_, focusMaximum_, std::clamp(focusPosition_, focusMinimum_, focusMaximum_)));
	const ControlValue mode(calibratedAfProfile_->defaultContinuous ? controls::AfModeContinuous : controls::AfModeManual);
	revised.insert_or_assign(&controls::AfMode, ControlInfo(controls::AfModeValues, mode));
	controlInfo_ = ControlInfoMap(std::move(revised), controls::controls);
	LOG(SimplePipeline, Info) << "Per-unit calibrated autofocus profile accepted; DAC "
		<< focusMinimum_ << ".." << focusMaximum_;
}

void SimpleCameraData::updateCalibratedFocusState()
{
	if (!calibratedAf_)
		return;
	switch (calibratedAf_->status()) {
	case caihong::FocusRuntime::Status::Idle: afState_ = controls::AfStateIdle; break;
	case caihong::FocusRuntime::Status::Scanning: afState_ = controls::AfStateScanning; break;
	case caihong::FocusRuntime::Status::Focused: afState_ = controls::AfStateFocused; break;
	case caihong::FocusRuntime::Status::Failed: afState_ = controls::AfStateFailed; break;
	}
}

int SimpleCameraData::beginCalibratedFocus(const ControlList *initial)
{
	calibratedAfTimer_.stop();
	calibratedAf_.reset();
	if (!calibratedAfRequested_)
		return 0;
	afMode_ = controls::AfModeManual;
	afModeChosen_ = false;
	afState_ = controls::AfStateIdle;
	const auto requestedMode = initial ? initial->get(controls::AfMode) : std::nullopt;
	const auto requestedPosition = initial ? initial->get(controls::draft::FocusAbsolute) : std::nullopt;
	if (!calibratedAfProfile_ || !converter_ || !useConversion_ || rawStream_) {
		if (requestedMode && *requestedMode != controls::AfModeManual)
			return -EOPNOTSUPP;
		return 0;
	}
	auto current = focusLens_->getFocusPosition();
	if (!current)
		return -EIO;
	focusPosition_ = *current;
	calibratedAf_ = caihong::FocusRuntime::create(ifeVideoMode_ ? calibratedAfProfile_->video : calibratedAfProfile_->photo);
	if (!calibratedAf_ || focusCaptureEpoch_ == std::numeric_limits<uint64_t>::max() ||
	    !calibratedAf_->beginCapture(++focusCaptureEpoch_, focusPosition_, caihongFocusNow()))
		return -EINVAL;
	int mode = requestedMode ? *requestedMode :
		(requestedPosition || !calibratedAfProfile_->defaultContinuous ? controls::AfModeManual : controls::AfModeContinuous);
	if (mode < controls::AfModeManual || mode > controls::AfModeContinuous)
		return -EINVAL;
	afModeChosen_ = true;
	afMode_ = mode;
	if (!calibratedAf_->setMode(static_cast<caihong::FocusRuntime::Mode>(mode), caihongFocusNow()))
		return -EINVAL;
	if (requestedPosition && mode == controls::AfModeManual) {
		int ret = moveFocus(*requestedPosition);
		if (ret)
			return ret;
	}
	if (initial && mode == controls::AfModeAuto) {
		auto trigger = initial->get(controls::AfTrigger);
		if (trigger && *trigger == controls::AfTriggerStart && !calibratedAf_->trigger(caihongFocusNow(), true))
			return -EINVAL;
	}
	updateCalibratedFocusState();
	return 0;
}

int SimpleCameraData::handleCalibratedFocusControls(Request *request)
{
	const auto mode = request->controls().get(controls::AfMode);
	const auto position = request->controls().get(controls::draft::FocusAbsolute);
	if (mode || position) {
		int selected = mode ? *mode : controls::AfModeManual;
		if (selected < controls::AfModeManual || selected > controls::AfModeContinuous)
			return -EINVAL;
		if (selected != afMode_) {
			calibratedAfTimer_.stop();
			afMode_ = selected;
			if (!calibratedAf_->setMode(static_cast<caihong::FocusRuntime::Mode>(selected), caihongFocusNow()))
				return -EINVAL;
		}
	}
	if (position && afMode_ == controls::AfModeManual) {
		int ret = moveFocus(*position);
		if (ret)
			return ret;
	}
	const auto trigger = request->controls().get(controls::AfTrigger);
	if (trigger && afMode_ == controls::AfModeAuto) {
		if (*trigger == controls::AfTriggerCancel)
			cancelCalibratedFocus();
		else if (*trigger == controls::AfTriggerStart && calibratedAf_->status() != caihong::FocusRuntime::Status::Scanning &&
			 !calibratedAf_->trigger(caihongFocusNow(), true))
			return -EINVAL;
	}
	updateCalibratedFocusState();
	writeFocusMetadata(request);
	return 0;
}

void SimpleCameraData::cancelCalibratedFocus()
{
	calibratedAfTimer_.stop();
	if (calibratedAf_)
		calibratedAf_->cancel();
}

void SimpleCameraData::advanceCalibratedFocus()
{
	/* All callbacks run on the CameraManager thread. Stop() also removes any
	 * earlier deadline; source frames and timer events cannot issue concurrent
	 * writes. The runtime still enforces its minimum interval and generation.
	 */
	calibratedAfTimer_.stop();
	if (!calibratedAf_ || !focusLens_)
		return;
	uint64_t now = caihongFocusNow();
	if (auto write = calibratedAf_->writeDue(now)) {
		int ret = focusLens_->setFocusPosition(write->dac);
		uint64_t completed = caihongFocusNow();
		bool accepted = calibratedAf_->written(*write, ret == 0, completed);
		if (!ret && accepted)
			focusPosition_ = write->dac;
		LOG(SimplePipeline, Debug) << "AF write session=" << focusCaptureEpoch_ << " dac=" << write->dac
			<< " result=" << ret << " completed_ns=" << completed;
	}
	updateCalibratedFocusState();
	if (auto due = calibratedAf_->nextWriteTime())
		calibratedAfTimer_.start(std::chrono::steady_clock::time_point(std::chrono::nanoseconds(*due)));
}

void SimpleCameraData::processCalibratedFocus(FrameBuffer *buffer, bool currentIq)
{
	Request *request = buffer->request();
	if (!request || !calibratedAf_)
		return;
	advanceCalibratedFocus();
	uint64_t now = caihongFocusNow();
	writeFocusMetadata(request);
	if (!currentIq || afMode_ == controls::AfModeManual)
		return;
	auto source = request->metadata().get(controls::SensorTimestamp);
	auto duration = request->metadata().get(controls::FrameDuration);
	auto exposure = request->metadata().get(controls::ExposureTime);
	auto gain = request->metadata().get(controls::AnalogueGain);
	if (!source || *source <= 0 || !duration || *duration <= 0 || *duration > 1000000 || !exposure || !gain)
		return;
	auto ticket = calibratedAf_->acceptsFrame(focusCaptureEpoch_, buffer->metadata().sequence, *source, *duration * 1000);
	if (!ticket)
		return;
	int32_t imagePosition = calibratedAf_->commandedDac();
	const StreamConfiguration *configuration = nullptr;
	for (const auto &[stream, output] : request->buffers())
		if (output == buffer) { configuration = &stream->configuration(); break; }
	if (!configuration || configuration->pixelFormat != formats::NV12 || buffer->planes().empty())
		return;
	unsigned int width = configuration->size.width, height = configuration->size.height, stride = configuration->stride;
	if (width < 6 || !height || stride < width)
		return;
	DmaSyncer sync(buffer->planes()[0].fd, DmaSyncer::SyncType::Read);
	MappedFrameBuffer mapped(buffer, MappedFrameBuffer::MapFlag::Read);
	if (!mapped.isValid() || mapped.planes().empty() || mapped.planes()[0].size() < size_t(stride) * height)
		return;
	const auto &luma = mapped.planes()[0];
	uint64_t sum = 0, level = 0, samples = 0;
	for (unsigned int y = height / 3; y < 2 * height / 3; y += 8) {
		const uint8_t *row = luma.data() + size_t(y) * stride;
		for (unsigned int x = width / 3; x + 2 < 2 * width / 3; x += 2) {
			sum += std::abs(int(row[x + 2]) - int(row[x]));
			level += row[x];
			++samples;
		}
	}
	if (!level || !samples)
		return;
	float contrast = float(double(sum) * 65536.0 / double(level));
	auto signature = caihong::FocusSceneSignature::fromLuma(luma.data(), luma.size(), width, height, stride);
	if (!signature)
		return;
	auto sceneDelta = calibratedAf_->appearanceDifference(*signature);
	bool accepted = calibratedAf_->metric(*ticket, contrast, float(*exposure) * *gain, float(level) / samples, now, &*signature);
	updateCalibratedFocusState();
	request->_d()->metadata().set(controls::draft::FocusAbsolute, imagePosition);
	request->_d()->metadata().set(controls::FocusFoM, static_cast<int32_t>(std::min<double>(contrast, std::numeric_limits<int32_t>::max())));
	request->_d()->metadata().set(controls::AfState, afState_);
	LOG(SimplePipeline, Debug) << "AF sample session=" << focusCaptureEpoch_ << " source_ns=" << *source
		<< " dac=" << imagePosition << " fom=" << contrast << " state=" << afState_ << " accepted=" << accepted
		<< " search_generation=" << calibratedAf_->searchGeneration()
		<< " broad_search=" << calibratedAf_->broadSearch()
		<< " stage=" << static_cast<int>(calibratedAf_->searchState().stage)
		<< " target=" << calibratedAf_->searchState().target
		<< " search_samples=" << calibratedAf_->searchState().accepted
		<< " scene_delta=" << sceneDelta.value_or(-1.0f);
	LOG(SimplePipeline, Debug) << "AF photometry session=" << focusCaptureEpoch_ << " source_ns=" << *source
		<< " effective_exposure=" << float(*exposure) * *gain << " mean_luma=" << float(level) / samples
		<< " comparison_exposure=" << calibratedAf_->comparisonExposure();
	/* Start a new trajectory immediately after consuming this source image;
	 * subsequent waypoints follow their deadlines independently of video FPS.
	 */
	advanceCalibratedFocus();
}
