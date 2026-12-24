// No "module" declaration — this TU belongs to the global module.
// That gives the three getInstance() specialisations below standard COMDAT
// keys visible from every named module, so all cereal binding maps and
// PolymorphicCasters always resolve to one shared instance regardless of
// which module calls getInstance().
#include "cereal_includes.h"

namespace cereal { namespace detail {

    template<>
    PolymorphicCasters& StaticObject<PolymorphicCasters>::getInstance()
    {
        static PolymorphicCasters t;
        return t;
    }

    template<>
    InputBindingMap<BinaryInputArchive>&
        StaticObject<InputBindingMap<BinaryInputArchive>>::getInstance()
    {
        static InputBindingMap<BinaryInputArchive> t;
        return t;
    }

    template<>
    OutputBindingMap<BinaryOutputArchive>&
        StaticObject<OutputBindingMap<BinaryOutputArchive>>::getInstance()
    {
        static OutputBindingMap<BinaryOutputArchive> t;
        return t;
    }

    // Keeps the shortest chain of casts between every two related types: a new pair can only add chains that go
    // from something above `base`, through the pair, to something below `derived`.
    void register_caster(std::type_index base, std::type_index derived, PolymorphicCaster const* caster)
    {
        using Path = std::vector<PolymorphicCaster const*>;

        const auto lock = StaticObject<PolymorphicCasters>::lock();
        auto& map = StaticObject<PolymorphicCasters>::getInstance().map;

        std::vector<std::pair<std::type_index, Path>> above = { { base, {} } }, below = { { derived, {} } };
        for (auto& [type, paths] : map)
            if (auto it = paths.find(base); it != paths.end())
                above.emplace_back(type, it->second);
        if (auto it = map.find(derived); it != map.end())
            for (auto& [type, path] : it->second)
                below.emplace_back(type, path);

        for (auto& [from, head] : above)
            for (auto& [to, tail] : below)
            {
                Path& path = map[from][to];
                if (!path.empty() && path.size() <= head.size() + 1 + tail.size())
                    continue;
                path = head;
                path.push_back(caster);
                path.insert(path.end(), tail.begin(), tail.end());
            }
    }

} }
