export module cereal;

export import "cereal_includes.h";
export import stl.core;

export using serialization_oarchive = cereal::BinaryOutputArchive;
export using serialization_iarchive = cereal::BinaryInputArchive;

// ---- Macro-free polymorphic caster registration ----
// Forces registration of a Base→Derived cast path in cereal's BFS table.
// Prefer CEREAL_REGISTER_POLYMORPHIC_RELATION + CEREAL_FORCE_REGISTER_RELATION
// in .cpp files for reliable static-init-time registration.
export template<class Base, class Derived>
inline bool cereal_poly_link() noexcept
{
	cereal::detail::StaticObject<
		cereal::detail::PolymorphicVirtualCaster<Base, Derived>
	>::getInstance();
	return true;
}
