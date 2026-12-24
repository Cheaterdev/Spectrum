export module Test.Utils;

#define TEST_MODULE_ID Utils

export import Test.Framework;

import Core;

export namespace Test
{
	// Written as code points: the compiler's source encoding has no part in it.
	TEST(Core.Utils, ConvertKeepsUnicode)
	{
		const std::string utf8 = "a\xC3\xA9\xD0\x96\xE6\x97\xA5\xF0\x9F\x98\x80z";   // a, e acute, Zhe, a kanji, an emoji, z

		std::wstring wide = L"a\u00E9\u0416\u65E5";
		if (sizeof(wchar_t) == 2)
		{
			wide += static_cast<wchar_t>(0xD83D);
			wide += static_cast<wchar_t>(0xDE00);
		}
		else
			wide += static_cast<wchar_t>(0x1F600);
		wide += L'z';

		ASSERT_TRUE(convert(utf8) == wide);
		ASSERT_EQ(convert(wide), utf8);
	}

	TEST(Core.Utils, ConvertOfInvalidText)
	{
		// Bytes that are not UTF-8 come out as Latin-1, and nothing is lost after them.
		ASSERT_TRUE(convert(std::string("\xE9z")) == L"\u00E9z");
		ASSERT_TRUE(convert(std::string("z\xC3")) == L"z\u00C3");
		ASSERT_TRUE(convert(std::string("\xC0\x80")) == L"\u00C0\u0080");   // an overlong zero
		ASSERT_TRUE(convert(std::string()).empty());

		// Half of a surrogate pair becomes the replacement character.
		ASSERT_EQ(convert(std::wstring(1, static_cast<wchar_t>(0xD83D))), std::string("\xEF\xBF\xBD"));
	}

	TEST(Core.Utils, CacheFileNames)
	{
		const std::string name = hasher::file_name(1);
		ASSERT_EQ(name.size(), static_cast<size_t>(16));
		ASSERT_EQ(name, hasher::file_name(1));
		ASSERT_NE(name, hasher::file_name(2));
	}

	TEST(Core.Utils, VariantAssignment)
	{
		my_variant empty, value;
		value = 42;

		my_variant copy;
		copy = value;
		ASSERT_EQ(copy.get<int>(), 42);
		ASSERT_EQ(value.get<int>(), 42);

		copy = empty;
		ASSERT_FALSE(copy.exists());
	}
}
