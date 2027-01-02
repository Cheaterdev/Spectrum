module HAL:PipelineReload;

import Core;
import :Device;
import :Shader;
import :ShaderCompiler;
import :PipelineState;

using namespace std::chrono_literals;

namespace HAL
{
	// The attempt to compile one shader from its changed sources. A failed one stays until the files change again.
	struct PipelineReload::ShaderUpdate
	{
		ResourceFileDepender files;
		bool failed = false;
		bool changed = false;	// the code is not what it was

		virtual ~ShaderUpdate() = default;
		virtual void compile() = 0;
		virtual void commit() = 0;
		virtual std::shared_ptr<void> get_newer() const = 0;
	};

	// Generated headers describe the same structures as the C++ code of the running program, which cannot follow them.
	static bool generated_files_changed(const ResourceFileDepender& files)
	{
		for (auto& file : files.get_files())
		{
			const auto name = file.file_name.generic_string();
			if ((name.contains("/autogen/") || name.ends_with("/enums.h")) && file.need_update())
				return true;
		}
		return false;
	}

	template<class T>
	struct PipelineReload::ShaderUpdateOf : ShaderUpdate
	{
		std::shared_ptr<T> shader;
		std::shared_ptr<T> newer;

		explicit ShaderUpdateOf(std::shared_ptr<T> shader) : shader(std::move(shader)) {}

		void compile() override
		{
			if (generated_files_changed(shader->get_file_depends()))
			{
				Log::get() << Log::level_error << "shader reload: the generated headers of " << shader->get_header().file_name
					<< " have changed, Spectrum has to be rebuilt" << Log::endl;
				for (auto& file : shader->get_file_depends().get_files())
					files.add_depend(FileSystem::get().get_file(file.file_name));
			}
			else
				newer = shader->compile_newer(files);

			failed = !newer;
			changed = newer && newer->get_hash() != shader->get_hash();

			// An error can come before some includes are read, and the fix can be in one of those.
			if (failed)
				files.merge(shader->get_file_depends());
		}

		void commit() override
		{
			shader->adopt(*newer);
		}

		std::shared_ptr<void> get_newer() const override
		{
			return newer;
		}
	};

	PipelineReload::PipelineReload() = default;

	PipelineReload::~PipelineReload()
	{
		stop();
	}

	void PipelineReload::create(const std::shared_ptr<PipelineStateBase>& pipeline)
	{
		std::shared_lock<std::shared_mutex> lock(shaders_mutex);

		if (shaders_match({ pipeline.get() }))
			pipeline->build(false);
		else
		{
			pipeline->outdated = true;
			pending = true;
		}

		std::lock_guard<std::mutex> g(registry_mutex);
		pipelines.push_back(pipeline);
	}

	bool PipelineReload::can_link(const StateObject& pipeline, const StateObject& collection)
	{
		if (pipeline.outdated)
			return false;

		std::shared_lock<std::shared_mutex> lock(shaders_mutex);
		return shaders_match({ &pipeline, &collection });
	}

	bool PipelineReload::shaders_match(std::initializer_list<const PipelineStateBase*> parts)
	{
		if (!enabled)
			return true;

		for (auto* part : parts)
			if (is_broken(*part))
				return false;

		// Two shaders that saw different versions of one file. The recorded times also differ when a cache file was only
		// unpacked with other times, so the files themselves decide.
		std::map<std::filesystem::path, std::filesystem::file_time_type> times;
		bool same_times = true;
		for (auto* part : parts)
			part->visit_shaders([&](const void*, const ResourceFileDepender& depends)
				{
					for (auto& file : depends.get_files())
						if (times.try_emplace(file.file_name, file.modify_time).first->second != file.modify_time)
							same_times = false;
				});
		if (same_times)
			return true;

		bool stale = false;
		for (auto* part : parts)
			part->visit_shaders([&](const void*, const ResourceFileDepender& depends)
				{
					stale = stale || depends.need_update();
				});
		return !stale;
	}

	std::vector<std::shared_ptr<PipelineStateBase>> PipelineReload::get_pipelines()
	{
		std::lock_guard<std::mutex> g(registry_mutex);
		std::erase_if(pipelines, [](auto& p) { return p.expired(); });

		std::vector<std::shared_ptr<PipelineStateBase>> result;
		for (auto& p : pipelines)
			if (auto pipeline = p.lock())
				result.push_back(std::move(pipeline));
		return result;
	}

	bool PipelineReload::is_affected(const PipelineStateBase& pipeline) const
	{
		bool result = pipeline.outdated;
		pipeline.visit_shaders([&](const void* shader, const ResourceFileDepender&)
			{
				result = result || changes.contains(shader);
			});
		return result;
	}

