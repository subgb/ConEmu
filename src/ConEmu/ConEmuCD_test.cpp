
/*
Copyright (c) 2009-present Maximus5
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:
1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.
2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.
3. The name of the authors may not be used to endorse or promote products
   derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ''AS IS'' AND ANY EXPRESS OR
IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES
OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY DIRECT, INDIRECT,
INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT
NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
*/

#define HIDE_USE_EXCEPTION_INFO
#define SHOWDEBUGSTR

#include <thread>

#include "../common/defines.h"
#include "../common/CmdLine.h"
#include "../common/ConEmuCheck.h"
#include "../common/WConsole.h"
#include "../common/MHandle.h"
#include "../common/MModule.h"
#include "../common/MToolHelp.h"
#include "../ConEmuCD/ExitCodes.h"
#include "../ConEmuCD/ExportedFunctions.h"
#include "../ConEmuCD/ResizeColors.h"

#include "../UnitTests/gtest.h"


class OutputWasRedirected final : public std::runtime_error
{
public:
	using std::runtime_error::runtime_error;
};

struct ConsoleOutputCapture
{
	ConsoleOutputCapture(bool change = false)
	{
		hPrevOut = GetStdHandle(STD_OUTPUT_HANDLE);
		hPrevErr = GetStdHandle(STD_ERROR_HANDLE);
		hBuffer = CreateConsoleScreenBuffer(GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
			nullptr, CONSOLE_TEXTMODE_BUFFER, nullptr);
		if (!hBuffer || hBuffer == INVALID_HANDLE_VALUE)
			throw std::runtime_error("CreateConsoleScreenBuffer, error=" + std::to_string(GetLastError()));
		SetConsoleScreenBufferSize(hBuffer, COORD{ 80, 25 });
		SetConsoleCursorPosition(hBuffer, COORD{ 0, 0 });
		//if (change)
		//{
		//	hPrevBuffer = CreateFileW(L"CONOUT$", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
		//		nullptr, OPEN_EXISTING, 0, nullptr);
		//	changed = SetConsoleActiveScreenBuffer(hBuffer);
		//}
		SetStdHandle(STD_OUTPUT_HANDLE, hBuffer);
		SetStdHandle(STD_ERROR_HANDLE, hBuffer);
	}

	~ConsoleOutputCapture()
	{
		//if (hPrevBuffer && hPrevBuffer != INVALID_HANDLE_VALUE)
		//	SetConsoleActiveScreenBuffer(hPrevBuffer);
		SetStdHandle(STD_OUTPUT_HANDLE, hPrevOut);
		SetStdHandle(STD_ERROR_HANDLE, hPrevErr);
		CloseHandle(hBuffer);
	}

	std::wstring GetTopString() const
	{
		std::wstring result;
		result.resize(80);
		DWORD readChars = 0;
		if (!ReadConsoleOutputCharacterW(hBuffer, &(result[0]), 80, COORD{ 0, 0 }, &readChars))
		{
			OutputDebugStringW(L"GetTopString is empty\n");
			return {};
		}
		result.resize(readChars);
		const auto pos = result.find_last_not_of(L' ');
		if (pos == std::string::npos)
		{
			OutputDebugStringW(L"GetTopString is empty\n");
			return {};
		}
		result.resize(pos + 1);
		OutputDebugStringW((L"GetTopString=`" + result + L"`\n").c_str());
		return result;
	}

	static std::wstring GetPrevString()
	{
		// ReSharper disable once CppLocalVariableMayBeConst
		HANDLE hStdOut = GetStdHandle(STD_OUTPUT_HANDLE);
		CONSOLE_SCREEN_BUFFER_INFO csbi{};
		if (!GetConsoleScreenBufferInfo(hStdOut, &csbi))
		{
			throw OutputWasRedirected("GetConsoleScreenBufferInfo failed, error=" + std::to_string(GetLastError()));
		}
		if (csbi.dwCursorPosition.Y <= 0 || csbi.dwCursorPosition.X != 0)
		{
			throw std::runtime_error("Unexpected cursor position={" + std::to_string(csbi.dwCursorPosition.X) + "," + std::to_string(csbi.dwCursorPosition.Y) + "}");
		}
		std::wstring result;
		result.resize(80);
		DWORD readChars = 0;
		if (!ReadConsoleOutputCharacterW(hStdOut, &(result[0]), 80, COORD{ 0, csbi.dwCursorPosition.Y - 1}, &readChars))
		{
			OutputDebugStringW(L"GetPrevString is empty\n");
			return {};
		}
		result.resize(readChars);
		const auto pos = result.find_last_not_of(L' ');
		if (pos == std::string::npos)
		{
			OutputDebugStringW(L"GetPrevString is empty\n");
			return {};
		}
		result.resize(pos + 1);
		OutputDebugStringW((L"GetPrevString=`" + result + L"`\n").c_str());
		return result;
	}

