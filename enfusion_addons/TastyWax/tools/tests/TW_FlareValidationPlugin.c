[WorkbenchPluginAttribute(name: "Validate TastyWax flares", wbModules: {"WorldEditor"})]
class TW_FlareValidationPlugin : WorkbenchPlugin
{
	protected bool m_Failed;
	protected BaseWorld m_World;

	override void RunCommandline()
	{
		WorldEditor editor = Workbench.GetModule(WorldEditor);
		Check(editor && editor.SetOpenedResource("{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent"), "editor_world");
		if (editor && editor.GetApi()) m_World = editor.GetApi().GetWorld();
		if (!m_World) { Finish(); return; }
		CheckBrightnessCompensation();
		CheckEffect("{C643000000000033}Prefabs/Flares/Parts/TW_Flare_M127A1.et", "{4C0308FA410EFC44}Prefabs/Weapons/Ammo/FlareEffect_40mm_M127A1_White.et");
		CheckEffect("{C643000000000034}Prefabs/Flares/Parts/TW_Flare_RSP30.et", "{A090D9A11955DF54}Prefabs/Weapons/Ammo/FlareEffect_30mm_RSP30_White.et");
		CheckEffect("{C643000000000032}Prefabs/Flares/Parts/TW_Flare_S832S.et", "{DD82A3F3C81F45E1}Prefabs/Weapons/Ammo/FlareEffect_82mm_S832S_White_EffectModule.et");
		CheckPicker("{C643000000000037}Prefabs/Weapons/TW_Flare_M127A1_ColorSelectable.et", "{C643000000000035}Prefabs/Weapons/Parts/TW_Ammo_Flare_M127A1.et", "{47665331979536BC}Prefabs/Weapons/Ammo/Ammo_Flare_40mm_StarParachute_White.et");
		CheckPicker("{C643000000000038}Prefabs/Weapons/TW_Flare_RSP30_ColorSelectable.et", "{C643000000000036}Prefabs/Weapons/Parts/TW_Ammo_Flare_RSP30.et", "{3892CBF73CC2A05F}Prefabs/Weapons/Ammo/Ammo_Flare_30mm_RSP30_White.et");
		CheckSmokePicker("{C643000000000003}Prefabs/Weapons/TW_Smoke_M18_ColorSelectable.et");
		CheckSmokePicker("{C643000000000004}Prefabs/Weapons/TW_Smoke_RDG2_ColorSelectable.et");
		CheckDrop();
		Finish();
	}

	protected void CheckBrightnessCompensation()
	{
		array<int> colors = {0xFFFFFF, 0x808080, 0xFF0000, 0x0000FF, 0x00FF00, 0xFFFF00, 0x330000, 0x000000, 0xFF8000};
		array<vector> expected = {"1 1 1", "0.501961 0.501961 0.501961", "3 0 0", "0 0 3", "0 1.39821 0", "1.07782 1.07782 0", "0.6 0 0", "0 0 0", "1.749468 0.878164 0"};
		foreach (int index, int packed : colors)
		{
			IEntity owner = GetGame().SpawnEntityPrefab(Resource.Load("{C643000000000033}Prefabs/Flares/Parts/TW_Flare_M127A1.et"), m_World);
			if (!owner) { Check(false, "compensation_flare_spawn"); continue; }
			TW_FlareEffectComponent flare = TW_FlareEffectComponent.Cast(owner.FindComponent(TW_FlareEffectComponent));
			Check(flare && flare.ConfigureColor(packed), "compensation_color_configured");
			if (flare)
			{
				Check(vector.Distance(flare.TW_LightColor(), expected[index]) < 0.0001, "compensated_color_" + index);
				Check(flare.GetPackedColor() == packed && flare.TW_Intensity() == 7, "selection_and_native_lv_unchanged");
			}
			SCR_EntityHelper.DeleteEntityAndChildren(owner);
		}
	}

