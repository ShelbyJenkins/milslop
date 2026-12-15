// Test-only: reuse the native particle comparison helpers from the M18 fixture.
[WorkbenchPluginAttribute(name: "Validate mortar smoke", wbModules: {"ResourceManager", "WorldEditor"})]
class TW_MortarSmokeValidationPlugin : TW_M18SmokeValidationPlugin
{
	protected static const ResourceName MORTAR = "{C643000000000010}Prefabs/Smoke/TW_Smoke_Mortar.et";

	override void RunCommandline()
	{
		m_Members = {
			"{C640000000000221}Particles/Smoke/Mortar/TW_Smoke_Mortar_Instant.ptc",
			"{C640000000000222}Particles/Smoke/Mortar/TW_Smoke_Mortar_Dense.ptc",
			"{C640000000000223}Particles/Smoke/Mortar/TW_Smoke_Mortar_After.ptc"
		};
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		string phase;
		if (!manager.GetCmdLine("-mortarPhase", phase))
		{
			WorldEditor editor = Workbench.GetModule(WorldEditor);
			editor.GetCmdLine("-mortarPhase", phase);
		}
		Check(phase == "generate" || phase == "converge" || phase == "runtime", "phase=" + phase);
		ref array<ref TW_SmokePaletteRequest> requests = {};
		string error;
		Check(ResolveRequestedPalettes(MORTAR, false, "", requests, error)
			&& requests.Count() == 3, "three_member_prefab " + error);
		foreach (int slot, ResourceName member : m_Members)
		{
			if (requests.Count() == 3)
				Check(requests[slot].Master == member, "member_order_" + slot);
			if (phase == "runtime")
				continue;
			string details;
			Check(GenerateForMasterInternal(member, phase == "generate", details), "generate " + details);
			if (phase == "converge")
				Check(details.IndexOf("rebuilt=0 unchanged=90") >= 0, "converged " + details);
		}
		if (phase == "runtime")
			CheckRuntime();
		Finish();
	}

