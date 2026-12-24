export module Core:Log;

import stl.core;
import windows;
import :Singleton;

import :Events;
import :Utils;

import :Serialization;

export import cereal;
export import :LogArchive;

export
{
	class LogBlock;

	enum class LogLevelInternal : int { None = 0, Error = 1, Warning = 2, Info = 3, Debug = 4, All = 65536 };

	template<LogLevelInternal L>
	struct LogLevel
	{
		static const std::string name;
	};

	class Log : public singleton<Log>
	{
		friend class singleton<Log>;
		friend class LogBlock;

		struct EndLine {};
		std::mutex m;
		LogLevelInternal logging_level;
	protected:
		Log();
		virtual ~Log();
	public:
		template<LogLevelInternal L>
		void set_logging_level(const LogLevel<L>&)
		{
			logging_level = L;
		}

		events::event<const LogBlock*> on_log;

		static EndLine endl;
		static const LogLevel<LogLevelInternal::None>    level_none;
		static const LogLevel<LogLevelInternal::Error>   level_error;
		static const LogLevel<LogLevelInternal::Warning> level_warning;
		static const LogLevel<LogLevelInternal::Info>    level_info;
		static const LogLevel<LogLevelInternal::Debug>   level_debug;
		static const LogLevel<LogLevelInternal::All>     level_all;

		template<class T>
		LogBlock operator<<(const T& smth);
		Log& operator<<(const LogBlock& smth);

		// The last thing the user sees.
		virtual void crash_error(std::string message, std::string_view at = "");
		virtual void crash_error(HRESULT hr, std::string_view at = "");
	};

	struct SharedData
	{
		std::stringstream s;
		SimpleLogArchive archive;

		SharedData();
	};

	class LogBlock
	{
		friend class Log;

		Log& log;

		std::shared_ptr<SharedData> data;
		LogLevelInternal current_level;
		LogLevelInternal log_level;
		std::string current_level_name;

		bool need_logging() const
		{
			return (current_level <= log_level);
		}
	public:
		LogBlock(Log& output, LogLevelInternal level);

		std::string get_level() const
		{
			return current_level_name;
		}

		LogLevelInternal get_level_internal() const
		{
			return current_level;
		}

		template<LogLevelInternal L>
		LogBlock& operator<<(const LogLevel<L>&)
		{
			current_level = L;
			current_level_name = std::string(LogLevel<L>::name);
			return *this;
		}

		LogBlock& operator<<(std::string_view);
		LogBlock& operator<<(std::wstring_view);

		template<class T>
		LogBlock operator<<(const T& smth) requires (std::is_enum_v<T>)
		{
			if (need_logging())
			{
				data->s << magic_enum::enum_flags_name<T>(smth);
			}

			return *this;
		}

		template<class T>
		LogBlock operator<<(const T& smth) requires (!std::is_enum_v<T> && printable<T>)
		{
			if (need_logging())
				data->s << smth;
			return *this;
		}

		template<class T>
		LogBlock& operator<<(const T& smth) requires (!std::is_enum_v<T> && !printable<T> && non_string<T>)
		{
			if (need_logging())
			{
				data->archive << NP(typeid(T).name(), smth);
			}

			return *this;
		}

		Log& operator<<(const Log::EndLine& smth);

		std::string get_string() const;
	};

	class LogListener : public events::prop_handler
	{
		virtual void on_log(const LogBlock&) = 0;
	protected:
		LogListener();

		virtual ~LogListener();
	};

	class FileTXTLogger : public singleton<FileTXTLogger>, public LogListener
	{
		friend class singleton<FileTXTLogger>;

		std::ofstream log_file;

		FileTXTLogger(std::string file_name = "log.txt");
		virtual ~FileTXTLogger();

		void on_log(const LogBlock& log);
	};

	class VSOutputLogger : public singleton<VSOutputLogger>, public LogListener
	{
		friend class singleton<VSOutputLogger>;

		void on_log(const LogBlock& log);
	};

	class StdoutLogger : public singleton<StdoutLogger>, public LogListener
	{
		friend class singleton<StdoutLogger>;
		StdoutLogger() = default;
		virtual ~StdoutLogger() = default;
		void on_log(const LogBlock& log);
	};

	class ConsoleLogger : public singleton<ConsoleLogger>, public LogListener
	{
		friend class singleton<ConsoleLogger>;
		bool even;
		LogLevelInternal prev_log_level = LogLevelInternal::None;
		ConsoleLogger();
		virtual ~ConsoleLogger();
		void on_log(const LogBlock& log);
	};

	// A logger per system T, so that the logging level can be set for each.
	template<class T>
	class ClassLogger : public singleton<ClassLogger<T>>
	{
		LogLevelInternal logging_level;
		friend class singleton<ClassLogger<T>>;
	protected:
		ClassLogger()
		{
			logging_level = LogLevelInternal::None;
		}

		virtual ~ClassLogger()
		{
		}
	public:
		template<LogLevelInternal L>
		void set_logging_level(const LogLevel<L>&)
		{
			logging_level = L;
		}

		template<class U>   // not T: that would shadow ClassLogger's own parameter
		LogBlock operator<<(const U& smth)
		{
			auto block = LogBlock(Log::get(), logging_level);
			block << smth;

			return block;
		}
	};

	void log_event(std::string_view s);

} // end export: Clang rejects out-of-class member definitions inside `export { }`

template<class T>
LogBlock Log::operator<<(const T& smth)
{
	return LogBlock(*this, logging_level) << smth;
}
