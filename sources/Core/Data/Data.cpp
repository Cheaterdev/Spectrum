module Core:Data;

import zlib;

namespace data_packer
{
	std::string pack(std::string_view unpacked)
	{
		std::string packed;
		// The length header is a fixed 32 bits (see serializer::get_stream); zlib's own lengths
		// are `unsigned long`, so T stays that width and only the stored header is narrowed.
		constexpr size_t header = sizeof(uint32_t);
		packed.resize(int(1.01 * unpacked.size()) + 12 + header);
		unsigned long T = (unsigned long)(packed.size() - header);
		compress(reinterpret_cast<unsigned char*>(packed.data()) + header, &T, reinterpret_cast<const unsigned char*>(unpacked.data()), (unsigned long)unpacked.size());
		packed.resize(T + header);
		const uint32_t unpacked_size = (uint32_t)unpacked.size();
		std::memcpy(packed.data(), &unpacked_size, sizeof(unpacked_size));
		return std::move(packed);
	}

	std::string unpack(std::string_view str)
	{
		constexpr size_t header = sizeof(uint32_t);
		std::string result;
		unsigned long T = *reinterpret_cast<uint32_t*>(const_cast<char*>(str.data()));
		result.resize(T);
		uncompress(reinterpret_cast<unsigned char*>(result.data()), &T, reinterpret_cast<const unsigned char*>(str.data()) + header, (unsigned long)(str.size() - header));
		return std::move(result);
	}
}

my_variant::var_base::var_base(std::reference_wrapper<const std::type_info> r) : type(r) {}

my_variant::my_variant(const my_variant& r)
{
	if (r.typed)
		typed = r.typed->clone();
}

my_variant::~my_variant()
{
	typed.reset();
}

void my_variant::operator=(my_variant value)
{
	typed = std::move(value.typed);
}

bool my_variant::exists()
{
	return !!typed;
}

void my_variant::clear()
{
	typed.reset();
}
