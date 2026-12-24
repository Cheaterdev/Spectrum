module crossguid;

import stl.core;

extern "C" long getrandom(void* buffer, unsigned long length, unsigned int flags);   // bionic, API 28+

// xg::newGuid() on Android goes through JNI (java.util.UUID) and needs a JNIEnv this engine never
// hands over, so this is a version 4 UUID from getrandom().
xg::Guid xg::new_guid()
{
	std::array<unsigned char, 16> bytes{};
	getrandom(bytes.data(), bytes.size(), 0);
	bytes[6] = (bytes[6] & 0x0F) | 0x40;
	bytes[8] = (bytes[8] & 0x3F) | 0x80;
	return Guid(bytes);
}
