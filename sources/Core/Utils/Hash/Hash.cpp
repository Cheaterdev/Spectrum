module Core:Hash;

import crc32c;
import stl.core;
import :Utils;

unsigned int crc32(const binary& s)
{
	return crc32c::Crc32c(reinterpret_cast<const uint8_t*>(s.data()), s.size());
}

unsigned int crc32(std::string_view s)
{
	return crc32c::Crc32c(s);
}

uint64 fnv1a64(std::string_view s)
{
	uint64 hash = 0xcbf29ce484222325ull;
	for (const unsigned char c : s)
		hash = (hash ^ c) * 0x100000001b3ull;
	return hash;
}
