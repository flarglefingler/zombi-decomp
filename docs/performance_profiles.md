# The main thread's hot spots, per scene

The CPU profiles behind [performance_report.md](performance_report.md), section 4. Each table is one scene's main thread sampled by macOS `sample` (every millisecond, 12 s) while the benchmark's frames ran at 2000 x 1300 on a quiet machine (`tools/perf_bench.py --sample`; 2026-11-13, commit 5ff5384a plus the benchmark's instrumentation, before any optimisation). **self** is the time in the function itself, **inclusive** the time in it and what it calls (a function that calls itself is counted once). `snd::Mixer::render` is on the audio thread in the game and on the main thread in the offscreen loop; `app::bench` and the `hook*` blocks are the benchmark's own wrappers. Names are the symbols' own; a name shared by identical folded functions (`io::Input const*&` for any `vector<T*>::emplace_back`) shows one of them. The raw `sample` reports are in `out/perf/raw/` on the machine that ran them.

Regenerate with `tools/perf_bench.py --profile-md out/perf/<label>.json`.

## safehouse

Safe House room, generator on, torch lit, walking and looking around. 5878 samples of the main thread (1 ms apart), 2000x1300.

| self | function | | inclusive | function |
|---:|---|---|---:|---|
| 7.6% | `snd::Mixer::render(float*, unsigned int)` | | 53.0% | `(anonymous namespace)::Viewer::update(float, platform::Input const&)` |
| 6.2% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` | | 34.4% | `render::Renderer::submitOffscreenFrame(unsigned int, unsigned int, std` |
| 4.1% | `_platform_memmove` | | 33.9% | `(anonymous namespace)::Viewer::render(void*, void*, unsigned int, unsi` |
| 4.1% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` | | 33.9% | `render::Renderer::Impl::encode(id<MTLCommandBuffer>, MTLRenderPassDesc` |
| 3.4% | `std::type_info::operator==[abi:nqe220106](std::type_info const&) const` | | 31.6% | `render::Renderer::Impl::encodeView(id<MTLCommandBuffer>, MTLRenderPass` |
| 3.4% | `mach_msg2_trap` | | 26.6% | `Host::Tools::PlayerSession::frameRun(float, io::Input const&)` |
| 2.5% | `fire::as::TimelineScripts::runFrame()` | | 10.3% | `snd::Mixer::render(float*, unsigned int)` |
| 1.8% | `mot::BroadPhase::update()` | | 10.2% | `render::Renderer::Impl::collectVisualItems(float)` |
| 1.6% | `_platform_memset` | | 9.5% | `wor::Objects::pass(float, bool)` |
| 1.5% | `__cxxabiv1::(anonymous namespace)::dyn_cast_try_downcast(void const*, ` | | 9.4% | `render::Renderer::Impl::encodeScene(id<MTLCommandBuffer>, render::Came` |
| 1.4% | `write` | | 8.1% | `render::Renderer::Impl::drawItem(id<MTLRenderCommandEncoder>, render::` |
| 1.3% | `k3d::MatAnimLayer::update(float, k3d::VisualModifier const*)` | | 7.6% | `render::Renderer::setRenderParams(k3d::RenderParamsManager::View const` |
| 1.3% | `mach_continuous_time` | | 7.5% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` |
| 1.2% | `???` | | 7.4% | `render::Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer>, render:` |
| 1.2% | `app::bench::(anonymous namespace)::hook(unsigned int, unsigned long, u` | | 6.9% | `obj::GameObject::apply(float)` |
| 1.1% | `__cxxabiv1::__si_class_type_info::search_above_dst(__cxxabiv1::__dynam` | | 6.5% | `__dynamic_cast` |
| 1.1% | `mot::ShapeMesh::castRay(mot::QueryRecord const&, std::vector<mot::Shap` | | 5.1% | `-[AGXG16GFamilyDevice newBufferWithBytes:length:options:]` |
| 1.1% | `__cxxabiv1::(anonymous namespace)::dyn_cast_slow(void const*, void con` | | 4.9% | `-[AGXBuffer initWithDevice:length:options:isSuballocDisabled:pinnedGPU` |
| 1.1% | `__cxxabiv1::__si_class_type_info::search_below_dst(__cxxabiv1::__dynam` | | 4.9% | `-[AGXBuffer(Internal) initWithDevice:length:options:isSuballocDisabled` |
| 1.1% | `AGX::RenderContext<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::H` | | 4.9% | `-[AGXBuffer(Internal) initWithDevice:length:alignment:options:isSuball` |
| 1.1% | `std::enable_if<true, void>::type AGX::RenderContext<AGX::HAL200::Encod` | | 4.9% | `-[AGXBuffer(Internal) initWithDevice:length:alignment:pointerTag:optio` |
| 1.1% | `iokit_user_client_trap` | | 4.5% | `(anonymous namespace)::pcPlayerVisuals(Host::Tools::PlayerSession const&, un` |
| 1.0% | `_xzm_free_main` | | 4.4% | `wor::Objects::renderUpdate(float, core::Vec3)` |
| 1.0% | `mot::BroadPhase::test(mot::Body const&, mot::Body const&, unsigned int` | | 4.1% | `_platform_memmove` |
| 1.0% | `objc_msgSend` | | 4.1% | `-[IOGPUMetalBuffer initWithPrimaryBuffer:heapIndex:bufferIndex:bufferO` |

## horde

Front Gates, the lockpick horde's waves running (check_horde_trigger.py), the zombies after the player. 7463 samples of the main thread (1 ms apart), 2000x1300.

| self | function | | inclusive | function |
|---:|---|---|---:|---|
| 6.6% | `snd::Mixer::render(float*, unsigned int)` | | 62.2% | `(anonymous namespace)::Viewer::update(float, platform::Input const&)` |
| 4.9% | `_platform_memmove` | | 36.7% | `Host::Tools::PlayerSession::frameRun(float, io::Input const&)` |
| 4.3% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` | | 26.0% | `render::Renderer::submitOffscreenFrame(unsigned int, unsigned int, std` |
| 3.9% | `mot::BroadPhase::update()` | | 25.7% | `(anonymous namespace)::Viewer::render(void*, void*, unsigned int, unsi` |
| 3.6% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` | | 25.7% | `render::Renderer::Impl::encode(id<MTLCommandBuffer>, MTLRenderPassDesc` |
| 3.5% | `mot::BroadPhase::test(mot::Body const&, mot::Body const&, unsigned int` | | 23.8% | `render::Renderer::Impl::encodeView(id<MTLCommandBuffer>, MTLRenderPass` |
| 3.4% | `std::type_info::operator==[abi:nqe220106](std::type_info const&) const` | | 14.1% | `wor::Objects::pass(float, bool)` |
| 3.1% | `fire::as::TimelineScripts::runFrame()` | | 10.9% | `obj::GameObject::apply(float)` |
| 2.6% | `mach_msg2_trap` | | 9.9% | `motion::Physics::update(float)` |
| 1.8% | `mot::ShapeMesh::castRay(mot::QueryRecord const&, std::vector<mot::Shap` | | 9.8% | `motion::PhysicsWorld::step(float)` |
| 1.6% | `__cxxabiv1::(anonymous namespace)::dyn_cast_try_downcast(void const*, ` | | 9.1% | `snd::Mixer::render(float*, unsigned int)` |
| 1.4% | `wor::Objects::levelObject(unsigned int, bool)` | | 8.8% | `render::Renderer::Impl::encodeScene(id<MTLCommandBuffer>, render::Came` |
| 1.4% | `_platform_memset` | | 8.4% | `mot::World::step(float)` |
| 1.3% | `__cxxabiv1::__si_class_type_info::search_above_dst(__cxxabiv1::__dynam` | | 7.9% | `render::Renderer::Impl::collectVisualItems(float)` |
| 1.2% | `mot::castRayWorld(mot::World const&, core::Vec3, core::Vec3, float, un` | | 7.8% | `mot::World::collide()` |
| 1.2% | `__dynamic_cast` | | 7.5% | `mot::BroadPhase::update()` |
| 1.2% | `wor::Objects::loadedObject(unsigned int) const` | | 7.3% | `__dynamic_cast` |
| 1.1% | `k3d::MatAnimLayer::update(float, k3d::VisualModifier const*)` | | 4.9% | `_platform_memmove` |
| 1.1% | `???` | | 4.6% | `render::Renderer::setRenderParams(k3d::RenderParamsManager::View const` |
| 1.1% | `__cxxabiv1::__si_class_type_info::search_below_dst(__cxxabiv1::__dynam` | | 4.5% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` |
| 1.0% | `__cxxabiv1::(anonymous namespace)::dyn_cast_slow(void const*, void con` | | 4.5% | `-[AGXG16GFamilyDevice newBufferWithBytes:length:options:]` |
| 1.0% | `k3d::ProbeCloud::sample(core::Vec3, float*) const` | | 4.3% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` |
| 1.0% | `mach_continuous_time` | | 4.3% | `act::Modifier::apply(float)` |
| 1.0% | `write` | | 4.1% | `(anonymous namespace)::pcPlayerVisuals(Host::Tools::PlayerSession const&, un` |
| 1.0% | `edge::Animation::keyInterpolate(edge::Animation::Frame const&, int, un` | | 4.0% | `fire::Manager::advance(float)` |

## circus

Church Circus arena, the first wave in the ring (circus_arena_flares up to the waves). 6828 samples of the main thread (1 ms apart), 2000x1300.

| self | function | | inclusive | function |
|---:|---|---|---:|---|
| 9.1% | `snd::Mixer::render(float*, unsigned int)` | | 47.1% | `(anonymous namespace)::Viewer::update(float, platform::Input const&)` |
| 8.6% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` | | 37.3% | `render::Renderer::submitOffscreenFrame(unsigned int, unsigned int, std` |
| 4.7% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` | | 37.0% | `(anonymous namespace)::Viewer::render(void*, void*, unsigned int, unsi` |
| 3.7% | `_platform_memmove` | | 37.0% | `render::Renderer::Impl::encode(id<MTLCommandBuffer>, MTLRenderPassDesc` |
| 3.6% | `mot::BroadPhase::update()` | | 35.2% | `render::Renderer::Impl::encodeView(id<MTLCommandBuffer>, MTLRenderPass` |
| 3.4% | `std::type_info::operator==[abi:nqe220106](std::type_info const&) const` | | 23.1% | `Host::Tools::PlayerSession::frameRun(float, io::Input const&)` |
| 3.3% | `mot::BroadPhase::test(mot::Body const&, mot::Body const&, unsigned int` | | 16.4% | `render::Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer>, render:` |
| 1.9% | `_platform_memset` | | 12.2% | `snd::Mixer::render(float*, unsigned int)` |
| 1.7% | `fire::as::TimelineScripts::runFrame()` | | 11.6% | `render::Renderer::Impl::drawItem(id<MTLRenderCommandEncoder>, render::` |
| 1.6% | `AGX::RenderContext<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::H` | | 8.6% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` |
| 1.5% | `__cxxabiv1::(anonymous namespace)::dyn_cast_try_downcast(void const*, ` | | 8.5% | `motion::Physics::update(float)` |
| 1.2% | `objc_msgSend` | | 8.3% | `motion::PhysicsWorld::step(float)` |
| 1.2% | `__cxxabiv1::(anonymous namespace)::dyn_cast_slow(void const*, void con` | | 7.7% | `render::Renderer::Impl::encodeScene(id<MTLCommandBuffer>, render::Came` |
| 1.2% | `mach_msg2_trap` | | 7.6% | `mot::World::step(float)` |
| 1.2% | `__cxxabiv1::__si_class_type_info::search_above_dst(__cxxabiv1::__dynam` | | 7.1% | `mot::World::collide()` |
| 1.2% | `MTLResourceListAddResource` | | 6.9% | `mot::BroadPhase::update()` |
| 1.2% | `__open` | | 6.8% | `__dynamic_cast` |
| 1.1% | `???` | | 6.7% | `wor::Objects::pass(float, bool)` |
| 1.1% | `__cxxabiv1::__si_class_type_info::search_below_dst(__cxxabiv1::__dynam` | | 5.8% | `-[AGXG16GFamilyRenderContext drawIndexedPrimitives:indexCount:indexTyp` |
| 1.1% | `__dynamic_cast` | | 5.5% | `render::Renderer::setRenderParams(k3d::RenderParamsManager::View const` |
| 1.1% | `std::enable_if<true, void>::type AGX::RenderContext<AGX::HAL200::Encod` | | 5.5% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` |
| 0.9% | `skl::Skeleton::find(unsigned int) const` | | 5.2% | `render::Renderer::Impl::updateShadowCasters()` |
| 0.9% | `mot::ShapeMesh::castRay(mot::QueryRecord const&, std::vector<mot::Shap` | | 4.8% | `AGX::RenderContext<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::H` |
| 0.9% | `wor::Objects::loadedObject(unsigned int) const` | | 4.6% | `obj::GameObject::apply(float)` |
| 0.8% | `render::Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer>, render:` | | 3.8% | `-[AGXG16GFamilyCommandBuffer renderCommandEncoderWithDescriptor:]` |

## nursery

Nursery, night, the lights and the swamp water. 7074 samples of the main thread (1 ms apart), 2000x1300.

| self | function | | inclusive | function |
|---:|---|---|---:|---|
| 11.0% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` | | 50.0% | `(anonymous namespace)::Viewer::update(float, platform::Input const&)` |
| 5.4% | `snd::Mixer::render(float*, unsigned int)` | | 40.4% | `render::Renderer::submitOffscreenFrame(unsigned int, unsigned int, std` |
| 5.1% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` | | 40.1% | `(anonymous namespace)::Viewer::render(void*, void*, unsigned int, unsi` |
| 4.8% | `mot::BroadPhase::update()` | | 40.1% | `render::Renderer::Impl::encode(id<MTLCommandBuffer>, MTLRenderPassDesc` |
| 4.7% | `mot::BroadPhase::test(mot::Body const&, mot::Body const&, unsigned int` | | 38.5% | `render::Renderer::Impl::encodeView(id<MTLCommandBuffer>, MTLRenderPass` |
| 3.4% | `_platform_memmove` | | 28.7% | `Host::Tools::PlayerSession::frameRun(float, io::Input const&)` |
| 3.3% | `std::type_info::operator==[abi:nqe220106](std::type_info const&) const` | | 17.8% | `render::Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer>, render:` |
| 1.9% | `AGX::RenderContext<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::H` | | 12.7% | `render::Renderer::Impl::drawItem(id<MTLRenderCommandEncoder>, render::` |
| 1.6% | `fire::as::TimelineScripts::runFrame()` | | 11.0% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` |
| 1.6% | `__cxxabiv1::(anonymous namespace)::dyn_cast_try_downcast(void const*, ` | | 11.0% | `motion::Physics::update(float)` |
| 1.3% | `MTLResourceListAddResource` | | 10.8% | `wor::Objects::pass(float, bool)` |
| 1.3% | `__cxxabiv1::__si_class_type_info::search_above_dst(__cxxabiv1::__dynam` | | 10.7% | `motion::PhysicsWorld::step(float)` |
| 1.3% | `wor::Objects::loadedObject(unsigned int) const` | | 10.0% | `mot::World::step(float)` |
| 1.3% | `mach_msg2_trap` | | 9.8% | `mot::World::collide()` |
| 1.3% | `__dynamic_cast` | | 9.6% | `mot::BroadPhase::update()` |
| 1.2% | `???` | | 8.5% | `render::Renderer::Impl::encodeScene(id<MTLCommandBuffer>, render::Came` |
| 1.1% | `__cxxabiv1::__si_class_type_info::search_below_dst(__cxxabiv1::__dynam` | | 7.2% | `obj::GameObject::apply(float)` |
| 1.0% | `std::enable_if<true, void>::type AGX::RenderContext<AGX::HAL200::Encod` | | 7.1% | `__dynamic_cast` |
| 0.9% | `_platform_memset` | | 6.9% | `snd::Mixer::render(float*, unsigned int)` |
| 0.9% | `objc_msgSend` | | 6.9% | `-[AGXG16GFamilyRenderContext drawIndexedPrimitives:indexCount:indexTyp` |
| 0.8% | `mot::ShapeMesh::castRay(mot::QueryRecord const&, std::vector<mot::Shap` | | 6.5% | `render::Renderer::Impl::updateShadowCasters()` |
| 0.8% | `write` | | 6.1% | `render::Renderer::setRenderParams(k3d::RenderParamsManager::View const` |
| 0.8% | `render::Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer>, render:` | | 6.0% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` |
| 0.8% | `render::Renderer::Impl::updateShadowCasters()` | | 5.5% | `AGX::RenderContext<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::H` |
| 0.7% | `__cxxabiv1::(anonymous namespace)::dyn_cast_slow(void const*, void con` | | 4.7% | `mot::BroadPhase::test(mot::Body const&, mot::Body const&, unsigned int` |

## palace

Buckingham Palace interior, the ladder room and the corridors, torch lit. 6784 samples of the main thread (1 ms apart), 2000x1300.

| self | function | | inclusive | function |
|---:|---|---|---:|---|
| 8.3% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` | | 53.1% | `(anonymous namespace)::Viewer::update(float, platform::Input const&)` |
| 7.6% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` | | 35.6% | `render::Renderer::submitOffscreenFrame(unsigned int, unsigned int, std` |
| 7.1% | `snd::Mixer::render(float*, unsigned int)` | | 35.1% | `(anonymous namespace)::Viewer::render(void*, void*, unsigned int, unsi` |
| 3.9% | `_platform_memmove` | | 35.1% | `render::Renderer::Impl::encode(id<MTLCommandBuffer>, MTLRenderPassDesc` |
| 3.8% | `std::type_info::operator==[abi:nqe220106](std::type_info const&) const` | | 32.2% | `render::Renderer::Impl::encodeView(id<MTLCommandBuffer>, MTLRenderPass` |
| 2.9% | `mot::BroadPhase::update()` | | 23.9% | `Host::Tools::PlayerSession::frameRun(float, io::Input const&)` |
| 2.2% | `mot::BroadPhase::test(mot::Body const&, mot::Body const&, unsigned int` | | 10.6% | `wor::Objects::pass(float, bool)` |
| 2.1% | `fire::as::TimelineScripts::runFrame()` | | 10.0% | `render::Renderer::Impl::encodeScene(id<MTLCommandBuffer>, render::Came` |
| 1.9% | `mach_msg2_trap` | | 9.2% | `render::Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer>, render:` |
| 1.8% | `__cxxabiv1::(anonymous namespace)::dyn_cast_try_downcast(void const*, ` | | 9.1% | `render::Renderer::setRenderParams(k3d::RenderParamsManager::View const` |
| 1.4% | `__cxxabiv1::__si_class_type_info::search_below_dst(__cxxabiv1::__dynam` | | 9.1% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` |
| 1.3% | `__cxxabiv1::(anonymous namespace)::dyn_cast_slow(void const*, void con` | | 9.1% | `snd::Mixer::render(float*, unsigned int)` |
| 1.3% | `vfx::quadsBuild(std::vector<vfx::ParticleSystem const*> const&, core::` | | 7.7% | `obj::GameObject::apply(float)` |
| 1.2% | `_platform_memset` | | 7.6% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` |
| 1.2% | `AGX::RenderContext<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::H` | | 6.7% | `__dynamic_cast` |
| 1.2% | `mot::ShapeMesh::castRay(mot::QueryRecord const&, std::vector<mot::Shap` | | 6.3% | `render::Renderer::Impl::drawItem(id<MTLRenderCommandEncoder>, render::` |
| 1.2% | `wor::Objects::loadedObject(unsigned int) const` | | 5.7% | `motion::Physics::update(float)` |
| 1.2% | `__bzero` | | 5.7% | `motion::PhysicsWorld::step(float)` |
| 1.2% | `mot::castRayWorld(mot::World const&, core::Vec3, core::Vec3, float, un` | | 5.3% | `mot::World::step(float)` |
| 1.2% | `???` | | 5.1% | `-[AGXG16GFamilyCommandBuffer renderCommandEncoderWithDescriptor:]` |
| 1.0% | `__dynamic_cast` | | 5.1% | `mot::World::collide()` |
| 1.0% | `__cxxabiv1::__si_class_type_info::search_above_dst(__cxxabiv1::__dynam` | | 5.1% | `mot::BroadPhase::update()` |
| 1.0% | `objc_msgSend` | | 4.8% | `render::Renderer::Impl::updateShadowCasters()` |
| 0.8% | `mach_continuous_time` | | 4.7% | `render::Renderer::Impl::beginPass(id<MTLCommandBuffer>, MTLRenderPassD` |
| 0.8% | `_xzm_free_main` | | 4.4% | `-[AGXG16GFamilyRenderContext initWithCommandBuffer:descriptor:subEncod` |

## tower

Tower of London, the Traitors' Gate side outdoors, the helicopter's level. 6948 samples of the main thread (1 ms apart), 2000x1300.

| self | function | | inclusive | function |
|---:|---|---|---:|---|
| 11.6% | `snd::Mixer::render(float*, unsigned int)` | | 43.0% | `(anonymous namespace)::Viewer::update(float, platform::Input const&)` |
| 10.8% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` | | 40.1% | `render::Renderer::submitOffscreenFrame(unsigned int, unsigned int, std` |
| 8.9% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` | | 39.7% | `(anonymous namespace)::Viewer::render(void*, void*, unsigned int, unsi` |
| 3.5% | `_platform_memmove` | | 39.7% | `render::Renderer::Impl::encode(id<MTLCommandBuffer>, MTLRenderPassDesc` |
| 2.5% | `std::type_info::operator==[abi:nqe220106](std::type_info const&) const` | | 37.7% | `render::Renderer::Impl::encodeView(id<MTLCommandBuffer>, MTLRenderPass` |
| 2.3% | `_platform_memset` | | 19.8% | `Host::Tools::PlayerSession::frameRun(float, io::Input const&)` |
| 2.3% | `AGX::RenderContext<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::H` | | 18.4% | `render::Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer>, render:` |
| 1.9% | `mot::BroadPhase::update()` | | 15.0% | `snd::Mixer::render(float*, unsigned int)` |
| 1.8% | `mach_msg2_trap` | | 13.5% | `render::Renderer::Impl::drawItem(id<MTLRenderCommandEncoder>, render::` |
| 1.5% | `fire::as::TimelineScripts::runFrame()` | | 12.2% | `render::Renderer::setRenderParams(k3d::RenderParamsManager::View const` |
| 1.5% | `objc_msgSend` | | 12.1% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` |
| 1.3% | `write` | | 9.0% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` |
| 1.2% | `__cxxabiv1::(anonymous namespace)::dyn_cast_try_downcast(void const*, ` | | 7.4% | `-[AGXG16GFamilyRenderContext drawIndexedPrimitives:indexCount:indexTyp` |
| 1.2% | `MTLResourceListAddResource` | | 6.5% | `render::Renderer::Impl::encodeScene(id<MTLCommandBuffer>, render::Came` |
| 1.2% | `???` | | 6.0% | `AGX::RenderContext<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::H` |
| 1.1% | `__cxxabiv1::__si_class_type_info::search_above_dst(__cxxabiv1::__dynam` | | 6.0% | `wor::Objects::pass(float, bool)` |
| 0.9% | `__cxxabiv1::__si_class_type_info::search_below_dst(__cxxabiv1::__dynam` | | 5.9% | `render::Renderer::Impl::updateShadowCasters()` |
| 0.9% | `k3d::ProbeCloud::sample(core::Vec3, float*) const` | | 4.9% | `__dynamic_cast` |
| 0.9% | `__cxxabiv1::(anonymous namespace)::dyn_cast_slow(void const*, void con` | | 4.8% | `motion::Physics::update(float)` |
| 0.8% | `mot::BroadPhase::test(mot::Body const&, mot::Body const&, unsigned int` | | 4.7% | `render::Renderer::Impl::collectVisualItems(float)` |
| 0.7% | `__dynamic_cast` | | 4.6% | `motion::PhysicsWorld::step(float)` |
| 0.7% | `__bzero` | | 4.0% | `obj::GameObject::apply(float)` |
| 0.7% | `std::enable_if<true, void>::type AGX::RenderContext<AGX::HAL200::Encod` | | 3.8% | `mot::World::step(float)` |
| 0.7% | `_xzm_xzone_malloc_tiny` | | 3.6% | `-[AGXG16GFamilyCommandBuffer renderCommandEncoderWithDescriptor:]` |
| 0.7% | `IOGPUResourceListAddResource` | | 3.6% | `render::Renderer::Impl::beginPass(id<MTLCommandBuffer>, MTLRenderPassD` |

## rain

Front Gates in heavy rain: splashes, rain sheets, thunder, wet surfaces (the heavy-effects scene). 7383 samples of the main thread (1 ms apart), 2000x1300.

| self | function | | inclusive | function |
|---:|---|---|---:|---|
| 9.3% | `snd::Mixer::render(float*, unsigned int)` | | 57.8% | `(anonymous namespace)::Viewer::update(float, platform::Input const&)` |
| 5.0% | `_platform_memmove` | | 30.6% | `Host::Tools::PlayerSession::frameRun(float, io::Input const&)` |
| 4.4% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` | | 28.4% | `render::Renderer::submitOffscreenFrame(unsigned int, unsigned int, std` |
| 4.0% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` | | 28.1% | `(anonymous namespace)::Viewer::render(void*, void*, unsigned int, unsi` |
| 3.7% | `std::type_info::operator==[abi:nqe220106](std::type_info const&) const` | | 28.1% | `render::Renderer::Impl::encode(id<MTLCommandBuffer>, MTLRenderPassDesc` |
| 3.5% | `fire::as::TimelineScripts::runFrame()` | | 26.3% | `render::Renderer::Impl::encodeView(id<MTLCommandBuffer>, MTLRenderPass` |
| 3.3% | `mot::BroadPhase::test(mot::Body const&, mot::Body const&, unsigned int` | | 11.9% | `snd::Mixer::render(float*, unsigned int)` |
| 2.8% | `mot::BroadPhase::update()` | | 10.9% | `wor::Objects::pass(float, bool)` |
| 2.0% | `mach_msg2_trap` | | 9.6% | `render::Renderer::Impl::encodeScene(id<MTLCommandBuffer>, render::Came` |
| 1.7% | `wor::Objects::loadedObject(unsigned int) const` | | 7.6% | `obj::GameObject::apply(float)` |
| 1.7% | `mot::ShapeMesh::castRay(mot::QueryRecord const&, std::vector<mot::Shap` | | 7.3% | `motion::Physics::update(float)` |
| 1.4% | `__cxxabiv1::(anonymous namespace)::dyn_cast_try_downcast(void const*, ` | | 7.1% | `motion::PhysicsWorld::step(float)` |
| 1.4% | `write` | | 6.9% | `__dynamic_cast` |
| 1.2% | `__cxxabiv1::__si_class_type_info::search_above_dst(__cxxabiv1::__dynam` | | 6.8% | `render::Renderer::Impl::collectVisualItems(float)` |
| 1.2% | `__cxxabiv1::(anonymous namespace)::dyn_cast_slow(void const*, void con` | | 6.6% | `mot::World::step(float)` |
| 1.2% | `__dynamic_cast` | | 6.3% | `mot::World::collide()` |
| 1.1% | `vfx::quadsBuild(std::vector<vfx::ParticleSystem const*> const&, core::` | | 6.1% | `mot::BroadPhase::update()` |
| 1.1% | `_platform_memset` | | 5.8% | `render::Renderer::setRenderParams(k3d::RenderParamsManager::View const` |
| 1.1% | `mach_continuous_time` | | 5.7% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` |
| 1.1% | `wor::Objects::levelObject(unsigned int, bool)` | | 5.7% | `render::Renderer::Impl::renderShadowMaps(id<MTLCommandBuffer>, render:` |
| 1.1% | `k3d::ProbeCloud::sample(core::Vec3, float*) const` | | 5.0% | `_platform_memmove` |
| 1.0% | `???` | | 4.5% | `render::Renderer::Impl::drawItem(id<MTLRenderCommandEncoder>, render::` |
| 1.0% | `app::bench::(anonymous namespace)::hook(unsigned int, unsigned long, u` | | 4.4% | `fire::Manager::advance(float)` |
| 1.0% | `__cxxabiv1::__si_class_type_info::search_below_dst(__cxxabiv1::__dynam` | | 4.3% | `fire::Player::advance(float)` |
| 1.0% | `_xzm_free_main` | | 4.3% | `fire::as::TimelineScripts::runFrame()` |

## street

Spitalfields gas station outdoors, the street at night. 7516 samples of the main thread (1 ms apart), 2000x1300.

| self | function | | inclusive | function |
|---:|---|---|---:|---|
| 10.8% | `snd::Mixer::render(float*, unsigned int)` | | 59.9% | `(anonymous namespace)::Viewer::update(float, platform::Input const&)` |
| 9.6% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` | | 31.7% | `Host::Tools::PlayerSession::frameRun(float, io::Input const&)` |
| 4.2% | `_platform_memmove` | | 23.4% | `render::Renderer::submitOffscreenFrame(unsigned int, unsigned int, std` |
| 3.3% | `mot::BroadPhase::update()` | | 23.0% | `(anonymous namespace)::Viewer::render(void*, void*, unsigned int, unsi` |
| 2.8% | `fire::as::TimelineScripts::runFrame()` | | 23.0% | `render::Renderer::Impl::encode(id<MTLCommandBuffer>, MTLRenderPassDesc` |
| 2.6% | `k3d::SectorView::accepts(k3d::SectorList const&, core::Vec3, float) co` | | 20.2% | `render::Renderer::Impl::encodeView(id<MTLCommandBuffer>, MTLRenderPass` |
| 2.5% | `_platform_memset` | | 14.6% | `snd::Mixer::render(float*, unsigned int)` |
| 2.5% | `std::type_info::operator==[abi:nqe220106](std::type_info const&) const` | | 11.1% | `render::Renderer::setRenderParams(k3d::RenderParamsManager::View const` |
| 2.4% | `mot::ShapeMesh::castRay(mot::QueryRecord const&, std::vector<mot::Shap` | | 11.0% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` |
| 2.3% | `mach_msg2_trap` | | 10.0% | `wor::Objects::pass(float, bool)` |
| 2.2% | `mot::BroadPhase::test(mot::Body const&, mot::Body const&, unsigned int` | | 8.1% | `render::Renderer::Impl::encodeScene(id<MTLCommandBuffer>, render::Came` |
| 1.8% | `mot::castRayWorld(mot::World const&, core::Vec3, core::Vec3, float, un` | | 7.6% | `motion::Physics::update(float)` |
| 1.4% | `write` | | 7.5% | `obj::GameObject::apply(float)` |
| 1.3% | `__cxxabiv1::(anonymous namespace)::dyn_cast_try_downcast(void const*, ` | | 7.4% | `motion::PhysicsWorld::step(float)` |
| 1.1% | `skl::Skeleton::find(unsigned int) const` | | 6.9% | `render::Renderer::Impl::collectVisualItems(float)` |
| 1.1% | `k3d::ProbeCloud::sample(core::Vec3, float*) const` | | 6.5% | `mot::World::step(float)` |
| 1.1% | `__cxxabiv1::(anonymous namespace)::dyn_cast_slow(void const*, void con` | | 5.8% | `mot::World::collide()` |
| 1.0% | `k3d::MatAnimLayer::update(float, k3d::VisualModifier const*)` | | 5.5% | `mot::BroadPhase::update()` |
| 1.0% | `mach_continuous_time` | | 5.5% | `__dynamic_cast` |
| 0.9% | `???` | | 5.0% | `physics::Queries::queriesRun(int)` |
| 0.9% | `__dynamic_cast` | | 5.0% | `physics::Queries::libraryCast(physics::Queries::Cast const&)` |
| 0.9% | `__cxxabiv1::__si_class_type_info::search_above_dst(__cxxabiv1::__dynam` | | 4.5% | `mot::castRayWorld(mot::World const&, core::Vec3, core::Vec3, float, un` |
| 0.8% | `__cxxabiv1::__si_class_type_info::search_below_dst(__cxxabiv1::__dynam` | | 4.2% | `_platform_memmove` |
| 0.8% | `wor::Objects::levelObject(unsigned int, bool)` | | 3.8% | `-[AGXG16GFamilyDevice newBufferWithBytes:length:options:]` |
| 0.7% | `app::bench::(anonymous namespace)::hook(unsigned int, unsigned long, u` | | 3.6% | `fire::Manager::advance(float)` |

## menu

The front end: the main menu (FIRe movies, STR text), no level. 3522 samples of the main thread (1 ms apart), 2000x1300.

| self | function | | inclusive | function |
|---:|---|---|---:|---|
| 23.0% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` | | 48.6% | `render::Renderer::submitOffscreenFrame(unsigned int, unsigned int, std` |
| 10.0% | `__psynch_cvwait` | | 42.4% | `(anonymous namespace)::Viewer::update(float, platform::Input const&)` |
| 5.1% | `write` | | 36.4% | `(anonymous namespace)::Viewer::render(void*, void*, unsigned int, unsi` |
| 4.4% | `fire::as::TimelineScripts::runFrame()` | | 36.4% | `render::Renderer::Impl::encode(id<MTLCommandBuffer>, MTLRenderPassDesc` |
| 4.2% | `_platform_memmove` | | 28.5% | `render::Renderer::Impl::encodeView(id<MTLCommandBuffer>, MTLRenderPass` |
| 4.0% | `snd::Mixer::render(float*, unsigned int)` | | 28.4% | `render::Renderer::setRenderParams(k3d::RenderParamsManager::View const` |
| 3.6% | `mach_msg2_trap` | | 28.4% | `render::Renderer::Impl::resolveSettings(wor::RenderSettings const&, k3` |
| 2.4% | `vfx::quadsBuild(std::vector<vfx::ParticleSystem const*> const&, core::` | | 19.3% | `render::Renderer::Impl::encodeScene(id<MTLCommandBuffer>, render::Came` |
| 1.6% | `__bzero` | | 11.0% | `render::Renderer::Impl::beginPass(id<MTLCommandBuffer>, MTLRenderPassD` |
| 1.3% | `_platform_memset` | | 10.8% | `-[AGXG16GFamilyCommandBuffer renderCommandEncoderWithDescriptor:]` |
| 1.1% | `-[AGXG16GFamilyRenderContext initWithCommandBuffer:descriptor:subEncod` | | 10.2% | `Host::Tools::PlayerSession::frontEndFrame(float, io::Input const&)` |
| 1.0% | `objc_msgSend` | | 10.2% | `Host::Tools::PlayerSession::frameRun(float, io::Input const&)` |
| 0.9% | `_xzm_xzone_malloc_tiny` | | 10.1% | `-[_MTLCommandBuffer waitUntilCompleted]` |
| 0.9% | `???` | | 10.0% | `_pthread_cond_wait` |
| 0.7% | `ioGPUResourceListAddHashValue` | | 10.0% | `__psynch_cvwait` |
| 0.7% | `__proc_info` | | 9.3% | `-[AGXG16GFamilyRenderContext initWithCommandBuffer:descriptor:subEncod` |
| 0.6% | `xzm_malloc_zone_size` | | 8.3% | `render::Renderer::Impl::encodePost(id<MTLCommandBuffer>, MTLRenderPass` |
| 0.5% | `AGX::Framebuffer<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::HAL` | | 8.2% | `render::Renderer::Impl::buildParticles(render::Camera const&, std::vec` |
| 0.5% | `MTLResourceListAddResource` | | 6.5% | `render::Renderer::Impl::encodePost(id<MTLCommandBuffer>, MTLRenderPass` |
| 0.5% | `AGX::RenderContext<AGX::HAL200::Encoders, AGX::HAL200::Classes, AGX::H` | | 6.3% | `-[AGXG16GFamilyDevice newBufferWithBytes:length:options:]` |
| 0.5% | `kevent_id` | | 6.0% | `fire::Manager::advance(float)` |
| 0.5% | `k3d::Curve::sampleNormalized(float) const` | | 6.0% | `fire::Player::advance(float)` |
| 0.5% | `fire::(anonymous namespace)::drawObject(fire::(anonymous namespace)::C` | | 5.9% | `fire::as::TimelineScripts::runFrame()` |
| 0.5% | `fire::Matrix::concat(fire::Matrix const&, fire::Matrix const&)` | | 5.3% | `snd::Mixer::render(float*, unsigned int)` |
| 0.5% | `vfx::(anonymous namespace)::emitterStep(vfx::ParticleSystem&, vfx::Emi` | | 5.3% | `__vfprintf` |