	ConsoleOutputCapture(const ConsoleOutputCapture&) = delete;
	ConsoleOutputCapture(ConsoleOutputCapture&&) = delete;
	ConsoleOutputCapture& operator=(const ConsoleOutputCapture&) = delete;
	ConsoleOutputCapture& operator=(ConsoleOutputCapture&&) = delete;

private:
	HANDLE hBuffer = nullptr;
	//HANDLE hPrevBuffer = nullptr;
	HANDLE hPrevOut = nullptr;
	HANDLE hPrevErr = nullptr;
	//bool changed = false;
};


// Use a private screen buffer. Do not resize or recolor the user's terminal.
class ResizeColors : public testing::Test
{
protected:
	ConsoleOutputCapture capture;
	HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
	struct
	{
		AnnotationHeader header{sizeof(AnnotationHeader), 80 * 16, 0, 1};
		AnnotationInfo cells[80 * 16]{};
	} map;

	void Resize(SHORT width, SHORT height = 16)
	{
		SMALL_RECT initialRect{0, 0, 59, 11};
		ASSERT_TRUE(SetConsoleWindowInfo(out, TRUE, &initialRect));
		ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{width, height}));
		SMALL_RECT full{0, 0, static_cast<SHORT>(width - 1), static_cast<SHORT>(height - 1)};
		ASSERT_TRUE(SetConsoleWindowInfo(out, TRUE, &full));
	}

	void Write(SHORT x, SHORT y, WORD attr, const wchar_t* text)
	{
		ASSERT_TRUE(SetConsoleCursorPosition(out, COORD{x, y}));
		ASSERT_TRUE(SetConsoleTextAttribute(out, attr));
		DWORD written = 0;
		ASSERT_TRUE(WriteConsoleW(out, text, static_cast<DWORD>(wcslen(text)), &written, nullptr));
	}

	void SetUp() override
	{
		Resize(80);
		DWORD filled = 0;
		ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x07, 80 * 16, COORD{}, &filled));
		Write(2, 1, 0x70, L"|12345678        |");
		Write(2, 2, 0x70, L"|\u4e2d\u6587\u6d4b\u8bd5        |");
		Write(0, 3, 0x07, L"12345678");
		Write(8, 3, 0x17, L"    ");
		Write(0, 4, 0x07, L"prompt ");
		for (int x = 8; x < 12; ++x)
		{
			auto& cell = map.cells[3 * 80 + x];
			cell.bk_valid = TRUE;
			cell.bk_color = RGB(40, 120, 200);
		}
	}

	void Save(ResizeColorSnapshot& snapshot)
	{
		CONSOLE_SCREEN_BUFFER_INFO info = {};
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		snapshot.Capture(out, info, &map.header);
	}

	WORD Color(SHORT x, SHORT y)
	{
		WORD attr = 0;
		DWORD read = 0;
		EXPECT_TRUE(ReadConsoleOutputAttribute(out, &attr, 1, COORD{x, y}, &read));
		EXPECT_EQ(1u, read);
		return LOBYTE(attr);
	}
};

TEST_F(ResizeColors, ShrinkGrowAndChangeHeight)
{
	const COORD sizes[] = {{64, 16}, {80, 16}, {80, 14}, {80, 16}};
	for (const auto size : sizes)
	{
		ResizeColorSnapshot snapshot;
		Save(snapshot);
		Resize(size.X, size.Y);
		snapshot.Restore(out, size);
		for (SHORT y = 1; y <= 2; ++y)
		{
			EXPECT_EQ(0x70, Color(2, y));
			EXPECT_EQ(0x07, Color(20, y));
			EXPECT_EQ(0x07, Color(size.X - 1, y));
		}
		for (SHORT x = 7; x <= 12; ++x)
		{
			const bool blue = x >= 8 && x < 12;
			EXPECT_EQ(blue ? 0x17 : 0x07, Color(x, 3));
			const auto& cell = map.cells[3 * size.X + x];
			EXPECT_EQ(blue, cell.bk_valid != 0);
			if (blue)
				EXPECT_EQ(RGB(40, 120, 200), static_cast<DWORD>(cell.bk_color));
		}
		EXPECT_EQ(0x07, Color(size.X - 1, 3));
	}
}

