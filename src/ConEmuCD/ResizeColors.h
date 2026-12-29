#pragma once

#include "../common/ConsoleAnnotation.h"
#include "../common/MArray.h"

// Conhost may discard trailing spaces on reflow and extend the last glyph's
// colors to the right edge. Keep the visible rows, not the scrollback history.
class ResizeColorSnapshot final
{
public:
	static constexpr int MaxCells = 256 * 1024;

	static int Height(const CONSOLE_SCREEN_BUFFER_INFO& info)
	{
		return info.srWindow.Bottom - info.srWindow.Top + 1;
	}

	static int CellCount(const CONSOLE_SCREEN_BUFFER_INFO& info)
	{
		return info.dwSize.X * Height(info);
	}

	void Capture(HANDLE output, const CONSOLE_SCREEN_BUFFER_INFO& info, AnnotationHeader* colors = nullptr)
	{
		before_ = info;
		// ExtGetBufferInfo anchors the annotation grid at the buffer bottom.
		if (colors && info.srWindow.Left == 0 && info.srWindow.Right == info.dwSize.X - 1
			&& info.srWindow.Bottom == info.dwSize.Y - 1
			&& colors->struct_size == sizeof(AnnotationHeader)
			&& colors->bufferSize >= CellCount(info) && !colors->locked)
		{
			colors_ = colors;
			counter_ = colors->flushCounter;
		}
		Read(output, before_, oldCells_);
	}

	void Restore(HANDLE output, COORD requested)
	{
		CONSOLE_SCREEN_BUFFER_INFO after = {};
		if (oldCells_.empty() || !GetConsoleScreenBufferInfo(output, &after)
			|| after.dwSize.X != requested.X || Height(after) != requested.Y)
			return;

		MArray<CHAR_INFO> current;
		if (!Read(output, after, current))
			return;

		const int oldWidth = before_.dwSize.X, width = after.dwSize.X;
		const int overlap = std::min(oldWidth, width);
		const int count = CellCount(after);
		MArray<WORD> attributes;
		if (!attributes.resize(width))
			return;

		// Build the new row layout off-map. Never publish over an intervening
		// Hook update, or interpret cells outside the mapped part of the buffer.
		MArray<AnnotationInfo> resized;
		const bool remap = colors_ && after.srWindow.Left == 0 && after.srWindow.Right == width - 1
			&& after.srWindow.Bottom == after.dwSize.Y - 1
			&& colors_->bufferSize >= count && !colors_->locked
			&& colors_->flushCounter == counter_ && resized.resize(count);
		auto* const src = remap ? reinterpret_cast<AnnotationInfo*>(colors_ + 1) : nullptr;

		// A resize may move the viewport or scroll text above the prompt.
		const int shift = after.dwCursorPosition.Y - before_.dwCursorPosition.Y;
		for (int y = 0; y < Height(after); ++y)
		{
			const int bufferY = after.srWindow.Top + y;
			const int oldY = bufferY - shift - before_.srWindow.Top;
			if (oldY < 0 || oldY >= Height(before_))
				continue;
			const auto* oldRow = &oldCells_[oldY * oldWidth];
			const auto* row = &current[y * width];
			const int end = TextEnd(row, width);
			if (end != TextEnd(oldRow, oldWidth) || memcmp(row, oldRow, end * sizeof(CHAR_INFO)) != 0)
				continue; // text wrapped, changed or was repainted

			if (remap)
				memcpy(&resized[y * width], src + oldY * oldWidth, overlap * sizeof(AnnotationInfo));

			if (!end || end >= overlap)
				continue;
			// Inverse and underline survive in the high byte even when
			// both palette indices are identical to the default text.
			constexpr WORD styleMask = 0x00FF | COMMON_LVB_REVERSE_VIDEO | COMMON_LVB_UNDERSCORE;
			const int lastStyle = row[end - 1].Attributes & styleMask;
			int first = width, last = -1;
			for (int x = end; x < width; ++x)
			{
				// Only repair a uniform fill. Keep wide-cell and grid flags.
				if ((row[x].Attributes & styleMask) != lastStyle)
				{
					last = -1;
					break;
				}
				const WORD saved = oldRow[std::min(x, oldWidth - 1)].Attributes;
				attributes[x] = static_cast<WORD>((row[x].Attributes & ~styleMask) | (saved & styleMask));
				if (attributes[x] != row[x].Attributes)
				{
					first = std::min(first, x);
					last = x;
				}
			}
			if (last >= first)
			{
				const COORD pos = {static_cast<SHORT>(first), static_cast<SHORT>(bufferY)};
				DWORD written = 0;
				WriteConsoleOutputAttribute(output, &attributes[first], last - first + 1, pos, &written);
			}
		}

		if (remap && memcmp(src, &resized[0], count * sizeof(AnnotationInfo)) != 0
			&& !colors_->locked && colors_->flushCounter == counter_)
		{
			colors_->locked = TRUE;
			memcpy(src, &resized[0], count * sizeof(AnnotationInfo));
			++colors_->flushCounter;
			colors_->locked = FALSE;
		}
	}

private:
	static int TextEnd(const CHAR_INFO* row, int width)
	{
		while (width > 0 && row[width - 1].Char.UnicodeChar == L' ')
			--width;
		return width;
	}

	static bool Read(HANDLE output, const CONSOLE_SCREEN_BUFFER_INFO& info, MArray<CHAR_INFO>& cells)
	{
		const int count = CellCount(info);
		if (count <= 0 || count > MaxCells || !cells.resize(count))
			return false;
		const COORD size = {info.dwSize.X, static_cast<SHORT>(Height(info))};
		const SMALL_RECT area = {0, info.srWindow.Top, static_cast<SHORT>(size.X - 1), info.srWindow.Bottom};
		SMALL_RECT read = area;
		if (ReadConsoleOutputW(output, &cells[0], size, COORD{}, &read)
			&& memcmp(&area, &read, sizeof(area)) == 0)
			return true;
		cells.clear();
		return false;
	}

	CONSOLE_SCREEN_BUFFER_INFO before_{};
	MArray<CHAR_INFO> oldCells_;
	AnnotationHeader* colors_ = nullptr;
	unsigned counter_ = 0;
};
