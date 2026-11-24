/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once

#include <cstdint>
#include <limits>
#include <optional>

namespace libcamera::caihong {

/*
 * Linux sample-association adapter. Source timestamps and command completion
 * must share CLOCK_MONOTONIC. guardNs is an explicitly supplied conservative
 * capture/settling bound, not a recovered mechanical specification. Position
 * identifies the commanded DAC; it is never physical lens-position readback.
 */
class FocusFrameGate
{
public:
	enum class Result { Unarmed, WrongSession, OldFrame, BeforeMove, Waiting, Ready, Invalid };
	struct Association {
		Result result;
		uint64_t command = 0;
		int32_t commandedDac = 0;
	};

	bool beginCapture(uint64_t session)
	{
		if (!session || session == session_)
			return false;
		session_ = session;
		last_.reset();
		cancel();
		return true;
	}

	bool arm(int32_t commandedDac, uint64_t completedNs, uint64_t guardNs,
		 unsigned int waitEvaluations)
	{
		if (!session_ || commandedDac < 0 || commandedDac > 1023 ||
		    !completedNs || guardNs > std::numeric_limits<uint64_t>::max() - completedNs ||
		    waitEvaluations > 100 || command_ == std::numeric_limits<uint64_t>::max())
			return false;
		++command_;
		armed_ = Command{ commandedDac, completedNs + guardNs, waitEvaluations };
		return true;
	}

	void cancel() { armed_.reset(); }

	Association observe(uint64_t session, uint64_t sequence, uint64_t sourceNs)
	{
		if (session != session_ || !session_)
			return { Result::WrongSession };
		if (!armed_)
			return { Result::Unarmed };
		if (!sourceNs)
			return { Result::Invalid };
		if (last_ && (sequence <= last_->sequence || sourceNs <= last_->sourceNs))
			return { Result::OldFrame };
		last_ = Frame{ sequence, sourceNs };
		if (sourceNs < armed_->earliestNs)
			return { Result::BeforeMove };
		if (armed_->wait) {
			--armed_->wait;
			return { Result::Waiting };
		}
		return { Result::Ready, command_, armed_->dac };
	}

private:
	struct Frame { uint64_t sequence; uint64_t sourceNs; };
	struct Command { int32_t dac; uint64_t earliestNs; unsigned int wait; };
	uint64_t session_ = 0, command_ = 0;
	std::optional<Frame> last_;
	std::optional<Command> armed_;
};

} /* namespace libcamera::caihong */
