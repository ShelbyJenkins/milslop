// Installed only into the disposable validation addon, never production scripts.
[WorkbenchPluginAttribute(name: "Validate M18 smoke", wbModules: {"ResourceManager", "WorldEditor"})]
class TW_M18SmokeValidationPlugin : TW_StaticSmokePaletteGeneratorPlugin
{
	protected bool m_bFailed;
	// Masters in vanilla emitter order; slot N mirrors vanilla emitter N.
	protected ref array<ResourceName> m_Members = {
		"{C640000000000205}Particles/Smoke/Grenades/M18/TW_Smoke_M18_Near.ptc",
		"{C640000000000211}Particles/Smoke/Grenades/M18/TW_Smoke_M18_Main.ptc",
		"{C640000000000212}Particles/Smoke/Grenades/M18/TW_Smoke_M18_Far.ptc"
	};
	// The grenades compose Main and Far only (docs/M18_SMOKE.md#near-layer).
	protected ref array<int> m_GrenadeSlots = {1, 2};
	// A color that is not the first of its generated effect.
	protected static const int COLOR = 1;

	override void RunCommandline()
	{
		ResourceManager manager = Workbench.GetModule(ResourceManager);
		string phase;
		if (!manager.GetCmdLine("-m18Phase", phase))
		{
			WorldEditor editor = Workbench.GetModule(WorldEditor);
			editor.GetCmdLine("-m18Phase", phase);
		}
		Check(phase == "generate" || phase == "converge" || phase == "runtime", "phase=" + phase);
		if (phase == "runtime")
		{
			CheckRuntime();
			Finish();
			return;
		}
		ref array<ref TW_SmokePaletteRequest> requests = {};
		string error;
		Check(ResolveRequestedPalettes("{C643000000000003}Prefabs/Weapons/TW_Smoke_M18_ColorSelectable.et",
			false, "", requests, error) && requests.Count() == m_GrenadeSlots.Count(), "two_member_prefab " + error);
		if (requests.Count() == m_GrenadeSlots.Count())
		{
			foreach (int request, int grenadeSlot : m_GrenadeSlots)
				Check(requests[request].Master == m_Members[grenadeSlot], "member_order_" + request);
		}
		foreach (int slot, ResourceName member : m_Members)
		{
			string details;
			Check(GenerateForMasterInternal(member, phase == "generate", details), "generate " + details);
			if (phase != "generate")
				Check(details.IndexOf("rebuilt=0 unchanged=90") >= 0, "converged " + details);
		}
		Finish();
	}

	protected void CheckRuntime()
	{
		Print("TW_M18_VALIDATION runtime_started");
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		Check(editor && editor.SetOpenedResource("{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent"), "world_open");
		if (!editor || !editor.GetApi())
			return;
		BaseWorld world = editor.GetApi().GetWorld();
		Check(world != null, "world_available");
		if (!world)
			return;
		ParticleEffectEntity original = Spawn("{D1C900C94DD3D4B2}Particles/Weapon/Smoke_grenade_M18_Green.ptc", world);
		Check(original && original.GetParticles() && original.GetParticles().GetNumEmitters() == 3, "vanilla_three_emitters");
		if (!original || !original.GetParticles())
			return;
		foreach (int slot, ResourceName member : m_Members)
		{
			TW_SmokeProfileSnapshot snapshot = TW_SmokeProfileCache.GetOrCreate(member, world);
			Check(snapshot && snapshot.GetEmitterCount() == 1, "single_emitter_" + slot);
			if (!snapshot)
				continue;
			ResourceName swatch = TW_ChromaticSmokeGeneratedResources.GetEffectResource(member, COLOR);
			ParticleEffectEntity effect = Spawn(swatch, world);
			Check(effect && effect.GetParticles(), "swatch_load_" + slot);
			if (!effect || !effect.GetParticles())
				continue;
			Particles particles = effect.GetParticles();
			Check(particles.GetNumParticles() == 0, "no_bootstrap_particles_" + slot);
			snapshot.ApplyEmitter(particles, 0, COLOR);
			particles.SetParam(COLOR, EmitterParam.BIRTH_RATE, snapshot.GetBirthRate());
			effect.Play();
			CompareParameters(original.GetParticles(), slot, particles, COLOR);
			effect.StopEmission();
			Check(effect.GetState() == EParticleEffectState.STOPPING_EMISSION || effect.GetState() == EParticleEffectState.STOPPED,
				"native_stop_" + slot);
			effect.Play();
			effect.Pause();
			particles = effect.GetParticles();
			snapshot.ApplyEmitter(particles, 0, COLOR);
			particles.SetParam(COLOR, EmitterParam.BIRTH_RATE, snapshot.GetBirthRate());
			effect.Play();
			CompareParameters(original.GetParticles(), slot, particles, COLOR);
			SCR_EntityHelper.DeleteEntityAndChildren(effect);
		}
		CheckGrenade(world, original.GetParticles(),
			"{C643000000000003}Prefabs/Weapons/TW_Smoke_M18_ColorSelectable.et",
			"{3D23DDD4A1D1DC30}Assets/Weapons/Grenades/M18/Smoke_M18.xob", "M18");
		CheckGrenade(world, original.GetParticles(),
			"{C643000000000004}Prefabs/Weapons/TW_Smoke_RDG2_ColorSelectable.et",
			"{0A614AE28850F9BA}Assets/Weapons/Grenades/RDG2/Smoke_RDG2.xob", "RDG2");
		SCR_EntityHelper.DeleteEntityAndChildren(original);
	}