TEST_F(ResizeColors, ScrollbackAndTrailingSpaces)
{
	// ConEmu's normal scrollback mode need not have a visible annotation
	// grid. Reproduce both conhost fills even on versions that preserve them.
	ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{120, 1000}));
	Write(2, 1, 0x70, L"|12345678        |");
	Write(20, 1, 0x07, L" ");
	Write(8, 3, 0x17, L"    ");
	Write(0, 4, 0x07, L"prompt ");
	DWORD written = 0;
	ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x07, 100, COORD{20, 1}, &written));
	ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x07, 108, COORD{12, 3}, &written));
	const SHORT widths[] = {96, 150};
	for (const SHORT width : widths)
	{
		ResizeColorSnapshot snapshot;
		CONSOLE_SCREEN_BUFFER_INFO info = {};
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		ASSERT_LT(info.srWindow.Bottom, info.dwSize.Y - 1);
		snapshot.Capture(out, info);
		ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{width, 1000}));
		ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x70, width - 20, COORD{20, 1}, &written));
		ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x07, width - 8, COORD{8, 3}, &written));
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		snapshot.Restore(out, COORD{width, static_cast<SHORT>(ResizeColorSnapshot::Height(info))});
		for (SHORT x = 0; x < width; ++x)
		{
			EXPECT_EQ(x >= 2 && x < 20 ? 0x70 : 0x07, Color(x, 1));
			EXPECT_EQ(x >= 8 && x < 12 ? 0x17 : 0x07, Color(x, 3));
		}
		CONSOLE_SCREEN_BUFFER_INFO updated = {};
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &updated));
		EXPECT_EQ(info.dwCursorPosition.X, updated.dwCursorPosition.X);
		EXPECT_EQ(info.dwCursorPosition.Y, updated.dwCursorPosition.Y);
	}
}

TEST_F(ResizeColors, ReverseVideoAfterDelete)
{
	// SGR 7 leaves a high-bit flag on '<', not a different palette index.
	ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{150, 1000}));
	constexpr WORD reverse = 0x07 | COMMON_LVB_REVERSE_VIDEO;
	constexpr WORD underline = 0x07 | COMMON_LVB_UNDERSCORE;
	if (SetConsoleMode(out, ENABLE_PROCESSED_OUTPUT | ENABLE_WRAP_AT_EOL_OUTPUT | ENABLE_VIRTUAL_TERMINAL_PROCESSING))
	{
		Write(0, 5, 0x07, L"\x1b[0mA\x1b[7m<\x1b[0m\x1b[120P\x1b[0m\r\n"
			L"B\x1b[7m<\x1b[0mX\b\x1b[120P\x1b[0m\r\n");
	}
	else
	{
		// Same post-DCH cells on older systems without native VT output.
		Write(0, 5, 0x07, L"A");
		Write(1, 5, reverse, L"<");
		Write(0, 6, 0x07, L"B");
		Write(1, 6, reverse, L"<");
	}
	Write(0, 7, 0x07, L"C");
	Write(1, 7, underline, L"<");
	Write(6, 7, reverse, L"   ");
	Write(0, 8, 0x07, L"prompt ");
	const SHORT widths[] = {96, 170, 150};
	for (const SHORT width : widths)
	{
		CONSOLE_SCREEN_BUFFER_INFO info = {};
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		ResizeColorSnapshot snapshot;
		snapshot.Capture(out, info);
		ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{width, 1000}));
		// Force conhost's fill even on systems where reflow kept the attributes.
		DWORD n = 0;
		for (SHORT y = 5; y <= 7; ++y)
			ASSERT_TRUE(FillConsoleOutputAttribute(out, y == 7 ? underline : reverse, width - 2, COORD{2, y}, &n));

		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		snapshot.Restore(out, COORD{width, static_cast<SHORT>(ResizeColorSnapshot::Height(info))});
		for (SHORT y = 5; y <= 7; ++y)
		{
			WORD attrs[170] = {};
			ASSERT_TRUE(ReadConsoleOutputAttribute(out, attrs, width, COORD{0, y}, &n));
			ASSERT_EQ(static_cast<DWORD>(width), n);
			EXPECT_EQ(y == 7 ? underline : reverse, attrs[1]);
			for (int x = 2; x < width; ++x)
				ASSERT_EQ(y == 7 && x >= 6 && x < 9 ? reverse : 0x07, attrs[x]) << "row=" << y << " x=" << x;
		}
	}
}