	protected void CheckEffect(ResourceName selected, ResourceName nativeResource)
	{
		Resource resource = Resource.Load(selected);
		Resource stock = Resource.Load(nativeResource);
		Check(resource && resource.IsValid() && stock && stock.IsValid(), "effect_resources");
		BaseContainer move = SCR_BaseContainerTools.FindComponentSource(resource, "FlareMoveComponent");
		BaseContainer stockMove = SCR_BaseContainerTools.FindComponentSource(stock, "FlareMoveComponent");
		foreach (string field : {"InitSpeed", "Mass", "TimeToLive", "AirDrag", "Diameter", "WindInfluenceMultiplier", "SideAirDragScale", "RotationSpeed", "ParentSpeedMultiplier", "DispersionMultiplier"})
			SameFloat(move, stockMove, field);
		ResourceName particle;
		ResourceName stockParticle;
		Check(move.Get("SmokeParticle", particle) && stockMove.Get("SmokeParticle", stockParticle) && particle == stockParticle, "same_native_particles");
		SameFloat(SCR_BaseContainerTools.FindComponentSource(resource, "TimerTriggerComponent"), SCR_BaseContainerTools.FindComponentSource(stock, "TimerTriggerComponent"), "TIMER");
		BaseContainer light = SCR_BaseContainerTools.FindComponentSource(resource, "TW_FlareEffectComponent");
		BaseContainer stockLight = SCR_BaseContainerTools.FindComponentSource(stock, "SCR_FlareEffectComponent");
		foreach (string lightField : {"m_fLV", "m_fDistanceAttenuation", "m_iLightLifetime"})
			SameFloat(light, stockLight, lightField);
		SameFloat(light.GetObjectArray("m_aLightData").Get(0), stockLight.GetObjectArray("m_aLightData").Get(0), "m_fRadius");
		IEntity first = GetGame().SpawnEntityPrefab(resource, m_World);
		IEntity second = GetGame().SpawnEntityPrefab(resource, m_World);
		Check(first && second, "effect_instances");
		if (!first || !second) return;
		TW_FlareEffectComponent red = TW_FlareEffectComponent.Cast(first.FindComponent(TW_FlareEffectComponent));
		TW_FlareEffectComponent blue = TW_FlareEffectComponent.Cast(second.FindComponent(TW_FlareEffectComponent));
		Check(red && blue, "runtime_color_component");
		if (!red || !blue) return;
		Check(!red.IsOn() && red.TW_LightCount() == 0, "no_white_light_before_color");
		Check(red.ConfigureColor(0xFF0000) && blue.ConfigureColor(0x0000FF), "independent_initial_colors");
		// LightEntity.CreateLight needs GetGame().GetWorld(), which is absent
		// in this editor-only context. The gameplay fixture checks real lights.
		Check(red.TW_Color() == "1 0 0" && blue.TW_Color() == "0 0 1", "independent_runtime_color_instances");
		vector unchanged;
		light.GetObjectArray("m_aLightData").Get(0).Get("m_vLightColor", unchanged);
		Check(unchanged == "1 1 1", "shared_prefab_light_data_unchanged");
		Check(!red.ConfigureColor(0x00FF00), "deployed_color_immutable");
		SCR_EntityHelper.DeleteEntityAndChildren(first);
		SCR_EntityHelper.DeleteEntityAndChildren(second);
	}

	protected void CheckPicker(ResourceName prefab, ResourceName ammo, ResourceName nativeAmmo)
	{
		Resource rocket = Resource.Load(ammo);
		Resource nativeRocket = Resource.Load(nativeAmmo);
		BaseContainer timer = SCR_BaseContainerTools.FindComponentSource(rocket, "TimerTriggerComponent");
		BaseContainer nativeTimer = SCR_BaseContainerTools.FindComponentSource(nativeRocket, "TimerTriggerComponent");
		SameFloat(timer, nativeTimer, "TIMER");
		BaseContainer move = SCR_BaseContainerTools.FindComponentSource(rocket, "ShellMoveComponent");
		BaseContainer nativeMove = SCR_BaseContainerTools.FindComponentSource(nativeRocket, "ShellMoveComponent");
		foreach (string field : {"InitSpeed", "InitSpeedVariation", "Mass", "TimeToLive", "Diameter", "PenetrationDepth", "PenetrationDensity", "PenetrationSpeed"})
			SameFloat(move, nativeMove, field);
		BaseContainerList effects = timer.GetObjectArray("PROJECTILE_EFFECTS");
		for (int effectIndex = 0; effectIndex < effects.Count(); effectIndex++)
			PrintFormat("TW_FLARE_WB deployment_order index=%1 type=%2", effectIndex, effects.Get(effectIndex).GetClassName());
		Check(effects.Count() == 3 && effects.Get(0).GetClassName() == "TW_FlareColorBeginEffect"
			&& effects.Get(1).GetClassName() == "SubmunitionEffect" && effects.Get(2).GetClassName() == "TW_FlareColorEndEffect", "native_deployment_scoped_by_color_effects");
		string sound;
		string nativeSound;
		Check(effects.Get(1).Get("SoundEvent", sound) && nativeTimer.GetObjectArray("PROJECTILE_EFFECTS").Get(0).Get("SoundEvent", nativeSound) && sound == nativeSound, "native_deployment_sound");
		IEntity owner = GetGame().SpawnEntityPrefab(Resource.Load(prefab), m_World);
		Check(owner != null, "handheld_weapon_loads");
		if (!owner) return;
		TW_ColorSelectableFlareComponent selection = TW_ColorSelectableFlareComponent.Cast(owner.FindComponent(TW_ColorSelectableWeaponComponent));
		Check(selection && selection.GetPackedColor() == 0xFF0000 && !selection.IsColorLocked(), "handheld_starts_red_unfired");
		if (!selection) return;
		Check(selection.ApplyRememberedColor(0, 0, 30) && selection.GetPackedColor() == 255, "shared_picker_blue");
		Check(!selection.ApplyRememberedColor(31, 0, 0), "invalid_color_rejected");
		Check(!selection.ApplyPlayerColorRequest(0, 30, 0, 0), "invalid_player_rejected");
		IEntity round = GetGame().SpawnEntityPrefab(Resource.Load(ammo), m_World);
		Check(round && selection.CommitShot(round), "handheld_snapshot_to_rocket");
		if (round)
		{
			TW_FlareProjectileColorComponent color = TW_FlareProjectileColorComponent.Cast(round.FindComponent(TW_FlareProjectileColorComponent));
			Check(color && color.GetPackedColor() == 255, "shot_keeps_selected_color");
			Check(!selection.ApplyRememberedColor(30, 0, 0) && !selection.CommitShot(round), "used_handheld_locked");
			SCR_EntityHelper.DeleteEntityAndChildren(round);
		}
		SCR_EntityHelper.DeleteEntityAndChildren(owner);
	}

