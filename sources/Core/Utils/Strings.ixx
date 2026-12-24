export module Core:Strings;

import stl.core;

export
{
	// The std::string side is UTF-8.
	std::wstring convert(std::string_view str);
	std::string convert(std::wstring_view wstr);

	std::string to_lower(std::string_view str);
	std::wstring to_lower(std::wstring_view str);

	std::filesystem::path to_path(std::wstring s);
	std::filesystem::path to_path(std::string s);
}
