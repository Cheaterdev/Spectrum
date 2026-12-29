export module HAL:PSO;

import ppl;
import Core;
import :PipelineState;
import :RootSignature;
import :API.IndirectCommand;

using namespace concurrency;

export
{
struct Nullable
{
	static const bool value = true;

		SERIALIZE()
			{
			}
};

struct NonNullable
{
	static const bool value = false;
		SERIALIZE()
			{
			}
};

struct NoValue
{
	GEN_DEF_COMP(NoValue);

		SERIALIZE()
			{
			}
};

template<class T, class N, T ...Args>
struct KeyValue
{
	using Type = T;
	bool use;
	Type value;

	static inline const std::array<T, sizeof...(Args)> values = { Args... };

	template <class Wrapper = T>
	static std::vector<Wrapper> available()
	{
		if constexpr (N::value)
		{
			if constexpr (sizeof...(Args) == 0)
			{
				return std::vector<Wrapper>{Wrapper(false, Type()), Wrapper(true, Type())};
			}
			else
			{
				return std::vector<Wrapper>{Wrapper(false, Type()), Wrapper(true, Args)... };
			}
		}
		else
		{
			return std::vector<Wrapper>{ Wrapper(true, Args)... };
		}
	}

	KeyValue() :value(), use(false)
	{
	}

	void set(bool use, Type value)
	{
		this->use = use;
		if (!use) value = Type();
		this->value = value;

		if constexpr (sizeof...(Args) > 0)
		{
			if (use)
			{
				bool find = false;
				for (auto e : { Args... })
					if (e == value)
					{
						find = true;
						break;
					}

				ASSERT(find);
			}
		}
	}

	GEN_DEF_COMP(KeyValue);

	SERIALIZE()
	{
		ar& NVP(use);
		ar& NVP(value);
	}
};

template<class Keys>
struct KeyPair
{
	Keys keys;

	KeyPair() : keys() {}

	template<class Key>
	KeyPair(const Key& key) : keys() { key.modify(keys); }

	template<class Key>
	KeyPair& operator|(const Key& key)
	{
		key.modify(keys);
		return *this;
	};

	template<class Key>
	KeyPair& operator|=(const Key& key)
	{
		key.modify(keys);
		return *this;
	};

	Keys get_key()
	{
		return keys;
	}
};

template <class C, typename T>
T get_pointer_type(T C::* v);

template <class C, typename T>
C get_member_type(T C::* v);

template<auto Member>
struct Key
{
	using KeyType = decltype(get_pointer_type(Member));
	using KeysType = decltype(get_member_type(Member));
	using Type = typename KeyType::Type;
	using KeyPairType = KeyPair<KeysType>;

	bool use;
	Type value;
	Key() = delete;

	Key(bool use, Type value = Type()) :use(use), value(value)
	{
	};

	template <class OtherKey>
	KeyPairType operator|(const OtherKey& other) const
	{
		return KeyPairType(*this) | other;
	};

	void modify(KeysType& keys) const
	{
		(keys.*Member).set(use, value);
	}
};

template<auto Member, bool direct = true>
struct KeyGenerator
{
	using KeyType = decltype(get_pointer_type(Member));
	using KeysType = decltype(get_member_type(Member));
	using Type = typename KeyType::Type;
	using KeyPairType = KeyPair<KeysType>;

	KeyGenerator()
	{
	}

	Key<Member> use(bool v) const
	{
		return Key<Member>(v);
	}

	auto available() const
	{
		return KeyType::template  available<Key<Member>>();
	}

	Key<Member> operator()(Type v = Type(), bool use = true) const
	{
		if constexpr (direct)
		{
			return Key<Member>(use, v);
		}
		else
		{
			return Key<Member>(use, KeyType::values[v]);
		}
	};

	template <class OtherKey>
	KeyPairType operator|(const OtherKey& other) const
	{
		return KeyPairType(this->operator()()) | other;
	};
};

template<typename T> concept CanEnumToString =
requires (T t)
{
	std::string(magic_enum::enum_name(t));
};

template<typename T> concept CanToString =
requires (T t)
{
	std::to_string(t);
};

template<typename T> concept CanToStringSelf =
requires (T t)
{
	t.to_string();
};

// create() returns null for a PSO the device can't run -- a mesh/amplification
// stage without mesh shaders, or requires_raytracing (inline RayQuery; set from
// the .prism's [Requires = Raytracing]) without raytracing. Passes using such a
// PSO must be gated on the same feature; get_pso() asserts on the null entry
// of an eager set (a lazy one returns null, see PSOVariantMap).
struct SimpleComputePSO
{
	Layouts root_signature;
	HAL::ShaderHeader compute;
	std::string name;
	bool requires_raytracing = false;
	bool requires_tiled_depth = false;   // [Requires = TiledDepth]

	SimpleComputePSO(std::string name) :name(name)
	{
	}

	HAL::ComputePipelineState::ptr create(HAL::Device& device);
};

struct  SimpleGraphicsPSO
{
	Layouts root_signature;
	HAL::ShaderHeader pixel;
	HAL::ShaderHeader vertex;
	HAL::ShaderHeader geometry;
	HAL::ShaderHeader hull;
	HAL::ShaderHeader domain;
	HAL::ShaderHeader mesh;
	HAL::ShaderHeader amplification;

	std::vector<HAL::Format> rtv_formats;
	std::vector<HAL::RenderTarget> blend;
	std::string name;
	bool requires_raytracing = false;
	bool requires_tiled_depth = false;   // [Requires = TiledDepth]

	bool conservative;
	bool depth_write;
	bool enable_depth;
	HAL::Format ds;
	HAL::ComparisonFunc depth_func;
	HAL::CullMode cull;
	HAL::PrimitiveTopologyType topology;
	char stencil_read_mask = 0;
	char stencil_write_mask = 0;

	// Same trio as HAL::RasterizerState's own -- see its comment for what
	// these do vs. VSM's shader-side compare bias.
	int depth_bias = 0;
	float depth_bias_clamp = 0.0f;
	float slope_scaled_depth_bias = 0.0f;

	bool enable_stencil = false;
	HAL::ComparisonFunc stencil_func;
	HAL::StencilOp stencil_pass_op;

	SimpleGraphicsPSO(std::string name) :name(name)
	{
		ds = HAL::Format::UNKNOWN;
		conservative = false;
		depth_write = true;
		depth_func = HAL::ComparisonFunc::GREATER_EQUAL;
		cull = HAL::CullMode::Back;
		topology = HAL::PrimitiveTopologyType::TRIANGLE;
		enable_depth = true;
		stencil_func = HAL::ComparisonFunc::ALWAYS;
		stencil_pass_op = HAL::StencilOp::Replace;
	}

	HAL::PipelineState::ptr create(HAL::Device& device);

	// What create() builds the pipeline from (its shaders loaded), without creating it. Empty for a PSO the
	// device can't run, which is reported to the observer as Unsupported here.
	std::optional<HAL::PipelineStateDesc> make_desc(HAL::Device& device);
};

enum class PSOBuildResult
{
	Created,
	Unsupported,   // device lacks a feature the PSO requires (mesh shaders, ray queries, tiled depth)
	Failed         // shader compile or pipeline creation failed
};

// Lets offline tooling (spectrum_tool) see every PSO + key combination the
// engine builds, without the engine knowing about the tool. Unset in the game.
// Function-local so no dynamic-init static lives in the module interface.
struct PSOBuildObserver
{
	using Compute  = std::function<void(const SimpleComputePSO&, PSOBuildResult)>;
	using Graphics = std::function<void(const SimpleGraphicsPSO&, PSOBuildResult)>;

	static Compute& compute() { static Compute f; return f; }
	static Graphics& graphics() { static Graphics f; return f; }

	// Compile the shaders of PSOs the current device can't run (and then report
	// Unsupported), so a precompile pass covers every target's variants.
	static bool& compile_unsupported() { static bool v = false; return v; }
};

// Eager: every key variant's pipeline is created in the constructor (engine sets, tools, tests).
// Lazy: the constructor only prepares each variant's description; a variant's pipeline is created on the thread pool
// the first time get_pso() asks for it, and get_pso() returns null until it is built.
// A set constructed while PSOBuildObserver::graphics() is set is eager either way, so the tool sees every variant.
enum class PSOCreation
{
	Eager,
	Lazy
};

// One key variant of a lazily created graphics PSO set (see PSOVariantMap). Its description is complete (shaders
// loaded), so any variant can be created later on a device without a shader compiler.
class PSOVariant : public std::enable_shared_from_this<PSOVariant>
{
	enum class Status : int
	{
		Idle,
		Queued,        // a pool task will create it, unless create_now() gets there first
		Creating,
		Created,       // `pso` is set; built unless its shaders are still compiling or the creation failed
		Unavailable    // the device can't run it, or the creation threw
	};

	HAL::Device& device;
	HAL::PipelineState::ptr pso;   // written once, before `status` becomes Created (release); read after (acquire)
	std::atomic<Status> status = Status::Idle;

	void create();

public:
	// Null for a variant the device can't run that has nothing to save either (see SimpleGraphicsPSO::make_desc).
	const std::optional<HAL::PipelineStateDesc> desc;

	PSOVariant(HAL::Device& device, std::optional<HAL::PipelineStateDesc> desc);

	bool idle() const { return status.load(std::memory_order_acquire) == Status::Idle; }

	// Queues the creation on the asset lane if nothing has started it. Never waits. True if this call queued it.
	bool start();

	// Creates it on this thread unless another thread already is (then waits for that one).
	void create_now();

	// The pipeline if it is built, otherwise null. Never waits.
	HAL::PipelineState::ptr get_built() const;

	// Nothing more to wait for: built, or never will be (unavailable).
	bool settled() const;

	// Bumped after every variant creation finishes (built or not), process-wide.
	static std::atomic<uint64_t>& created_count() { static std::atomic<uint64_t> c = 0; return c; }
};

// For a consumer that caches what it draws (static voxels, shadow pages): remembers that a draw was skipped because
// its variant was not built, and says once a variant has been created since, so the cached work is redone then and
// not every frame.
class PSOSkipRecord
{
	static constexpr uint64_t none = ~0ull;
	std::atomic<uint64_t> skipped_at = none;

public:
	// Read before asking for the variant: a creation that finishes after the request then always moves the count.
	static uint64_t now() { return PSOVariant::created_count().load(std::memory_order_acquire); }

	void skipped(uint64_t seen)
	{
		auto at = skipped_at.load(std::memory_order_relaxed);
		while (seen < at && !skipped_at.compare_exchange_weak(at, seen, std::memory_order_acq_rel)) {}
	}

	// True once per skip record, when a variant has been created after the earliest skip.
	bool take_redo()
	{
		auto at = skipped_at.load(std::memory_order_acquire);
		if (at == none || now() == at)
			return false;
		return skipped_at.compare_exchange_strong(at, none, std::memory_order_acq_rel);
	}
};

// The callback a PSO set's constructor runs on every variant. Refers to the caller's lambda: only valid during the call.
// Not a std::function because HAL.ixx, which all of RenderSystem waits for, would compile one more for every PSO.
template<class SimplePSO, class Keys>
class PSOModifier
{
	const void* object = nullptr;
	void (*call)(const void*, SimplePSO&, Keys&) = nullptr;

public:
	PSOModifier(std::nullptr_t) {}

	template<class F> requires (!std::same_as<F, PSOModifier>)
	PSOModifier(const F& f)
		: object(&f), call([](const void* o, SimplePSO& pso, Keys& keys) { (*static_cast<const F*>(o))(pso, keys); })
	{
	}

	explicit operator bool() const { return call != nullptr; }
	void operator()(SimplePSO& pso, Keys& keys) const { call(object, pso, keys); }
};

// The std::map<Keys, Value> of a PSO set, held without naming the map type in a member: a std::map member of each of
// the ~190 generated PSO types is compiled again in HAL.ixx (see PSOModifier).
template<class Keys, class Value>
class PSOKeyMap
{
	std::shared_ptr<void> data;

public:
	PSOKeyMap() : data(std::make_shared<std::map<Keys, Value>>()) {}
	PSOKeyMap(const PSOKeyMap&) = delete;
	PSOKeyMap& operator=(const PSOKeyMap&) = delete;

	std::map<Keys, Value>& get() const { return *static_cast<std::map<Keys, Value>*>(data.get()); }
};

// `psos` of GEN_COMPUTE_PSO.
template<class Keys>
class PSOComputeMap
{
	PSOKeyMap<Keys, HAL::ComputePipelineState::ptr> map;

public:
	HAL::ComputePipelineState::ptr& operator[](const Keys& key) { return map.get()[key]; }

	auto archive() { return HAL::wrap(map.get()); }
};

struct PSOVariantEntry
{
	HAL::PipelineState::ptr pso;              // eager
	std::shared_ptr<PSOVariant> variant;      // lazy
};

// The key variants of one graphics PSO set (`psos` of GEN_GRAPHICS_PSO). An eager map holds created pipelines and
// get_pso() asserts on a missing one, as before. A lazy map holds a PSOVariant per key.
//
// Threading: the map's structure is filled by the constructor or the deserializer, before the set is shared, and
// never changes after; everything a draw thread touches afterwards is the variants' atomics.
template<class Keys>
class PSOVariantMap
{
	using Entry = PSOVariantEntry;

	PSOKeyMap<Keys, Entry> map;
	HAL::Device* lazy_device = nullptr;

	// Every key a draw has asked for, over all sets of this type: what a set that loads later warms up, so the
	// variants this session draws with exist before its first draw.
	struct UsedKeys
	{
		std::mutex m;
		std::set<Keys> keys;
	};
	static UsedKeys& used() { static UsedKeys u; return u; }

	static std::vector<Keys> used_keys()
	{
		auto& u = used();
		std::lock_guard<std::mutex> g(u.m);
		return std::vector<Keys>(u.keys.begin(), u.keys.end());
	}

	static const HAL::PipelineStateDesc* saved_desc(const Entry& e)
	{
		if (e.variant)
			return e.variant->desc ? &*e.variant->desc : nullptr;
		return e.pso ? &e.pso->desc : nullptr;
	}

public:
	// Eager maps only (a set filled by hand, like the material preview's).
	HAL::PipelineState::ptr& operator[](const Keys& key) { return map.get()[key].pso; }

	void make_lazy(HAL::Device& device) { lazy_device = &device; }

	void add_lazy(const Keys& key, std::optional<HAL::PipelineStateDesc> desc)
	{
		map.get()[key].variant = std::make_shared<PSOVariant>(*lazy_device, std::move(desc));
	}

	// Lazy: the built pipeline, or null after starting its creation. Never waits.
	HAL::PipelineState::ptr get(const Keys& key) const
	{
		auto& entries = map.get();
		auto it = entries.find(key);
		if (!lazy_device)
		{
			ASSERT(it != entries.end() && it->second.pso);
			return it != entries.end() ? it->second.pso : nullptr;
		}

		if (it == entries.end())
			return nullptr;

		auto& variant = *it->second.variant;
		if (auto pso = variant.get_built())
			return pso;

		if (variant.idle())
		{
			PROFILE(L"pso_variant_request");
			if (variant.start())
			{
				auto& u = used();
				std::lock_guard<std::mutex> g(u.m);
				u.keys.insert(key);
			}
		}
		return nullptr;
	}

	// Starts the variants draws have asked for (in any set of this type) and, with_default, the default key's.
	// True when all of those are settled. An eager map: all_settled().
	bool warm(bool with_default) const
	{
		if (!lazy_device)
			return all_settled();

		auto keys = used_keys();
		if (with_default)
			keys.push_back(Keys());

		auto& entries = map.get();
		bool ready = true;
		for (auto& key : keys)
		{
			auto it = entries.find(key);
			if (it == entries.end())
				continue;
			it->second.variant->start();
			ready = it->second.variant->settled() && ready;
		}
		return ready;
	}

	// Every variant settled; starts the ones nothing has started.
	bool all_settled() const
	{
		bool ready = true;
		for (auto& [key, e] : map.get())
		{
			if (e.variant)
			{
				e.variant->start();
				ready = e.variant->settled() && ready;
			}
			else
				ready = (!e.pso || e.pso->is_built()) && ready;
		}
		return ready;
	}

	// Every variant created now, on this thread (tools, tests, the eager A/B setting). No-op for an eager map.
	void build_all()
	{
		for (auto& [key, e] : map.get())
			if (e.variant)
				e.variant->create_now();
	}

	// Same archive layout as HAL::WrapperMap: a count, then (description, key) per variant. Loading creates no
	// pipeline; the loaded map is lazy.
	template<class Archive>
	void serialize_entries(Archive& ar)
	{
		auto& entries = map.get();
		IF_LOAD()
		{
			HAL::Device* dev = nullptr;
			if constexpr (requires { cereal::get_user_data<universal_context>(ar); })
				dev = cereal::get_user_data<universal_context>(ar).template get_context<HAL::Device*>();
			ASSERT(dev);

			entries.clear();
			lazy_device = dev;

			uint size;
			ar& NVP(size);
			for (uint i = 0; i < size; i++)
			{
				HAL::PipelineStateDesc desc;
				ar& NVP(desc);
				Keys k;
				ar& NVP(k);
				entries[k].variant = std::make_shared<PSOVariant>(*dev, std::move(desc));
			}
		}
		else
		{
			uint size = 0;
			for (auto& [k, e] : entries)
				if (saved_desc(e))
					size++;
			ar& NVP(size);

			for (auto& [k, e] : entries)
				if (auto desc = saved_desc(e))
				{
					ar& NP("v->desc", *desc);
					ar& NVP(k);
				}
		}
	}
};

template<class Keys>
struct PSOVariantMapArchive
{
	PSOVariantMap<Keys>& map;

	SERIALIZE()
	{
		map.serialize_entries(ar);
	}
};

// The generated sets serialize `wrap(psos)`.
template<class Keys>
auto wrap(PSOVariantMap<Keys>& map)
{
	return PSOVariantMapArchive<Keys>{ map };
}

template<class Keys>
auto wrap(PSOComputeMap<Keys>& map)
{
	return map.archive();
}

template <auto Member, auto ... Args>
struct ShaderDefine
{
	const char* str;
	ShaderDefine(const char* str) :str(str)
	{
	}
	template<class PSO, auto Shader>
	void apply_one(PSO& pso, HAL::ShaderMacro& m) const
	{
		(pso.*Shader).macros.emplace_back(m);
	}
	template<class PSO, class K>
	auto get_value(PSO& pso, K& keys) const
	{
		return (keys.*Member).value;
	}
	template<class PSO, class K>
	void apply(PSO& pso, K& keys) const
	{
		if ((keys.*Member).use)
		{
			HAL::ShaderMacro m;

			using KeyType = std::remove_cvref_t<decltype(keys.*Member)>;
			using ValueType = std::remove_cvref_t<decltype((keys.*Member).value)>;

			// A key that lists no values is an on/off switch: use(true) leaves its value at the default 0, which would define
			// the macro as 0 and make a plain `#if X` false while `#ifdef X` is true. On defines it as 1; off defines nothing.
			if constexpr (std::is_integral_v<ValueType> && KeyType::values.size() == 0)
				m = { std::string(str), (keys.*Member).value ? std::to_string((keys.*Member).value) : std::string("1") };
			else if constexpr (CanEnumToString<decltype((keys.*Member).value)>)
				m = { std::string(str), std::string(magic_enum::enum_name((keys.*Member).value)) };
			else if constexpr (CanToString<decltype((keys.*Member).value)>)
				m = { std::string(str), std::to_string((keys.*Member).value) };
			else if constexpr (CanToStringSelf<decltype((keys.*Member).value)>)
				m = { std::string(str), (keys.*Member).value.to_string() };
			else
				m = { std::string(str), "1" };

			(apply_one<PSO, Args>(pso, m), ...);

			pso.name += std::string("_") + m.name + "_" + m.value;
		}
	}
};

class PSOBase;

// Where a PSO type is found in the EnginePSOHolder of every device. Each generated PSO type has one (T::index),
// filled in when the PSOSet listing the type is made.
struct PSOIndex
{
	static constexpr uint unregistered = ~0u;

	uint set = unregistered;
	uint item = unregistered;
};

// One PSO of a set on one device.
struct PSOSlot
{
	enum class Status : int
	{
		Queued,      // a pool task will build it, unless a thread that needs it gets there first
		Building,
		Built,
		Failed,      // `error` is what its constructor threw
		Cancelled
	};

	std::shared_ptr<PSOBase> pso;       // `pso` and `error` are written once, before `status` leaves Building (release)
	std::exception_ptr error;
	std::atomic<Status> status = Status::Queued;
};

class PSOBase
{
public:
	using ptr = std::shared_ptr<PSOBase>;
protected:
	template<class F, class K, class T>
	static void gen_pairs(const F& f, K& k, const T& t)
	{
		for (auto e : t.available())
		{
			k |= e;
			f(k);
		}
	}

	template<class F, class K, class T, class ...Args>
	static void gen_pairs(const F& f, K& k, const T& t, const Args&...args)
	{
		gen_pairs([&](K k)
			{
			gen_pairs(f, k, args...);
			}, k, t);
	}

	template<class P, class F, class T, class ...Args>
	static void shuffle_pairs(const F& f, const T& t, const Args&...args)
	{
		typename T::KeyPairType keys;
		gen_pairs([f](auto k)
			{
			auto key = k.get_key();
			f(key);
			}, keys, t, args...);
	}

	template<class P,class F>
	static void shuffle_pairs(const F& f)
	{
		typename P::Keys keys;
		f(keys);
	}

public:
	template <class T>
	static ptr create(HAL::Device& device) { return std::make_shared<T>(device); }
};

// A list of PSO types that are built together. Prism generates one function per set that returns it as a static, so
// there is one PSOSet per process and T::index means the same on every device.
class PSOSet
{
public:
	struct Item
	{
		std::string_view name;
		PSOIndex* index;
		PSOBase::ptr(*create)(HAL::Device&);
	};

	template<class T>
	static Item item() { return { T::Name, &T::index, &PSOBase::create<T> }; }

	PSOSet(std::string_view name, std::vector<Item> items);
	PSOSet(const PSOSet&) = delete;
	PSOSet& operator=(const PSOSet&) = delete;

	const std::string name;
	const std::vector<Item> items;
	const uint position;   // in EnginePSOHolder::sets
};

// A PSOSet being built, or already built, on one device. A thread that needs a PSO nobody has started builds it itself
// instead of waiting for the queued task: that task may sit behind the very worker that would wait for it.
class PSOSetBuild : public std::enable_shared_from_this<PSOSetBuild>
{
	HAL::Device& device;
	std::vector<PSOSlot> slots;
	std::atomic<uint> finished_count = 0;
	std::atomic<std::chrono::steady_clock::time_point> started;

	// Returns when the PSO is built, failed or cancelled.
	PSOSlot::Status finish(uint item);
	void build(uint item);

public:
	const PSOSet& set;

	PSOSetBuild(HAL::Device& device, const PSOSet& set);

	// Queues every PSO on the thread pool.
	void start(task_priority priority);

	// Returns when every PSO of the set is built. Throws what a failed one threw.
	void wait();

	// PSOs that are built or have failed; the set is ready when that is all of them.
	uint finished() const { return finished_count.load(std::memory_order_acquire); }
	bool ready() const { return finished() == slots.size(); }

	// Drops what has not started and returns when nothing is being built any more.
	void cancel();

	// The PSO, building or waiting for it if it is not there yet.
	PSOBase& get(uint item);
};

class EngineRootLayoutHolder
{
	enum_array<Layouts, HAL::RootLayout::ptr> signatures;

public:
	void init(HAL::Device& device);

	HAL::RootLayout::ptr get_signature(Layouts l)
	{
		return signatures[l];
	}
};

class EnginePSOHolder
{
public:
	static constexpr uint max_sets = 64;

private:
	// Fixed size: a set can be added while another thread gets PSOs from the ones already there.
	std::array<std::shared_ptr<PSOSetBuild>, max_sets> sets;
	enum_array<IndirectCommands, HAL::IndirectCommand> commands;

public:
	~EnginePSOHolder() { cancel(); }

	void init(HAL::Device& device);

	// Makes the set's PSOs available; call start() on the result to have them built, or each is built when first needed.
	// The generated sets are in PSOSets::.
	PSOSetBuild& add(HAL::Device& device, const PSOSet& set);

	PSOSetBuild& get_build(const PSOSet& set) { return *sets[set.position]; }

	struct Progress
	{
		uint finished = 0;   // see PSOSetBuild::finished()
		uint total = 0;
	};

	// These cover every set added so far; see PSOSetBuild.
	void wait();
	Progress progress() const;
	void cancel();

	template<class T>
	typename T::PSOState::ptr get_pso(KeyPair<typename T::Keys> k = KeyPair<typename T::Keys>())
	{
		ASSERT(T::index.set != PSOIndex::unregistered && sets[T::index.set]);
		return static_cast<T&>(sets[T::index.set]->get(T::index.item)).get_pso(k);
	}

	HAL::IndirectCommand& get_command(IndirectCommands command)
	{
		return commands[command];
	}
};
}
