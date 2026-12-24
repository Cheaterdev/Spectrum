module Core:Application;

Application::Application()
{
	alive = true;
}

Application::~Application()
{
	alive = false;
}

void Application::on_tick()
{
}

void Application::run()
{
	while (alive)
	{
		on_tick();
	}
}

void Application::shutdown()
{
	alive = false;
}