	bool PipelineReload::is_broken(const PipelineStateBase& pipeline)
	{
		std::lock_guard<std::mutex> g(registry_mutex);
		bool result = false;
		pipeline.visit_shaders([&](const void* shader, const ResourceFileDepender&)
			{
				result = result || broken.contains(shader);
			});
		return result;
	}

	template<class F>
	void PipelineReload::for_each_shader(F&& f)
	{
		auto visit = [&]<class... T>(std::type_identity<T>...)
		{
			auto one = [&]<class S>(std::type_identity<S>)
			{
				for (auto& shader : S::get_loaded())
					f(shader);
			};
			(one(std::type_identity<T>{}), ...);
		};
		visit(std::type_identity<VertexShader>{}, std::type_identity<PixelShader>{}, std::type_identity<GeometryShader>{},
			std::type_identity<HullShader>{}, std::type_identity<DomainShader>{}, std::type_identity<ComputeShader>{},
			std::type_identity<MeshShader>{}, std::type_identity<AmplificationShader>{}, std::type_identity<LibraryShader>{});
	}

	bool PipelineReload::find_changed_files()
	{
		PROFILE(L"shader_reload_scan");

		// With the time the shader saw: a file changed since then shows up in the check below.
		for_each_shader([&](auto& shader)
			{
				if (watched.insert(shader.get()).second)
					for (auto& file : shader->get_file_depends().get_files())
						files.try_emplace(file.file_name, file.modify_time);
			});

		bool changed = false;
		for (auto& [name, time] : files)
		{
			auto file = FileSystem::get().get_file(name);
			if (!file || file->edit_time == time)
				continue;

			if (ResourceFileDepender::Depender{ name, time }.differs(file->edit_time))
			{
				Log::get() << "shader reload: changed " << name.string() << Log::endl;
				changed = true;
			}
			time = file->edit_time;
		}
		if (changed)
			files_version++;
		return changed;
	}

	void PipelineReload::run_parallel(std::vector<std::function<void()>> tasks)
	{
		// The asset lane, behind the assets: frames keep the reserved workers.
		std::vector<std::future<void>> running;
		for (auto& task : tasks)
			running.push_back(thread_pool::get().enqueue(enqueue_options{ task_priority::Idle, task_lane::Asset, L"shader_reload" },
				[this, &task]()
				{
					if (!stopping)
						task();
				}));
		for (auto& r : running)
			r.wait();
		for (auto& r : running)
			r.get();
	}

	bool PipelineReload::compile_changed_shaders()
	{
		PROFILE(L"shader_reload_compile");

		auto is_stale = [&](const ResourceFileDepender& depends)
		{
			return std::ranges::any_of(depends.get_files(), [&](auto& file)
				{
					auto it = files.find(file.file_name);
					return it != files.end() && file.differs(it->second);
				});
		};

		std::vector<std::shared_ptr<ShaderUpdate>> compiled;
		for_each_shader([&]<class T>(std::shared_ptr<T>& shader)
			{
				auto& update = updates[shader.get()];
				if (is_stale(update ? update->files : shader->get_file_depends()))
				{
					update = std::make_shared<ShaderUpdateOf<T>>(shader);
					compiled.push_back(update);
				}
				else if (!update)
					updates.erase(shader.get());
			});
		if (compiled.empty())
			return false;

		std::vector<std::function<void()>> tasks;
		for (auto& update : compiled)
			tasks.push_back([&update] { update->compile(); });
		run_parallel(std::move(tasks));

		changes.clear();
		pipeline_updates.clear();
		{
			std::lock_guard<std::mutex> g(registry_mutex);
			broken.clear();
			for (auto& [shader, update] : updates)
			{
				if (update->failed)
					broken.insert(shader);
				else if (update->changed)
					changes.add(shader, update->get_newer());
			}
		}

		for (auto& update : compiled)
			for (auto& file : update->files.get_files())
				files.try_emplace(file.file_name, file.modify_time);
		return true;
	}

	void PipelineReload::build(const std::vector<std::shared_ptr<PipelineStateBase>>& list)
	{
		std::vector<std::function<void()>> tasks;
		for (auto& pipeline : list)
		{
			auto& update = pipeline_updates[pipeline.get()];
			update.pipeline = pipeline;
			if (!is_broken(*pipeline))
				tasks.push_back([this, &update] { update.newer = update.pipeline->build_newer(changes); });
		}
		run_parallel(std::move(tasks));
	}

