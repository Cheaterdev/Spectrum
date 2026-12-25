export module Core:Timers;

import stl.core;

export
{
	// Seconds since the previous tick().
	class tick_timer
	{
		std::chrono::time_point<std::chrono::system_clock> last_tick;

	public:
		tick_timer() : last_tick(std::chrono::system_clock::now())
		{
		}

		double tick()
		{
			std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
			std::chrono::duration<double> elapsed_seconds = now - last_tick;
			last_tick = now;
			return elapsed_seconds.count();
		}
	};

	// Ticks per second, averaged over the last second. tick() returns true when a new average is ready.
	class count_meter
	{
		double time = 0;
		tick_timer t;
		unsigned int ticks = 0;

		double average = 0;

	public:
		bool tick()
		{
			time += t.tick();
			ticks++;

			if (time > 1)
			{
				average = ticks / time;
				ticks = 0;
				time = 0;
				return true;
			}

			return false;
		}

		float get()
		{
			return (float)average;
		}
	};
}