	protected void CheckGrenade(BaseWorld world, Particles original, ResourceName prefab, ResourceName expectedModel, string label)
	{
		Resource resource = Resource.Load(prefab);
		IEntityComponentSource mesh = SCR_BaseContainerTools.FindComponentSource(resource, "MeshObject");
		ResourceName model;
		Check(mesh && mesh.Get("Object", model) && model == expectedModel, label + "_weapon_model");
		if (label == "RDG2")
			CheckRDGWeaponSettings(resource);
		IEntity grenade = GetGame().SpawnEntityPrefab(resource, world);
		Check(grenade != null, "grenade_spawned");
		if (!grenade)
			return;
		TW_ChromaticSmokeEmitterComponent emitter = TW_ChromaticSmokeEmitterComponent.Cast(grenade.FindComponent(TW_ChromaticSmokeEmitterComponent));
		Check(emitter != null, "grenade_emitter");
		if (emitter)
		{
			emitter.TW_ValidateInitializeNow();
			int layers = m_GrenadeSlots.Count();
			Check(emitter.IsInitialized() && emitter.GetCompositionMemberCount() == layers, "grenade_initialized");
			Check(emitter.GetMaterializedEffectCount() == 0, "grenade_waits_for_fuse");
			emitter.SetColorRGB(255, 0, 0);
			Check(emitter.StartEmission(), "grenade_start");
			ref array<ParticleEffectEntity> effects = {};
			Check(emitter.GetActiveEffects(effects) == layers, "grenade_active_effects");
			int selected = TW_ChromaticSmokeGeneratedResources.GetEmitterOffset(emitter.GetSelectedResourceIndex(), 1);
			foreach (int slot, ParticleEffectEntity effect : effects)
				CompareParameters(original, m_GrenadeSlots[slot], effect.GetParticles(), selected);
			emitter.StopEmission();
			foreach (ParticleEffectEntity stopped : effects)
				Check(stopped.GetState() != EParticleEffectState.PLAYING, "grenade_native_stop");
			emitter.StartEmission();
			foreach (int resumedSlot, ParticleEffectEntity resumed : effects)
				CompareParameters(original, m_GrenadeSlots[resumedSlot], resumed.GetParticles(), selected);
			emitter.SetColorRGB(0, 0, 255);
			Check(emitter.GetMaterializedEffectCount() == 2 * layers, "color_transition_keeps_old_particles");
			foreach (ParticleEffectEntity previous : effects)
				Check(previous.GetState() != EParticleEffectState.PLAYING, "old_color_stopped");
		}
		SCR_EntityHelper.DeleteEntityAndChildren(grenade);
		Check(!m_bFailed, label + "_runtime_complete");
	}