TEST_F(ResizeColors, RepeatedOutputAcrossWrap)
{
	// Two identical commands. Only the second result moves with the cursor.
	ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{150, 1000}));
	constexpr WORD reverse = 0x07 | COMMON_LVB_REVERSE_VIDEO;
	const wchar_t command[] = LR"(root@kr4:~# printf '\033[0mA\033[7m<\033[0m\033[120P\033[0m\r\nB\033[7m<\033[0mX\b\033[120P\033[0m\r\n')";
	for (SHORT y = 5; y <= 8; y += 3)
	{
		Write(0, y, 0x07, command);
		Write(0, y + 1, 0x07, L"A");
		Write(1, y + 1, reverse, L"<");
		Write(0, y + 2, 0x07, L"B");
		Write(1, y + 2, reverse, L"<");
	}
	Write(0, 11, 0x07, L"root@kr4:~# ");

	// Test a large jump and single-column steps across the exact wrap.
	const SHORT widths[] = {98, 150, 104, 103, 102, 103, 104};
	for (const SHORT width : widths)
	{
		SCOPED_TRACE(width);
		CONSOLE_SCREEN_BUFFER_INFO info = {};
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		ResizeColorSnapshot snapshot;
		snapshot.Capture(out, info);
		ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{width, 1000}));
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		// Older hosts may leave both commands on a single row.
		const int stride = (info.dwCursorPosition.Y - 5) / 2;
		ASSERT_TRUE(stride == 3 || stride == 4);
		snapshot.Restore(out, COORD{width, static_cast<SHORT>(ResizeColorSnapshot::Height(info))});
		for (int group = 1; group <= 2; ++group)
		{
			for (int i = 0; i < 2; ++i)
			{
				const SHORT y = static_cast<SHORT>(5 + group * stride - 2 + i);
				WORD attrs[150] = {};
				DWORD n = 0;
				ASSERT_TRUE(ReadConsoleOutputAttribute(out, attrs, width, COORD{0, y}, &n));
				ASSERT_EQ(static_cast<DWORD>(width), n);
				EXPECT_EQ(reverse, attrs[1]);
				for (int x = 2; x < width; ++x)
					ASSERT_EQ(0x07, attrs[x]) << "group=" << group << " row=" << y << " x=" << x;
			}
		}
	}
}

TEST_F(ResizeColors, WrappedLineBackground)
{
	// The same 98 cells with no padding, four colored spaces or a full
	// background to the margin. Conhost can turn all three into a solid fill.
	const wchar_t line[] = L"12345678,12345678,12345678,12345678,12345678,12345678,12345678,12345678,12345678,12345678,12345678";
	constexpr int length = _countof(line) - 1;
	ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{150, 1000}));
	DWORD n = 0;
	ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x07, 150 * 3, COORD{0, 5}, &n));
	for (SHORT y = 5; y < 8; ++y)
		Write(0, y, 0x70, line);
	ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x70, 4, COORD{length, 6}, &n));
	ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x70, 150 - length, COORD{length, 7}, &n));
	Write(0, 8, 0x07, L"prompt ");

	const SHORT widths[] = {84, 83, 84, 150};
	for (const SHORT width : widths)
	{
		SCOPED_TRACE(width);
		CONSOLE_SCREEN_BUFFER_INFO info = {};
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		ResizeColorSnapshot snapshot;
		snapshot.Capture(out, info);
		ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{width, 1000}));
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		if (width < length && info.dwCursorPosition.Y == 8)
			return; // host does not reflow
		const int rows = width < length ? 2 : 1;
		ASSERT_EQ(5 + 3 * rows, info.dwCursorPosition.Y);
		snapshot.Restore(out, COORD{width, static_cast<SHORT>(ResizeColorSnapshot::Height(info))});
		const int end = length % width;
		const int limits[] = {end, end + 4, width};
		for (int i = 0; i < 3; ++i)
		{
			const SHORT y = static_cast<SHORT>(5 + (i + 1) * rows - 1);
			WORD attrs[150] = {};
			ASSERT_TRUE(ReadConsoleOutputAttribute(out, attrs, width, COORD{0, y}, &n));
			ASSERT_EQ(static_cast<DWORD>(width), n);
			for (int x = 0; x < width; ++x)
				ASSERT_EQ(x < limits[i] ? 0x70 : 0x07, attrs[x]) << "row=" << y << " x=" << x;
		}
	}
}

TEST_F(ResizeColors, ExactWrapBackground)
{
	// A line exactly as wide as the buffer can have an empty continuation.
	// Crossing that boundary must not paint the blank row or the next tail.
	ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{150, 1000}));
	Write(0, 5, 0x70, std::wstring(98, L'X').c_str());
	Write(0, 6, 0x07, L"prompt ");
	const SHORT widths[] = {99, 98, 97, 84, 98, 99, 150};
	for (const SHORT width : widths)
	{
		SCOPED_TRACE(width);
		CONSOLE_SCREEN_BUFFER_INFO info = {};
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		ResizeColorSnapshot snapshot;
		snapshot.Capture(out, info);
		ASSERT_TRUE(SetConsoleScreenBufferSize(out, COORD{width, 1000}));
		ASSERT_TRUE(GetConsoleScreenBufferInfo(out, &info));
		snapshot.Restore(out, COORD{width, static_cast<SHORT>(ResizeColorSnapshot::Height(info))});
		if (width < 98 && info.dwCursorPosition.Y == 6)
			return; // host does not reflow
		const SHORT y = info.dwCursorPosition.Y - 1;
		const int end = 98 - (y - 5) * width;
		for (SHORT x = 0; x < width; ++x)
			ASSERT_EQ(x < end ? 0x70 : 0x07, Color(x, y)) << "row=" << y << " x=" << x;
	}
}

