export module HAL:PipelineReload;

import Core;
import :Device;
import :Shader;
import :PipelineState;

export namespace HAL
{
	// Brings pipelines up to date with their shader sources while the program runs. The unit is the pipeline: it changes
	// only when every one of its shaders compiles from the same version of the files and the driver accepts the result,
	// otherwise it stays as it was. A ray tracing pipeline is one unit with all its collections.
	//
	// update() compiles and builds, next to what is in use; apply() swaps the finished pipelines in between two frames.
	class PipelineReload
	{
		struct ShaderUpdate;
		template<class T> struct ShaderUpdateOf;

		struct PipelineUpdate
		{
			std::shared_ptr<PipelineStateBase> pipeline;
			std::shared_ptr<PipelineStateBase> newer;	// null: it stays as it was
		};

		// Shared while a pipeline is made from the loaded shaders, exclusive while apply() replaces them.
		std::shared_mutex shaders_mutex;

		// Every live pipeline, and the shaders whose current sources do not compile.
		std::mutex registry_mutex;
		std::vector<std::weak_ptr<PipelineStateBase>> pipelines;
		std::set<const void*> broken;

		// Used by update() until `ready`, by apply() from then on.
		std::mutex update_mutex;
		std::map<std::filesystem::path, std::filesystem::file_time_type> files;
		std::set<const void*> watched;
		std::map<const void*, std::shared_ptr<ShaderUpdate>> updates;
		PipelineChanges changes;
		std::map<PipelineStateBase*, PipelineUpdate> pipeline_updates;
		std::atomic<bool> ready = false;

		// Checked against the sources at all: off until the first update(), for programs that never reload.
		std::atomic<bool> enabled = false;
		// There is something to build without a file having changed.
		std::atomic<bool> pending = false;

		std::atomic<uint64_t> files_version = 0;
		std::atomic<bool> stopping = false;
		std::mutex wake_mutex;
		std::condition_variable wake;
		std::thread watcher;

		void watch();
		bool sleep(std::chrono::milliseconds time);

		template<class F> void for_each_shader(F&& f);
		bool find_changed_files();
		bool compile_changed_shaders();
		void build_pipelines();
		void build(const std::vector<std::shared_ptr<PipelineStateBase>>& list);
		void run_parallel(std::vector<std::function<void()>> tasks);

		std::vector<std::shared_ptr<PipelineStateBase>> get_pipelines();
		bool is_affected(const PipelineStateBase& pipeline) const;
		bool is_broken(const PipelineStateBase& pipeline);
		bool shaders_match(std::initializer_list<const PipelineStateBase*> parts);

	public:
		PipelineReload();
		~PipelineReload();

		// Builds a new pipeline and keeps it up to date from then on. Left unbuilt when its shaders do not belong
		// together at the moment; the reload builds it once they do.
		void create(const std::shared_ptr<PipelineStateBase>& pipeline);

		// Whether the shaders of both are from the same version of the files they share.
		bool can_link(const StateObject& pipeline, const StateObject& collection);

		// A thread that calls update() when a shader file changes. Does nothing without a shader compiler.
		void start();
		void stop();

		// Compiles the shaders whose files have changed and builds their pipelines. True when apply() has work.
		bool update();

		// Grows whenever a file of a loaded shader has changed: time to try again what failed to compile.
		uint64_t get_files_version() const { return files_version; }

		// Call between frames, on the thread that renders them. True when pipelines were replaced. Waits for nothing: while
		// a pipeline is being created it leaves the work for the next call.
		bool apply();
	};
}
