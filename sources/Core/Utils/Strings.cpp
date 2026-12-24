module Core:Strings;

import stl.core;

namespace
{
	// Reads the UTF-8 sequence at s[i] and moves i past it. A byte that starts no valid sequence is taken as Latin-1,
	// so text that was never UTF-8 (a Windows ANSI path) still gives something readable.
	char32_t next_code_point(std::string_view s, size_t& i)
	{
		const unsigned char lead = s[i++];
		const int extra = lead >= 0xF0 && lead < 0xF8 ? 3 : lead >= 0xE0 && lead < 0xF0 ? 2 : lead >= 0xC2 && lead < 0xE0 ? 1 : 0;
		if (!extra || i + extra > s.size())
			return lead;

		char32_t code = lead & (0x3F >> extra);
		for (int k = 0; k < extra; k++)
		{
			const unsigned char c = s[i + k];
			if ((c & 0xC0) != 0x80)
				return lead;
			code = (code << 6) | (c & 0x3F);
		}

		const bool overlong = (extra == 2 && code < 0x800) || (extra == 3 && code < 0x10000);
		if (overlong || code > 0x10FFFF || (code >= 0xD800 && code < 0xE000))
			return lead;

		i += extra;
		return code;
	}
}

// wchar_t is UTF-16 on Windows and UTF-32 on Android.
std::wstring convert(std::string_view s)
{
	std::wstring w;
	w.reserve(s.size());
	for (size_t i = 0; i < s.size();)
	{
		const char32_t code = next_code_point(s, i);
		if (sizeof(wchar_t) == 2 && code >= 0x10000)
		{
			w.push_back(static_cast<wchar_t>(0xD800 + ((code - 0x10000) >> 10)));
			w.push_back(static_cast<wchar_t>(0xDC00 + ((code - 0x10000) & 0x3FF)));
		}
		else
			w.push_back(static_cast<wchar_t>(code));
	}
	return w;
}

std::string convert(std::wstring_view s)
{
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size(); i++)
	{
		char32_t code = static_cast<char32_t>(s[i]);
		if (code >= 0xD800 && code < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000)
			code = 0x10000 + ((code - 0xD800) << 10) + (static_cast<char32_t>(s[++i]) - 0xDC00);
		else if (code >= 0xD800 && code < 0xE000)
			code = 0xFFFD;   // half of a surrogate pair

		if (code < 0x80)
			out.push_back(static_cast<char>(code));
		else if (code < 0x800)
		{
			out.push_back(static_cast<char>(0xC0 | (code >> 6)));
			out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
		}
		else if (code < 0x10000)
		{
			out.push_back(static_cast<char>(0xE0 | (code >> 12)));
			out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
		}
		else
		{
			out.push_back(static_cast<char>(0xF0 | (code >> 18)));
			out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
			out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
		}
	}
	return out;
}

std::filesystem::path to_path(std::wstring s)
{
	return s;
}

std::filesystem::path to_path(std::string s)
{
	return convert(s);
}

std::string to_lower(std::string_view str)
{
	std::string lowered;
	lowered.resize(str.size());
	std::transform(str.begin(),
		str.end(),
		lowered.begin(),
		[](unsigned char c) { return static_cast<char>(::tolower(c)); });
	return lowered;
}

std::wstring to_lower(std::wstring_view str)
{
	std::wstring lowered;
	lowered.resize(str.size());
	std::transform(str.begin(),
		str.end(),
		lowered.begin(),
		::towlower);
	return lowered;
}