TEST_F(ResizeColors, PreserveWrappedRepaint)
{
	// Model the two layouts directly, independent of the host's reflow mode.
	DWORD n = 0;
	for (SHORT y = 5; y <= 8; ++y)
	{
		ASSERT_TRUE(FillConsoleOutputCharacterW(out, L'X', 72, COORD{0, y}, &n));
		ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x70, 72, COORD{0, y}, &n));
	}
	Write(72, 7, 0x70, L"    ");
	Write(0, 9, 0x07, L"prompt ");
	ResizeColorSnapshot snapshot;
	Save(snapshot);
	Resize(64);
	for (SHORT y = 5; y <= 11; y += 2)
	{
		ASSERT_TRUE(FillConsoleOutputCharacterW(out, L'X', 72, COORD{0, y}, &n));
		ASSERT_TRUE(FillConsoleOutputCharacterW(out, L' ', 56, COORD{8, static_cast<SHORT>(y + 1)}, &n));
		ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x70, 128, COORD{0, y}, &n));
	}
	// Changed prefix, partial repaint, correct native tail and a real spill.
	ASSERT_TRUE(FillConsoleOutputAttribute(out, 0x07, 52, COORD{12, 10}, &n));
	Write(23, 8, 0x17, L" ");
	Write(0, 5, 0x70, L"Y");
	Write(0, 13, 0x07, L"prompt ");
	snapshot.Restore(out, COORD{64, 16});
	for (SHORT x = 0; x < 64; ++x)
	{
		EXPECT_EQ(0x70, Color(x, 6));
		EXPECT_EQ(x == 23 ? 0x17 : 0x70, Color(x, 8));
		EXPECT_EQ(x < 12 ? 0x70 : 0x07, Color(x, 10));
		EXPECT_EQ(x < 8 ? 0x70 : 0x07, Color(x, 12));
	}
}

TEST_F(ResizeColors, PreserveConcurrentRepaint)
{
	ResizeColorSnapshot snapshot;
	Save(snapshot);
	Resize(64);
	Write(0, 1, 0x27, L"changed row");
	Write(15, 3, 0x47, L"   ");
	++map.header.flushCounter;
	map.cells[3 * 64 + 8].bk_color = RGB(8, 9, 10);
	snapshot.Restore(out, COORD{64, 16});
	EXPECT_EQ(0x27, Color(3, 1));
	EXPECT_EQ(0x47, Color(16, 3));
	EXPECT_EQ(2u, map.header.flushCounter);
	EXPECT_EQ(RGB(8, 9, 10), static_cast<DWORD>(map.cells[3 * 64 + 8].bk_color));
}

TEST_F(ResizeColors, LockedAnnotationGrid)
{
	ResizeColorSnapshot snapshot;
	Save(snapshot);
	Resize(64);
	map.header.locked = TRUE;
	snapshot.Restore(out, COORD{64, 16});
	EXPECT_EQ(TRUE, map.header.locked);
	EXPECT_EQ(1u, map.header.flushCounter);
	EXPECT_EQ(0x17, Color(9, 3));
	EXPECT_EQ(0x07, Color(20, 1));
}

class ServerDllTest : public testing::Test
{
protected:
	// ReSharper disable once CppInconsistentNaming
	MModule ConEmuCD;
	wchar_t szConEmuCD[MAX_PATH] = L"";
	wchar_t szResult[64] = L"";
	HWND hCurrentConEmu = nullptr;
	HWND hTopConEmu = nullptr;
	HWND hByConEmuHWND = nullptr;

public:
	void SetUp() override
	{
		ConEmuCD = LoadServerDll();
		EXPECT_NE(nullptr, wcsstr(szConEmuCD, ConEmuCD_DLL_3264));
		if (!ConEmuCD.IsValid())
		{
			FAIL() << L"Failed to load " << ConEmuCD_DLL_3264;
		}
		// ReSharper disable once CppLocalVariableMayBeConst
		HMODULE hConEmuCD = GetModuleHandle(ConEmuCD_DLL_3264);
		EXPECT_NE(nullptr, hConEmuCD);
		EXPECT_EQ(hConEmuCD, static_cast<HMODULE>(ConEmuCD));

		// ReSharper disable once CppLocalVariableMayBeConst
		hCurrentConEmu = GetCurrentConEmuRoot();
		// ReSharper disable once CppLocalVariableMayBeConst
		hTopConEmu = FindTopConEmu();
		cdbg() << "Test started " << (hCurrentConEmu ? "inside" : "outside") << " of ConEmu"
			<< ((hTopConEmu && hTopConEmu == hCurrentConEmu) ? ", this is top instance" : "")
			<< ((hTopConEmu && hTopConEmu != hCurrentConEmu) ? ", other ConEmu exists" : "")
			<< (!hTopConEmu ? ", other ConEmu doesn't exist" : "")
			<< std::endl;
		hByConEmuHWND = hCurrentConEmu ? hCurrentConEmu : hTopConEmu;
	}

