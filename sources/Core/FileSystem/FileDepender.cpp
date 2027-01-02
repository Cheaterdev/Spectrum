module Core:FileDepender;

import stl.core;
import :FileSystem;
import :Log;
import :Utils;

SERIALIZE_IMPL(ResourceFileDepender::Depender)
{
	ar& NVP(file_name)& NVP(modify_time);
}

SERIALIZE_IMPL(ResourceFileDepender)
{
	ar& NVP(files);
}

bool ResourceFileDepender::Depender::need_update() const
{
	auto file = FileSystem::get().get_file(file_name);

	// A source that is not there (a device or a build that ships only the cache) leaves the cache valid.
	if (!file || !differs(file->edit_time))
		return false;

	Log::get() << "changed: " << file_name.string() << Log::endl;
	return true;
}

bool ResourceFileDepender::Depender::differs(std::filesystem::file_time_type time) const
{
	// Milliseconds, because that is what the cache file stores. Older counts too (a restored version of the file), but
	// only by more than a zip archive's 2 s time step: unpacking a build must not make every cache file stale.
	using namespace std::chrono;
	const auto difference = duration_cast<milliseconds>(time.time_since_epoch())
		- duration_cast<milliseconds>(modify_time.time_since_epoch());

	return difference > 0ms || difference < -2s;
}

void ResourceFileDepender::add_depend(std::shared_ptr<File> _file)
{
	if (!_file) return;

	Depender d;
	d.file_name = _file->file_name.generic_wstring();
	d.modify_time = _file->edit_time;
	files.insert(d);
}

void ResourceFileDepender::clear()
{
	files.clear();
}

void ResourceFileDepender::merge(const ResourceFileDepender& other)
{
	files.insert(other.files.begin(), other.files.end());
}

bool ResourceFileDepender::need_update() const
{
	for (auto& d : files)
		if (d.need_update())
			return true;

	return false;
}
