module Core:Log;

import stl.core;
import :Utils;
import windows;

static auto start_time = std::chrono::high_resolution_clock::now();

void log_event(std::string_view s)
{
	Log::get() << "EVENT: " << s << " time: " << std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start_time).count() << Log::endl;
}

template<> const std::string LogLevel<LogLevelInternal::None>::name    = "NONE";
template<> const std::string LogLevel<LogLevelInternal::Error>::name   = "ERROR";
template<> const std::string LogLevel<LogLevelInternal::Warning>::name = "WARNING";
template<> const std::string LogLevel<LogLevelInternal::Info>::name    = "INFO";
template<> const std::string LogLevel<LogLevelInternal::Debug>::name   = "DEBUG";
template<> const std::string LogLevel<LogLevelInternal::All>::name     = "ALL";

const LogLevel<LogLevelInternal::None>    Log::level_none;
const LogLevel<LogLevelInternal::Error>   Log::level_error;
const LogLevel<LogLevelInternal::Warning> Log::level_warning;
const LogLevel<LogLevelInternal::Info>    Log::level_info;
const LogLevel<LogLevelInternal::Debug>   Log::level_debug;
const LogLevel<LogLevelInternal::All>     Log::level_all;

Log::EndLine Log::endl;

Log::Log()
{
	logging_level = LogLevelInternal::None;
}

Log::~Log()
{
}

Log& Log::operator<<(const LogBlock& log)
{
	m.lock();

	if (log.need_logging())
	{
		on_log(&log);
	}

	m.unlock();
	return *this;
}

void Log::crash_error(std::string message, std::string_view at)
{
	(*this) << level_error << message << " at: " << at << endl;
}

void Log::crash_error(HRESULT hr, std::string_view at)
{
	std::string message = std::system_category().message(hr);
	(*this) << level_error << message << " at: " << at << endl;
}

std::string LogBlock::get_string() const
{
	return "[" + current_level_name + "] : " + data->s.str();
}

Log& LogBlock::operator<<(const Log::EndLine&)
{
	return log << *this;
}

LogBlock& LogBlock::operator<<(std::string_view smth)
{
	if (need_logging())
		data->s << smth;

	return (*this);
}

LogBlock& LogBlock::operator<<(std::wstring_view smth)
{
	if (need_logging())
		data->s << convert(smth);

	return (*this);
}

SharedData::SharedData() : archive(s)
{
}

LogBlock::LogBlock(Log& output, LogLevelInternal level) : log(output)
{
	log_level = level;
	current_level = LogLevelInternal::Info;
	current_level_name = LogLevel<LogLevelInternal::Info>::name;

	data = std::make_shared<SharedData>();
	auto delta = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::high_resolution_clock::now() - start_time).count();
	data->s << delta << ' ';
}

LogListener::LogListener()
{
	typename events::event<const LogBlock*>::func_type f = [this](const LogBlock* v) { on_log(*v); };
	Log::get().on_log.register_handler(this, f);
}

LogListener::~LogListener()
{
}

FileTXTLogger::~FileTXTLogger()
{
	if (log_file.is_open())
		log_file.close();
}

void FileTXTLogger::on_log(const LogBlock& log)
{
	log_file << log.get_string() << std::endl;
	log_file.flush();
}

FileTXTLogger::FileTXTLogger(std::string file_name)
{
	log_file.open(file_name, std::ios::trunc);
}

void VSOutputLogger::on_log(const LogBlock& log)
{
	OutputDebugStringA((log.get_string() + "\n").c_str());
}

void StdoutLogger::on_log(const LogBlock& log)
{
	std::cout << log.get_string() << '\n' << std::flush;
}

ConsoleLogger::ConsoleLogger()
{
	even = true;

	if (!GetStdHandle(Windows::StdOutput))
	{
		AllocConsole();
		SetConsoleTitleW(L"Spectrum Console");
	}
}

ConsoleLogger::~ConsoleLogger()
{
	if (GetStdHandle(Windows::StdOutput))
		FreeConsole();
}

void ConsoleLogger::on_log(const LogBlock& log)
{
	even = !even;

	if (prev_log_level != log.get_level_internal())
	{
		even = true;
		prev_log_level = log.get_level_internal();
	}

	HANDLE console = GetStdHandle(Windows::StdOutput);

	if (console != Windows::InvalidHandle)
	{
		ConsoleColor color;

		switch (log.get_level_internal())
		{
		case LogLevelInternal::Error:
			color = ConsoleColor::Red | ConsoleColor::Intensity;
			break;

		case LogLevelInternal::Warning:
			color = ConsoleColor::Yellow;
			break;

		case LogLevelInternal::Info:
			color = ConsoleColor::White;
			break;

		case LogLevelInternal::Debug:
			color = ConsoleColor::Green;
			break;

		case LogLevelInternal::None:
		default:
			color = ConsoleColor::White;
			break;
		}

		if (even)
			color |= ConsoleColor::Intensity;

		SetConsoleTextAttribute(console, std::to_underlying(color));

		auto str = log.get_string() + "\n";
		WriteConsoleA(console, str.c_str(), static_cast<DWORD>(str.length()), nullptr, nullptr);
	}
}