	void TearDown() override
	{
		ConEmuCD.Free();
		// ReSharper disable once CppLocalVariableMayBeConst
		HMODULE hConEmuCD = GetModuleHandle(ConEmuCD_DLL_3264);
		EXPECT_EQ(nullptr, hConEmuCD);
	}

protected:
	LPCWSTR GetEnvVar()
	{
		const auto rc = GetEnvironmentVariable(CEGUIMACRORETENVVAR, szResult, LODWORD(std::size(szResult)));
		if (rc == 0 && ::GetLastError() == ERROR_ENVVAR_NOT_FOUND)
			return nullptr;
		return szResult;
	}

	MModule LoadServerDll()
	{
		if (!GetModuleFileName(nullptr, szConEmuCD, LODWORD(std::size(szConEmuCD))))
			return {};
		auto* slash = const_cast<wchar_t*>(PointToName(szConEmuCD));
		if (!slash)
			return {};
		wcscpy_s(slash, std::size(szConEmuCD) - (slash - szConEmuCD), L"\\ConEmu\\" ConEmuCD_DLL_3264);
		return MModule(szConEmuCD);
	}

	static HWND GetRealConsoleWindow()
	{
		const MModule ConEmuHk(GetModuleHandle(ConEmuHk_DLL_3264));
		if (ConEmuHk.IsValid())
		{
			HWND(WINAPI * getConsoleWindow)() = nullptr;
			EXPECT_TRUE(ConEmuHk.GetProcAddress("GetRealConsoleWindow", getConsoleWindow));
			if (getConsoleWindow)
			{
				wcdbg() << L"Calling GetRealConsoleWindow from " << ConEmuHk_DLL_3264 << std::endl;
				return getConsoleWindow();
			}
		}
		wcdbg() << L"Calling GetConsoleWindow from WinAPI" << std::endl;
		return GetConsoleWindow();
	}

	static HWND GetCurrentConEmuRoot()
	{
		CESERVER_CONSOLE_MAPPING_HDR srvMap{};
		if (!LoadSrvMapping(GetRealConsoleWindow(), srvMap))
			return nullptr;
		if (!srvMap.hConEmuWndDc || !IsWindow(srvMap.hConEmuWndDc))
			return nullptr;
		return srvMap.hConEmuRoot;
	}

	static BOOL CALLBACK FindTopGui(HWND hWnd, LPARAM lParam)
	{
		HWND* pResult = reinterpret_cast<HWND*>(lParam);
		wchar_t szClass[MAX_PATH];
		if (GetClassName(hWnd, szClass, countof(szClass)) < 1)
			return TRUE; // continue search

		const bool bConClass = IsConsoleClass(szClass);
		if (bConClass)
			return TRUE; // continue search

		const bool bGuiClass = (lstrcmp(szClass, VirtualConsoleClassMain) == 0);
		if (!bGuiClass && !bConClass)
			return TRUE; // continue search

		*pResult = hWnd;
		return FALSE; // Found! stop search
	}

	static HWND FindTopConEmu()
	{
		HWND hConEmu = nullptr;
		EnumWindows(FindTopGui, reinterpret_cast<LPARAM>(&hConEmu));
		return hConEmu;
	}

};

TEST_F(ServerDllTest, RunGuiMacro_CMD_NoPrint)
{
	const ConsoleOutputCapture capture;

	ConsoleMain3_t consoleMain3 = nullptr;
	EXPECT_TRUE(ConEmuCD.GetProcAddress(FN_CONEMUCD_CONSOLE_MAIN_3_NAME, consoleMain3));
	if (!consoleMain3)
	{
		return; // nothing to check more, test failed
	}

	{
		SetEnvironmentVariable(CEGUIMACRORETENVVAR, nullptr);

		const auto macroRc = consoleMain3(ConsoleMainMode::GuiMacro, L"-GuiMacro IsConEmu");
		if (!hCurrentConEmu)
		{
			EXPECT_EQ(CERR_GUIMACRO_FAILED, macroRc) << "isConEmu==false";
			EXPECT_EQ(nullptr, GetEnvVar()) << "isConEmu==false";
		}
		else
		{
			EXPECT_EQ(0, macroRc) << "isConEmu==true";
			EXPECT_TRUE(capture.GetTopString().empty());
			EXPECT_STREQ(L"Yes", GetEnvVar()) << "isConEmu==true";
		}
	}

	// ReSharper disable once CppLocalVariableMayBeConst
	if (hByConEmuHWND)
	{
		SetEnvironmentVariable(CEGUIMACRORETENVVAR, nullptr);

		wchar_t command[64] = L"";
		swprintf_s(command, L"-GuiMacro:x%p IsConEmu", hByConEmuHWND);

		const auto macroRc = consoleMain3(ConsoleMainMode::GuiMacro, command);
		EXPECT_EQ(0, macroRc) << "hByConEmuHWND!=nullptr";
		EXPECT_TRUE(capture.GetTopString().empty());
		EXPECT_STREQ(L"Yes", GetEnvVar()) << "hByConEmuHWND!=nullptr";
	}
}

