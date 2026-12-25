export module Core:Application;

import stl.core;
import :Singleton;

export
{
	class Application : public singleton<Application>
	{
		std::atomic<bool> alive;
		friend class singleton<Application>;
	protected:
		Application();
		virtual ~Application();

		virtual void on_tick();
	public:
		void run();
		void shutdown();
		bool is_alive() const { return alive; }

		static inline bool test_mode = false;

		virtual std::vector<std::string> file_open(const std::string& name, const std::string& start_path, const std::string& extension)
		{
			return std::vector<std::string>();
		}
	};
}