	// Sharing smoke must not replace RDG-2's fuse, safety, sounds or hand pose
	// with M18 defaults. Compare resolved containers with the installed stock asset.
	protected void CheckRDGWeaponSettings(Resource resource)
	{
		Resource stock = Resource.Load("{77EAE5E07DC4678A}Prefabs/Weapons/Grenades/Smoke_RDG2.et");
		BaseContainer actualTimer = SCR_BaseContainerTools.FindComponentSource(resource, "TimerTriggerComponent");
		BaseContainer stockTimer = SCR_BaseContainerTools.FindComponentSource(stock, "TimerTriggerComponent");
		CheckStockFloat(actualTimer, stockTimer, "TIMER", "RDG2_stock_fuse");
		BaseContainer actualMove = SCR_BaseContainerTools.FindComponentSource(resource, "GrenadeMoveComponent");
		BaseContainer stockMove = SCR_BaseContainerTools.FindComponentSource(stock, "GrenadeMoveComponent");
		CheckStockFloat(actualMove, stockMove, "InitSpeed", "RDG2_stock_throw_speed");
		CheckStockFloat(actualMove, stockMove, "Mass", "RDG2_stock_projectile_mass");
		CheckStockResource(actualMove, stockMove, "BallisticTableConfig", "RDG2_stock_ballistics");
		bool actualSafety;
		bool stockSafety;
		Check(actualMove && stockMove && actualMove.Get("SingleSafety", actualSafety)
			&& stockMove.Get("SingleSafety", stockSafety) && actualSafety == stockSafety, "RDG2_stock_safety");
		CheckStockFloat(SCR_BaseContainerTools.FindComponentSource(resource, "RigidBody"),
			SCR_BaseContainerTools.FindComponentSource(stock, "RigidBody"), "Mass", "RDG2_stock_rigid_body_mass");

		BaseContainer actualSound = SCR_BaseContainerTools.FindComponentSource(resource, "SoundComponent");
		BaseContainer stockSound = SCR_BaseContainerTools.FindComponentSource(stock, "SoundComponent");
		ref array<ResourceName> actualSounds = {};
		ref array<ResourceName> stockSounds = {};
		bool soundsMatch = actualSound && stockSound && actualSound.Get("Filenames", actualSounds)
			&& stockSound.Get("Filenames", stockSounds) && actualSounds.Count() == stockSounds.Count() && !stockSounds.IsEmpty();
		if (soundsMatch)
		{
			foreach (int index, ResourceName sound : stockSounds)
				soundsMatch = soundsMatch && actualSounds[index] == sound;
		}
		Check(soundsMatch, "RDG2_stock_audio");

		BaseContainer actualItem = SCR_BaseContainerTools.FindComponentSource(resource, "InventoryItemComponent");
		BaseContainer stockItem = SCR_BaseContainerTools.FindComponentSource(stock, "InventoryItemComponent");
		Check(actualItem && stockItem, "RDG2_inventory_loaded");
		if (!actualItem || !stockItem)
			return;
		BaseContainer actualAttributes = actualItem.GetObject("Attributes");
		BaseContainer stockAttributes = stockItem.GetObject("Attributes");
		Check(actualAttributes && stockAttributes, "RDG2_inventory_attributes_loaded");
		if (!actualAttributes || !stockAttributes)
			return;
		CheckStockFloat(actualAttributes.GetObject("ItemPhysAttributes"), stockAttributes.GetObject("ItemPhysAttributes"),
			"Weight", "RDG2_stock_inventory_weight");
		CheckStockResource(actualAttributes.GetObject("ItemAnimationAttributes"), stockAttributes.GetObject("ItemAnimationAttributes"),
			"AnimationIKPose", "RDG2_stock_hand_pose");
	}

	protected void CheckStockFloat(BaseContainer actual, BaseContainer stock, string property, string label)
	{
		float actualValue;
		float stockValue;
		Check(actual && stock && actual.Get(property, actualValue) && stock.Get(property, stockValue)
			&& Math.AbsFloat(actualValue - stockValue) < 0.00001, label);
	}

	protected void CheckStockResource(BaseContainer actual, BaseContainer stock, string property, string label)
	{
		ResourceName actualValue;
		ResourceName stockValue;
		Check(actual && stock && actual.Get(property, actualValue) && stock.Get(property, stockValue)
			&& actualValue == stockValue, label);
	}

	protected ParticleEffectEntity Spawn(ResourceName resource, BaseWorld world)
	{
		ParticleEffectEntitySpawnParams spawn = new ParticleEffectEntitySpawnParams();
		spawn.TargetWorld = world;
		spawn.PlayOnSpawn = false;
		spawn.DeleteWhenStopped = false;
		ParticleEffectEntity effect = ParticleEffectEntity.SpawnParticleEffect(resource, spawn);
		if (effect)
		{
			effect.SetCameraMask(0);
			effect.Play();
			effect.Pause();
		}
		return effect;
	}

	protected void CompareParameters(Particles original, int slot, Particles actual, int actualEmitter)
	{
		foreach (TW_SmokeParameterCapability capability : TW_SmokeParameterRegistry.GetAll())
		{
			if (!capability.HasRuntimeParam())
				continue;
			EmitterParam param = capability.GetRuntimeParam();
			bool matches;
			switch (capability.GetValueType())
			{
				case TW_ESmokeOverrideType.FLOAT:
					float expectedFloat;
					float actualFloat;
					original.GetParamOrig(slot, param, expectedFloat);
					actual.GetParam(actualEmitter, param, actualFloat);
					matches = Math.AbsFloat(expectedFloat - actualFloat) < 0.00001;
					break;
				case TW_ESmokeOverrideType.VECTOR:
					vector expectedVector;
					vector actualVector;
					original.GetParamOrig(slot, param, expectedVector);
					actual.GetParam(actualEmitter, param, actualVector);
					matches = vector.Distance(expectedVector, actualVector) < 0.00001;
					break;
				case TW_ESmokeOverrideType.BOOLEAN:
					bool expectedBool;
					bool actualBool;
					original.GetParamOrig(slot, param, expectedBool);
					actual.GetParam(actualEmitter, param, actualBool);
					matches = expectedBool == actualBool;
					break;
			}
			Check(matches, "vanilla_parameter slot=" + slot + " param=" + param);
		}
	}

	protected void Check(bool condition, string label)
	{
		if (condition)
			Print("TW_M18_VALIDATION pass " + label);
		else
		{
			Print("TW_M18_VALIDATION FAIL " + label, LogLevel.ERROR);
			m_bFailed = true;
		}
	}

	protected void Finish()
	{
		if (m_bFailed)
		{
			Print("TW_M18_VALIDATION result=fail", LogLevel.ERROR);
			Workbench.Exit(1);
			return;
		}
		Print("TW_M18_VALIDATION result=pass");
		Workbench.Exit(0);
	}
}