	void PipelineReload::build_pipelines()
	{
		PROFILE(L"shader_reload_build");

		// Collections first: the ray tracing pipelines are linked from them.
		std::vector<std::shared_ptr<PipelineStateBase>> collections, others;
		for (auto& pipeline : get_pipelines())
		{
			if (pipeline_updates.contains(pipeline.get()) || !is_affected(*pipeline))
				continue;
			auto* state = dynamic_cast<StateObject*>(pipeline.get());
			(state && state->desc.type == StateObjectType::Collection ? collections : others).push_back(pipeline);
		}

		build(collections);
		for (auto& collection : collections)
			if (auto& newer = pipeline_updates[collection.get()].newer)
				changes.add(static_cast<StateObject*>(collection.get()), std::static_pointer_cast<StateObject>(newer));

		build(others);

		// A pipeline linked from a collection the driver refused would mix its old code with new.
		for (auto& pipeline : others)
			if (auto* state = dynamic_cast<StateObject*>(pipeline.get()))
				for (auto& collection : state->desc.collections)
					if (auto it = pipeline_updates.find(collection.get()); it != pipeline_updates.end() && !it->second.newer)
						pipeline_updates[pipeline.get()].newer = nullptr;
	}

	bool PipelineReload::update()
	{
		if (!ShaderCompiler::can_compile)
			return false;

		std::lock_guard<std::mutex> g(update_mutex);
		if (ready)
			return true;

		enabled = true;
		const bool had_pending = pending.exchange(false);
		if (!find_changed_files() && !had_pending)
			return false;

		// Until the files hold still for a whole pass, so that everything is from one version of them.
		bool compiled = false;
		do
		{
			if (stopping)
				return false;
			compiled = compile_changed_shaders() || compiled;
		}
		while (find_changed_files());

		build_pipelines();
		if (stopping)
			return false;

		std::set<std::string> kept;
		for (auto& pipeline : get_pipelines())
			if (auto it = pipeline_updates.find(pipeline.get()); is_broken(*pipeline) || (it != pipeline_updates.end() && !it->second.newer))
				kept.insert(pipeline->name);
		if (!kept.empty())
		{
			std::string names;
			for (auto& name : kept | std::views::take(10))
				names += " " + name;
			Log::get() << Log::level_warning << "shader reload: " << kept.size() << " pipelines stay as they were, a shader does not compile or does not fit:"
				<< names << (kept.size() > 10 ? " ..." : "") << Log::endl;
		}

		const bool has_work = !pipeline_updates.empty() || std::ranges::any_of(updates, [](auto& u) { return !u.second->failed; });
		ready.store(has_work, std::memory_order_release);
		return has_work;
	}

	bool PipelineReload::apply()
	{
		if (!ready.load(std::memory_order_acquire))
			return false;

		std::vector<std::shared_ptr<PipelineStateBase>> replaced;
		{
			PROFILE(L"shader_reload_apply");
			std::unique_lock<std::mutex> g(update_mutex, std::try_to_lock);
			if (!g)
				return false;
			std::unique_lock<std::shared_mutex> lock(shaders_mutex, std::try_to_lock);
			if (!lock)
				return false;

			// One created meanwhile from the old shaders has no replacement yet: nothing changes until it has.
			for (auto& pipeline : get_pipelines())
				if (!pipeline_updates.contains(pipeline.get()) && is_affected(*pipeline))
				{
					pending = true;
					ready = false;
					return false;
				}

			size_t shaders = 0;
			std::erase_if(updates, [&](auto& item)
				{
					if (item.second->failed)
						return false;
					item.second->commit();
					shaders += item.second->changed;
					return true;
				});

			for (auto& [key, update] : pipeline_updates)
			{
				update.pipeline->outdated = !update.newer;
				if (update.newer)
				{
					update.pipeline->set_tracked(update.newer->get_tracked());
					replaced.push_back(update.pipeline);
				}
			}

			Log::get() << "shader reload: " << shaders << " shaders and " << replaced.size() << " pipelines replaced" << Log::endl;

			changes.clear();
			pipeline_updates.clear();
			ready = false;
		}

		for (auto& pipeline : replaced)
			if (auto* state = dynamic_cast<StateObject*>(pipeline.get()))
				state->event_change();
		return !replaced.empty();
	}

	bool PipelineReload::sleep(std::chrono::milliseconds time)
	{
		std::unique_lock<std::mutex> lock(wake_mutex);
		return !wake.wait_for(lock, time, [this] { return stopping.load(); });
	}

	void PipelineReload::watch()
	{
		while (sleep(300ms))
		{
			try
			{
				update();
			}
			catch (const std::exception& e)
			{
				Log::get() << Log::level_error << "shader reload: " << e.what() << Log::endl;
			}
		}
	}

	void PipelineReload::start()
	{
		if (!ShaderCompiler::can_compile || watcher.joinable())
			return;
		watcher = std::thread(&PipelineReload::watch, this);
	}

	void PipelineReload::stop()
	{
		{
			std::lock_guard<std::mutex> g(wake_mutex);
			stopping = true;
		}
		wake.notify_all();
		if (watcher.joinable())
			watcher.join();
	}
}