TEST_F(ServerDllTest, RunGuiMacro_CMD_Print)
{
	const ConsoleOutputCapture capture;

	ConsoleMain3_t consoleMain3 = nullptr;
	EXPECT_TRUE(ConEmuCD.GetProcAddress(FN_CONEMUCD_CONSOLE_MAIN_3_NAME, consoleMain3));
	if (!consoleMain3)
	{
		return; // nothing to check more, test failed
	}

	if (hByConEmuHWND)
	{
		SetEnvironmentVariable(CEGUIMACRORETENVVAR, nullptr);

		wchar_t command[64] = L"";
		swprintf_s(command, L"-GuiMacro:x%p IsConEmu", hByConEmuHWND);

		const auto macroRc = consoleMain3(ConsoleMainMode::Normal, command);
		EXPECT_EQ(0, macroRc) << "hByConEmuHWND!=nullptr";
		EXPECT_EQ(std::wstring(L"Yes"), capture.GetTopString()) << "should print to console";
		EXPECT_STREQ(L"Yes", GetEnvVar()) << "hByConEmuHWND!=nullptr";
	}
}

TEST_F(ServerDllTest, RunGuiMacro_API)
{
	const ConsoleOutputCapture capture;

	GuiMacro_t guiMacro = nullptr;
	EXPECT_TRUE(ConEmuCD.GetProcAddress(FN_CONEMUCD_GUIMACRO_NAME, guiMacro));
	if (!guiMacro)
	{
		return; // nothing to check more, test failed
	}


	wchar_t szInstance[128] = L"";

	// Expected to be execute in CURRENT ConEmu instance
	{
		SetEnvironmentVariable(CEGUIMACRORETENVVAR, nullptr);
		const auto macroRc = guiMacro(nullptr, L"IsConEmu", nullptr);
		if (!hCurrentConEmu)
		{
			EXPECT_EQ(CERR_GUIMACRO_FAILED, macroRc) << "isConEmu==false";
			EXPECT_EQ(nullptr, GetEnvVar()) << "isConEmu==false";
		}
		else
		{
			EXPECT_EQ(CERR_GUIMACRO_SUCCEEDED, macroRc) << "isConEmu==true";
			EXPECT_TRUE(capture.GetTopString().empty());
			EXPECT_STREQ(L"Yes", GetEnvVar()) << "isConEmu==true";
		}
	}

	// Execute by HWND instance
	if (!hByConEmuHWND)
	{
		cdbg() << "Skipping ByHWND test" << std::endl;
	}
	else
	{
		SetEnvironmentVariable(CEGUIMACRORETENVVAR, nullptr);
		swprintf_s(szInstance, L"0x%p", static_cast<void*>(hTopConEmu));
		const auto macroRc = guiMacro(szInstance, L"IsConEmu", nullptr);
		EXPECT_EQ(CERR_GUIMACRO_SUCCEEDED, macroRc) << "hByConEmuHWND!=nullptr";
		EXPECT_TRUE(capture.GetTopString().empty());
		EXPECT_STREQ(L"Yes", GetEnvVar()) << "hByConEmuHWND!=nullptr";
	}

	// With BSTR result
	if (hByConEmuHWND)
	{
		SetEnvironmentVariable(CEGUIMACRORETENVVAR, nullptr);
		BSTR result = nullptr;
		const auto macroRc = guiMacro(szInstance, L"IsConEmu", &result);
		EXPECT_EQ(CERR_GUIMACRO_SUCCEEDED, macroRc) << "hByConEmuHWND!=nullptr";
		EXPECT_EQ(nullptr, GetEnvVar()) << "hByConEmuHWND!=nullptr";
		EXPECT_TRUE(capture.GetTopString().empty());
		EXPECT_STREQ(L"Yes", result);
		SysFreeString(result);
	}

	// (-1)
	if (hByConEmuHWND)
	{
		SetEnvironmentVariable(CEGUIMACRORETENVVAR, nullptr);
		const auto macroRc = guiMacro(szInstance, L"IsConEmu", static_cast<BSTR*>(INVALID_HANDLE_VALUE));
		EXPECT_EQ(CERR_GUIMACRO_SUCCEEDED, macroRc) << "hByConEmuHWND!=nullptr";
		EXPECT_TRUE(capture.GetTopString().empty());
		EXPECT_EQ(nullptr, GetEnvVar()) << "hByConEmuHWND!=nullptr";
	}
}

