#pragma once
// PSO class body-injection macros for HAL and all dependent projects.
// Included by HAL/Defines.h via forced include.

#ifndef GEN_KEY
#  define GEN_KEY(x, dir)  static inline const KeyGenerator<&Keys::x, dir> x;
#endif

#ifndef GEN_COMPUTE_PSO
#  define GEN_COMPUTE_PSO(name, ...)                                                  \
       using ptr      = std::shared_ptr<name>;                                        \
       using PSOState = HAL::ComputePipelineState;                                    \
       using SimplePSO = SimpleComputePSO;                                            \
       static constexpr std::string_view Name = #name;                                \
       static inline PSOIndex index;                                                  \
       using Modifier = PSOModifier<SimplePSO, Keys>;                                 \
       PSOComputeMap<Keys> psos;                                                      \
       PSOState::ptr get_pso(KeyPair<Keys> key = KeyPair<Keys>()) {                    \
           ASSERT(psos[key.get_key()]); return psos[key.get_key()];                   \
       };                                                                             \
       name(HAL::Device& device, Modifier modifier = nullptr)                         \
       {                                                                              \
           PSOBase::shuffle_pairs<name>([&](Keys& key) {                              \
               auto pso = init_pso(key, modifier);                                    \
               psos[key] = pso.create(device);                                        \
           } , ##__VA_ARGS__);                                                        \
       }                                                                              \
       name() = default;
#endif

#ifndef GEN_GRAPHICS_PSO
#  define GEN_GRAPHICS_PSO(name, ...)                                                 \
       using ptr      = std::shared_ptr<name>;                                        \
       using PSOState = HAL::PipelineState;                                           \
       using SimplePSO = SimpleGraphicsPSO;                                           \
       static constexpr std::string_view Name = #name;                                \
       static inline PSOIndex index;                                                  \
       using Modifier = PSOModifier<SimplePSO, Keys>;                                 \
       PSOVariantMap<Keys> psos;                                                      \
       PSOState::ptr get_pso(KeyPair<Keys> key = KeyPair<Keys>()) {                    \
           return psos.get(key.get_key());                                             \
       };                                                                             \
       name(HAL::Device& device, Modifier modifier = nullptr)                         \
           : name(device, PSOCreation::Eager, modifier)                               \
       {                                                                              \
       }                                                                              \
       name(HAL::Device& device, PSOCreation creation, Modifier modifier = nullptr)   \
       {                                                                              \
           const bool eager = creation == PSOCreation::Eager                          \
               || PSOBuildObserver::graphics();                                       \
           if (!eager) psos.make_lazy(device);                                        \
           PSOBase::shuffle_pairs<name>([&](Keys& key) {                              \
               auto pso = init_pso(key, modifier);                                    \
               if (eager) psos[key] = pso.create(device);                             \
               else psos.add_lazy(key, pso.make_desc(device));                        \
           } , ##__VA_ARGS__);                                                        \
       }                                                                              \
       name() = default;
#endif