	protected void CheckSmokePicker(ResourceName prefab)
	{
		IEntity owner = GetGame().SpawnEntityPrefab(Resource.Load(prefab), m_World);
		Check(owner != null, "existing_smoke_grenade_loads");
		if (!owner) return;
		TW_ColorSelectableSmokeGrenadeComponent selection = TW_ColorSelectableSmokeGrenadeComponent.Cast(owner.FindComponent(TW_ColorSelectableWeaponComponent));
		TW_ChromaticSmokeEmitterComponent smoke = TW_ChromaticSmokeEmitterComponent.Cast(owner.FindComponent(TW_ChromaticSmokeEmitterComponent));
		Check(selection && smoke && selection.GetPackedColor() == 0xFF0000, "existing_smoke_default");
		Check(selection.ApplyRememberedColor(0, 30, 0) && smoke.GetRequestedRGB01() == "0 1 0", "existing_smoke_picker_color");
		Check(!selection.HasSmokeStarted() && !smoke.IsEmissionRequested(), "smoke_still_waits_for_native_trigger");
		SCR_EntityHelper.DeleteEntityAndChildren(owner);
	}

	protected void CheckDrop()
	{
		IEntity owner = GetGame().SpawnEntityPrefab(Resource.Load(TW_MortarFlareDropComponent.PREFAB), m_World);
		Check(owner != null, "scriptable_prefab");
		if (!owner) return;
		TW_MortarFlareDropComponent drop = TW_MortarFlareDropComponent.Cast(owner.FindComponent(TW_MortarFlareDropComponent));
		Check(drop && !drop.HasFired() && !owner.GetChildren(), "drop_idle_until_fire");
		Check(!owner.FindComponent(SCR_EditableEntityComponent), "no_gm_registration");
		SCR_EffectsModule config = drop.GetEffectsModuleConfig();
		Check(config.GetLocalSpawnOffset() == "0 75 0" && config.GetType() == EEffectsModuleType.PROJECTILE, "native_flare_event_configuration");
		Check(!drop.CanPause() && !drop.CanLoop(), "one_shot_native_controls");
		SCR_EntityHelper.DeleteEntityAndChildren(owner);
	}

	protected void SameFloat(BaseContainer actual, BaseContainer expected, string field)
	{
		float value;
		float nativeValue;
		Check(actual && expected && actual.Get(field, value) && expected.Get(field, nativeValue) && Math.AbsFloat(value - nativeValue) < 0.00001, "native_" + field);
	}

	protected void Check(bool condition, string label)
	{
		if (condition) Print("TW_FLARE_WB pass " + label);
		else { m_Failed = true; Print("TW_FLARE_WB FAIL " + label, LogLevel.ERROR); }
	}

	protected void Finish()
	{
		if (m_Failed) { Print("TW_FLARE_WB result=fail", LogLevel.ERROR); Workbench.Exit(1); }
		else { Print("TW_FLARE_WB result=pass"); Workbench.Exit(0); }
	}
}