	override protected void CheckRuntime()
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		Check(editor && editor.SetOpenedResource("{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent"), "world_open");
		if (!editor || !editor.GetApi())
			return;
		BaseWorld world = editor.GetApi().GetWorld();
		Check(world != null, "world_available");
		if (!world)
			return;
		ParticleEffectEntity original = Spawn("{273A8DD1950A31DA}Particles/Weapon/Smoke_Mortar_Shell.ptc", world);
		Check(original && original.GetParticles(), "vanilla_loaded");
		if (!original || !original.GetParticles())
			return;
		ref array<string> originalNames = {};
		original.GetParticles().GetEmitterNames(originalNames);
		ref array<string> smokeNames = {"Smoke_instant", "Smoke_Dense", "Smoke_After"};
		IEntity owner = GetGame().SpawnEntityPrefab(Resource.Load(MORTAR), world);
		Check(owner != null, "prefab_spawned");
		if (!owner)
			return;
		TW_ChromaticSmokeEmitterComponent emitter = TW_ChromaticSmokeEmitterComponent.Cast(owner.FindComponent(TW_ChromaticSmokeEmitterComponent));
		Check(emitter != null, "component_available");
		if (!emitter)
			return;
		emitter.TW_ValidateInitializeNow();
		Check(emitter.IsInitialized() && emitter.IsEmissionRequested(), "auto_start");
		Check(emitter.GetSelectedRGB01() == "1 1 1", "white_default");
		ref array<ParticleEffectEntity> effects = {};
		Check(emitter.GetActiveEffects(effects) == 3, "three_smoke_layers");
		int selected = TW_ChromaticSmokeGeneratedResources.GetEmitterOffset(emitter.GetSelectedResourceIndex(), 1);
		int colors = TW_ChromaticSmokeGeneratedResources.GetEffectColorCount(
			emitter.GetSelectedResourceIndex(), TW_StaticSmokePalette.GetResourceCount());
		foreach (int slot, ParticleEffectEntity effect : effects)
		{
			int originalIndex = originalNames.Find(smokeNames[slot]);
			Check(originalIndex >= 0, "vanilla_member_" + slot);
			if (originalIndex < 0)
				continue;
			Check(effect.GetParticles().GetNumEmitters() == colors && effect.GetParticles().GetNumParticles() == 0, "emitter_per_color_without_bootstrap_" + slot);
			CompareParameters(original.GetParticles(), originalIndex, effect.GetParticles(), selected);
			float duration;
			float lifetime;
			float lifetimeRandom;
			Resource authored = BaseContainerTools.LoadContainer(m_Members[slot]);
			BaseContainerList authoredEmitters = authored.GetResource().ToBaseContainer().GetObjectArray("Emitters");
			int capacity;
			Check(authoredEmitters.Get(0).Get("MaxNum", capacity), "authored_capacity_" + slot);
			effect.GetParticles().GetParam(selected, EmitterParam.EMITTING_TIME, duration);
			effect.GetParticles().GetParam(selected, EmitterParam.LIFETIME, lifetime);
			effect.GetParticles().GetParam(selected, EmitterParam.LIFETIME_RND, lifetimeRandom);
			PrintFormat("TW_MORTAR_VALIDATION profile member=%1 duration=%2 lifetime=%3 random=%4 capacity=%5", smokeNames[slot], duration, lifetime, lifetimeRandom, capacity);
		}
		emitter.StopEmission();
		foreach (ParticleEffectEntity stopped : effects)
			Check(stopped.GetState() != EParticleEffectState.PLAYING, "stop_suppresses_births");
		Check(emitter.StartEmission(), "restart");
		foreach (int resumedSlot, ParticleEffectEntity resumed : effects)
		{
			int sourceIndex = originalNames.Find(smokeNames[resumedSlot]);
			if (sourceIndex >= 0)
				CompareParameters(original.GetParticles(), sourceIndex, resumed.GetParticles(), selected);
		}
		Check(emitter.SetColorRGB(0, 0, 255), "set_color");
		Check(emitter.GetMaterializedEffectCount() == 6 && emitter.GetSelectedRGB01() == "0 0 1", "color_transition_keeps_draining_group");
		foreach (ParticleEffectEntity previous : effects)
			Check(previous.GetState() != EParticleEffectState.PLAYING, "previous_color_stopped");
		SCR_EntityHelper.DeleteEntityAndChildren(owner);
		SCR_EntityHelper.DeleteEntityAndChildren(original);
		CheckScriptedDrop(world);
		Check(!m_bFailed, "runtime_complete");
	}

	protected void CheckScriptedDrop(BaseWorld world)
	{
		Resource resource = Resource.Load(TW_MortarSmokeDropComponent.PREFAB);
		Check(resource && resource.IsValid(), "drop_prefab_loads");
		IEntity owner = GetGame().SpawnEntityPrefab(resource, world);
		Check(owner != null, "drop_prefab_spawns");
		if (!owner) return;
		TW_MortarSmokeDropComponent drop = TW_MortarSmokeDropComponent.Cast(owner.FindComponent(TW_MortarSmokeDropComponent));
		Check(drop && !drop.HasFired() && !owner.GetChildren(), "drop_idle_before_color_and_fire");
		Check(!owner.FindComponent(SCR_EditableEntityComponent), "scriptable_only_no_editor_component");
		if (!drop) return;
		SCR_EffectsModule config = drop.GetEffectsModuleConfig();
		Check(config.GetType() == EEffectsModuleType.PROJECTILE && config.GetLocalSpawnOffset() == "0 200 0", "native_projectile_drop_height");
		Check(!drop.CanPause() && !drop.CanLoop(), "native_one_shot_controls");
		BaseContainer component = SCR_BaseContainerTools.FindComponentSource(resource, "TW_MortarSmokeDropComponent");
		Resource stockConfig = BaseContainerTools.LoadContainer("{14EB0728258CAAF4}Configs/EffectModules/Mortar/MortarShell_EffectModule.conf");
		CheckStockFloat(component.GetObject("m_EffectConfig"), stockConfig.GetResource().ToBaseContainer(), "m_fStartDelay", "native_drop_delay");
		Resource shell = Resource.Load(config.GetModuleEntityPrefab());
		Resource stockShell = Resource.Load("{6F041895D8456D90}Prefabs/Weapons/Ammo/Ammo_Shell_81mm_Smoke_M819_EffectModule.et");
		BaseContainer move = SCR_BaseContainerTools.FindComponentSource(shell, "ShellMoveComponent");
		BaseContainer stockMove = SCR_BaseContainerTools.FindComponentSource(stockShell, "ShellMoveComponent");
		foreach (string field : {"InitSpeed", "InitSpeedVariation", "DispersionMultiplier", "Mass", "TimeToLive", "AirDrag", "Diameter", "Length"})
			CheckStockFloat(move, stockMove, field, "native_shell_" + field);
		CheckStockResource(move, stockMove, "BallisticTableConfig", "native_shell_ballistics");
		CheckStockResource(move, stockMove, "ProjectileWindTableConfig", "native_shell_wind");
		Check(drop.Fire(-10, 64, 999) && drop.TW_ValidateColor() == 0x0040FF, "choose_clamped_rgb_before_fire");
		Check(!drop.Fire(255, 0, 0) && drop.TW_ValidateColor() == 0x0040FF, "cannot_refire_or_recolor");
		SCR_EntityHelper.DeleteEntityAndChildren(owner);

		IEntity cloud = GetGame().SpawnEntityPrefab(Resource.Load("{C643000000000014}Prefabs/Smoke/Parts/TW_MortarSmokeCloud.et"), world);
		Check(cloud != null, "replicated_cloud_spawns");
		if (!cloud) return;
		TW_ChromaticSmokeEmitterComponent emitter = TW_ChromaticSmokeEmitterComponent.Cast(cloud.FindComponent(TW_ChromaticSmokeEmitterComponent));
		Check(!emitter.IsEmissionRequested(), "cloud_waits_for_initial_color");
		TW_MortarSmokeCloudComponent.Cast(cloud.FindComponent(TW_MortarSmokeCloudComponent)).TW_ValidateConfigureNow(0x0000FF);
		Check(emitter.IsEmissionRequested() && emitter.GetSelectedRGB01() == "0 0 1" && emitter.GetMaterializedEffectCount() == 3, "three_blue_layers_without_white_bootstrap");
		SCR_EntityHelper.DeleteEntityAndChildren(cloud);
	}

	override protected void Check(bool condition, string label)
	{
		if (condition)
			Print("TW_MORTAR_VALIDATION pass " + label);
		else
		{
			Print("TW_MORTAR_VALIDATION FAIL " + label, LogLevel.ERROR);
			m_bFailed = true;
		}
	}

	override protected void Finish()
	{
		if (m_bFailed)
		{
			Print("TW_MORTAR_VALIDATION result=fail", LogLevel.ERROR);
			Workbench.Exit(1);
			return;
		}
		Print("TW_MORTAR_VALIDATION result=pass");
		Workbench.Exit(0);
	}
}