TEST_F(ServerDllTest, RunCommand)
{
	/*
	cdbg() << "Sleeping 15 sec" << std::endl;
	const auto start = GetTickCount();
	while (!IsDebuggerPresent())
	{
		Sleep(100);
		const auto delay = GetTickCount() - start;
		if (delay >= 15000)
			break;
	}
	*/

	ConsoleMain3_t consoleMain3 = nullptr;
	EXPECT_TRUE(ConEmuCD.GetProcAddress(FN_CONEMUCD_CONSOLE_MAIN_3_NAME, consoleMain3));
	if (!consoleMain3)
	{
		return; // nothing to check more
	}

	const MHandle hStdOut(GetStdHandle(STD_OUTPUT_HANDLE));
	CONSOLE_SCREEN_BUFFER_INFO csbi{};
	if (!GetConsoleScreenBufferInfo(hStdOut, &csbi))
	{
		cdbg() << "GetConsoleScreenBufferInfo failed, error=" + std::to_string(GetLastError()) << std::endl;
	}

	std::atomic_bool guardStop{ false };
	auto hungGuardFn = [&guardStop]()
	{
		const auto started = std::chrono::steady_clock::now();
		const std::chrono::seconds hangDelay{ 60 };
		bool hang = false;
		while (!guardStop.load() && !hang)
		{
			hang = (std::chrono::steady_clock::now() - started) > hangDelay;
			std::this_thread::sleep_for(std::chrono::milliseconds(250));
		}
		if (!hang)
			return;

		MToolHelpProcess processes;
		PROCESSENTRY32W pi{};
		if (processes.Find([](const PROCESSENTRY32W& item)
			{
				const auto* itemName = PointToName(item.szExeFile);
				if (!itemName)
					return false;
				if (item.th32ParentProcessID != GetCurrentProcessId())
					return false;
				const int iCmp = lstrcmpi(itemName, L"cmd.exe");
				return (iCmp == 0);
			}, pi))
		{
			const MHandle process(OpenProcess(MY_PROCESS_ALL_ACCESS | PROCESS_TERMINATE | SYNCHRONIZE, false, pi.th32ProcessID), CloseHandle);
			cdbg() << "Terminating cmd.exe PID=" << pi.th32ProcessID << std::endl;
			if (!TerminateProcess(process, 255))
				cdbg() << "TerminateProcess PID=" << pi.th32ProcessID << " failed, code=" << GetLastError() << std::endl;
		}
	};

	conemu::tests::InitConEmuPathVars();
	SetEnvironmentVariableW(ENV_CONEMUHWND_VAR_W, L"0");
	SetEnvironmentVariableW(ENV_CONEMUDRAW_VAR_W, L"0");
	SetEnvironmentVariableW(ENV_CONEMUBACK_VAR_W, L"0");
	SetEnvironmentVariableW(ENV_CONEMUWORKDIR_VAR_W, L"C:\\");

	auto executeRun = [&](const wchar_t* command, const int expectedRc, const wchar_t* expectedOutput)
	{
		guardStop.store(false);
		std::thread hangGuard2(hungGuardFn);

		const auto cmdRc1 = consoleMain3(ConsoleMainMode::Comspec, command);
		EXPECT_EQ(expectedRc, cmdRc1) << L"command=" << command;
		if (expectedOutput)
		{
			try
			{
				const auto prevString = ConsoleOutputCapture::GetPrevString();
				EXPECT_EQ(std::wstring(expectedOutput), prevString) << L"command=" << command;
			}
			catch (const OutputWasRedirected& ex)
			{
				cdbg() << "Skipping cmd echo output test: " << ex.what() << std::endl;
			}
			catch (const std::exception& ex)
			{
				FAIL() << L"command=" << command << "; exception=" << ex.what();
			}
		}

		guardStop.store(true);
		hangGuard2.join();
	};

	executeRun(L"-c cmd.exe /c echo echo from cmd.exe", 0, L"echo from cmd.exe");

	executeRun(L"-c \"%ConEmuBaseDir%\\cecho.cmd\" /blue \"Hello\" \"World\"", 0, L"Hello");

	executeRun(L"-c \"\"%ConEmuBaseDir%\\" ConEmuC_EXE_3264 L"\" -echo Hello World\"", 0, L"Hello World");

	executeRun(L"-c cmd.exe /c exit 3", 3, nullptr);
}
