/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include "caihong_af_native_metadata.h"
#include "caihong_af_native_caf_grid_parser.h"
#include "caihong_af_native_baf_snapshot.h"
#include "caihong_af_native_raw_statistics.h"
namespace libcamera::caihong {
/* Compose the separately qualified original parser, owned BF descriptor and
 * raw metric preparation. Only QCAF v1's fixed original video4x3 configuration
 * is supported; encoded LUT dimensions below come from the recorded DMI.
 * No ROI selection, refocus/lens policy or Android request-token inference.
 */
struct NativeCafMeasurement {
	using Metric=NativeRawStatistics;
	struct Selection {
		bool dense;
		int32_t count;
		std::span<const int32_t> indices;
	};
	struct Result {
		uint64_t session,epoch,statistics,observedSourceNs,completedNs;
		uint32_t hardwareSource,normalizedSource,missedContexts;
		NativeBafSnapshot snapshot;
		Metric::Result metric;
	};
	static std::optional<Result> evaluate(const NativeCafMetadataJoiner::Bound &b,
	                                     uint64_t statisticsToken,uint64_t currentAFToken,
	                                     const Metric::Configuration &c,const Selection &selection) {
		const auto&p=b.packet;
		if(!b.session||!p.epoch||!p.statistics||!p.sof||!p.sourceNs||p.dropped||
		   p.sourceSequence!=b.source.hardware||p.sourceNs>b.source.eventNs||
		   b.source.eventNs>=p.completedNs)return {};
		NativeCafGridParser::State parsed{};parsed.columns=4;
		constexpr std::array<uint32_t,4>widths={415,415,415,415};
		constexpr std::array<uint32_t,3>heights={309,309,309};
		if(!NativeCafGridParser::parse(parsed,p.words,4,3,widths,heights)||parsed.regions!=12)return {};
		NativeBafSnapshot::View view{parsed.regions,0,statisticsToken,{},{}};
		for(size_t k=0;k<3;++k){view.wide[k]=parsed.channels[k].sum;view.wide[k+3]=parsed.channels[k].sharpness;view.counts[k]=parsed.channels[k].count;}
		NativeBafSnapshot snapshot;if(!snapshot.update(view))return {};
		std::array<std::array<Metric::Cell,12>,3>cells{};
		std::array<std::span<const Metric::Cell>,3>channels{};
		for(size_t k=0;k<3;++k){
			for(size_t i=0;i<12;++i)cells[k][i]={snapshot.arrays.wide[k][i],snapshot.arrays.wide[k+3][i],snapshot.arrays.counts[k][i]};
			channels[k]=cells[k];
		}
		auto metric=selection.dense?Metric::dense(12,snapshot.association==currentAFToken,channels,c):
		             Metric::sparse(12,selection.count,selection.indices,channels,c);
		if(!metric)return {};
		return Result{b.session,p.epoch,p.statistics,p.sourceNs,p.completedNs,
		              b.source.hardware,b.source.normalized,b.missedContexts,snapshot,*metric};
	}
};
} // namespace libcamera::caihong
