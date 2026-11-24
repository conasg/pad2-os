/* SPDX-License-Identifier: LGPL-2.1-or-later */
#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace libcamera::caihong {

/* Linux scene appearance adapter, independent of the sharpness metric.
 * Low-frequency spatial luma survives ordinary focus changes. Normalization
 * rejects uniform exposure scaling; it does not reconstruct OEM SAD inputs.
 */
struct FocusSceneSignature {
	static constexpr unsigned int columns = 8, rows = 6;
	std::array<float, columns * rows> cells;

	bool valid() const
	{
		float sum = 0;
		for (float v : cells) {
			if (!std::isfinite(v) || v < 0 || v > 255)
				return false;
			sum += v;
		}
		return sum > 0;
	}

	std::optional<float> difference(const FocusSceneSignature &other) const
	{
		if (!valid() || !other.valid())
			return std::nullopt;
		float a = 0, b = 0, distance = 0;
		for (size_t i = 0; i < cells.size(); ++i) { a += cells[i]; b += other.cells[i]; }
		for (size_t i = 0; i < cells.size(); ++i)
			distance += std::abs(cells[i] / a - other.cells[i] / b);
		return distance;
	}

	static std::optional<FocusSceneSignature> fromLuma(const uint8_t *data, size_t size,
		unsigned int width, unsigned int height, unsigned int stride)
	{
		if (!data || width < 80 || height < 60 || width > 16384 || height > 16384 || stride < width ||
		    size_t(height) > size / stride)
			return std::nullopt;
		FocusSceneSignature out{};
		unsigned int left = width / 10, top = height / 10;
		unsigned int areaWidth = width - 2 * left, areaHeight = height - 2 * top;
		for (unsigned int y = 0; y < rows; ++y) {
			for (unsigned int x = 0; x < columns; ++x) {
				uint64_t total = 0, count = 0;
				for (unsigned int py = top + areaHeight * y / rows;
				     py < top + areaHeight * (y + 1) / rows; py += 4)
					for (unsigned int px = left + areaWidth * x / columns;
					     px < left + areaWidth * (x + 1) / columns; px += 4) {
						total += data[size_t(py) * stride + px];
						++count;
					}
				out.cells[y * columns + x] = float(total) / count;
			}
		}
		return out.valid() ? std::optional<FocusSceneSignature>(out) : std::nullopt;
	}
};
} /* namespace libcamera::caihong */
