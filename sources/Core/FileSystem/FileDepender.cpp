module Core:FileDepender;

import stl.core;
import :FileSystem;
import :Log;
import :Utils;

SERIALIZE_IMPL(resource_file_depender::depender)
{
	ar& NVP(file_name)& NVP(modify_time);
}

SERIALIZE_IMPL(resource_file_depender)
{
	ar& NVP(files);
}

bool resource_file_depender::depender::need_update() const
{
	auto file = FileSystem::get().get_file(file_name);

	// A source that is not there (a device or a build that ships only the cache) leaves the cache valid.
	if (!file)
		return false;

	// Milliseconds, because that is what the cache file stores. Older counts too (a restored version of the file), but
	// only by more than a zip archive's 2 s time step: unpacking a build must not make every cache file stale.
	using namespace std::chrono;
	const auto difference = duration_cast<milliseconds>(file->edit_time.time_since_epoch())
		- duration_cast<milliseconds>(modify_time.time_since_epoch());

	if (difference <= 0ms && difference >= -2s)
		return false;

	Log::get() << "changed: " << file_name.string() << Log::endl;
	return true;
}

void resource_file_depender::add_depend(std::shared_ptr<file> _file)
{
	if (!_file) return;

	depender d;
	d.file_name = _file->file_name.generic_wstring();
	d.modify_time = _file->edit_time;
	files.insert(d);
}

void resource_file_depender::clear()
{
	files.clear();
}

bool resource_file_depender::need_update() const
{
	for (auto& d : files)
		if (d.need_update())
			return true;

	return false;
}
