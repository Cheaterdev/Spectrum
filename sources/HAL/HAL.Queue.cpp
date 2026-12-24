module HAL:Queue;


import Core;


using namespace HAL;
namespace HAL
{
	void Queue::stop_all()
	{
		signal_and_wait();
		stop = true;

		lists = {};
	}

	Queue::~Queue()
	{
		stop_all();
	}


	Queue::Queue(CommandListType type, Device& device) : command_list_counter(device), type(type), device(device)
	{
		API::Queue::construct(type, &device);
		fence_value = 0;
		del_func = [this](CommandList* list)
		{
			if (stop)
				delete list;
			else
			{
				std::lock_guard<std::mutex> g(list_mutex);
				lists.emplace(list, del_func);
			}
		};

		del_transition = [this](TransitionCommandList* list)
		{
			if (stop)
				delete list;
			else
			{
				std::lock_guard<std::mutex> g(list_mutex);
				transition_lists.emplace(list, del_transition);
			}
		};
	}


/*	FenceWaiter Queue::signal_internal()
	{
		const uint64 fence = ++fence_value;
		 API::Queue::signal(command_list_counter, fence);

		 return FenceWaiter{ &command_list_counter, fence, type};
	}
		 */

	std::shared_ptr<CommandList> Queue::get_free_list()
	{
		std::lock_guard<std::mutex> g(list_mutex);

		if (!lists.empty())
		{
			auto e = lists.front();
			lists.pop();
			return e;
		}

		std::shared_ptr<HAL::CommandList> res_ptr;
		res_ptr.reset(new HAL::CommandList(type, device), del_func);
		return res_ptr;
	}

	std::shared_ptr<TransitionCommandList> Queue::get_transition_list()
	{
		std::lock_guard<std::mutex> g(list_mutex);

		if (!transition_lists.empty())
		{
			auto e = transition_lists.front();
			transition_lists.pop();
			return e;
		}

		std::shared_ptr<TransitionCommandList> res_ptr;
		res_ptr.reset(new TransitionCommandList(type, device), del_transition);
		return res_ptr;
	}


	bool Queue::is_complete(uint64 fence)
	{
		return command_list_counter.get_completed_value() >= fence;
	}

	/*FenceWaiter Queue::run_transition_list(FenceWaiter after, TransitionCommandList* list)
	{
		std::unique_lock<std::mutex> lock(queue_mutex);
		API::Queue::gpu_wait(after);
		API::Queue::execute(&list->get_compiled());
		return signal_internal();
	}	 */

	void Queue::execute_internal(uint64 fence_value, std::vector<CommandList::ptr> lists)
	{
				std::unique_lock<std::mutex> lock(queue_mutex);

		PROFILE(L"execute_internal");
		{
			PROFILE(L"update_tile_mappings");

			/// In packed lists make with 1 go
			for (auto& list : lists)
			{
				{
					auto& updates = (list)->tile_updates;
					for (auto& u : updates)
					{
						update_tile_mappings(u);
					}
				}
			}
			

		}
		 	
		for (auto& list : lists)
		{
			API::Queue::gpu_wait(list->dstorage_fence);

			if (list->dstorage_fence)
				device.get_ds_queue().flush();
		}

			for (auto& list : lists)
			{
				PROFILE(L"execute_simple");
				API::Queue::execute(&list->compiler.get_list());
			}
		
		API::Queue::signal(command_list_counter, fence_value);

		 FenceWaiter execution_fence{ &command_list_counter, fence_value, type};

		  gpu_wait_thread.enqueue([lists = std::move(lists), execution_fence, this]()
			{
				if (!device.alive) return;

				PROFILE(L"on_execute wait");
				execution_fence.wait();

				PROFILE(L"on_execute process");
				for (auto& list : lists)
				{
					auto& updates = (list)->tile_updates;
				for (auto& u : updates)
					(u.resource)->get_tiled_manager().on_tile_update(u);
				updates.clear();

					(list)->on_execute();
				}
					
			});

	
	}
			

   
	void  Queue::gpu_wait(FenceWaiter waiter)
	{
		if (!waiter) return;

					std::unique_lock<std::mutex> lock(submit_mutex);
			gpu_execute_thread.enqueue([this, waiter]() {
			std::unique_lock<std::mutex> lock(queue_mutex);
		API::Queue::gpu_wait(waiter);
			});


		
	}
	  
	FenceWaiter Queue::signal(Fence& fence, uint64 value)
	{
		ASSERT(false);
		std::unique_lock<std::mutex> lock(submit_mutex);
		gpu_execute_thread.enqueue([this, fence, value]() mutable{
			std::unique_lock<std::mutex> lock(queue_mutex);
			API::Queue::signal(fence, value);
			});

		return FenceWaiter{ &fence, value , type };
	}


 	FenceWaiter Queue::signal()
	{
		std::unique_lock<std::mutex> lock(submit_mutex);

		const uint64 value = ++fence_value;
		gpu_execute_thread.enqueue([this, value]() {
			std::unique_lock<std::mutex> lock(queue_mutex);
			API::Queue::signal(command_list_counter, value);
			});

		return FenceWaiter{ &command_list_counter, value , type };
		
	}


	void Queue::signal_and_wait()
	{
		PROFILE(L"signal_and_wait");
		std::unique_lock<std::mutex> lock(submit_mutex);

		const uint64 value = ++fence_value;

		//wait for GPU
		gpu_execute_thread.enqueue([this, value]() {
			std::unique_lock<std::mutex> lock(queue_mutex);
			API::Queue::signal(command_list_counter, value);
			});
		FenceWaiter waiter{ &command_list_counter, value , type };

		waiter.wait();

		std::promise<int> promise;
		auto result = promise.get_future();
		// wait all execute commands done
		gpu_wait_thread.enqueue([&promise]() {

			promise.set_value(0);
			});


		result.wait();
	}

	HAL::FenceWaiter Queue::execute(const CommandListGroup& group)
	{
		std::unique_lock<std::mutex> lock(submit_mutex);

		const uint64 fence = ++fence_value;

		// Move the batch through: caller -> executor closure -> execute_internal.
		gpu_execute_thread.enqueue([this, lists = group.get_lists(), fence]() mutable {
			execute_internal(fence, std::move(lists));
			});

		return  HAL::FenceWaiter(&command_list_counter, fence, type);
	}
	   

		void Queue::run(std::function<void()> f)
		{
			std::unique_lock<std::mutex> lock(submit_mutex);
			gpu_execute_thread.enqueue(std::move(f));
		}

	uint64 Queue::get_frequency() const { return frequency; }
}