[ComponentEditorProps(category: "TastyWax/Testing")]
class TW_FlareServerValidationComponentClass : TW_ServerValidationComponentClass {}

class TW_FlareServerValidationComponent : TW_ServerValidationComponent
{
	protected static const float CUSTOM_DEPLOY_HEIGHT = 90;
	protected TW_MortarFlareDropComponent m_Drop;
	protected EntityID m_DropId;
	protected vector m_Target;
	protected ref array<EntityID> m_FlareIds = {};
	protected ref array<IEntity> m_SmokeGrenades = {};
	protected IEntity m_Cancelled;

	override string GetLabel() { return "TW_FLARE"; }

	override protected void Begin()
	{
		Check(System.IsConsoleApp(), "dedicated_server");
		BaseWorld world = GetOwner().GetWorld();
		m_Target = "128 0 128";
		float terrainY = SCR_TerrainHelper.GetTerrainY(m_Target, world);
		Check(Math.AbsFloat(terrainY - world.GetSurfaceY(128, 128)) < 1, "terrain_height_query");
		// Lift the target to prove the module adds its offset to the supplied
		// world position instead of treating it as an absolute elevation.
		m_Target[1] = terrainY + 25;
		m_Drop = TW_MortarFlareDropComponent.Drop(m_Target, 255, 0, 0, CUSTOM_DEPLOY_HEIGHT);
		Check(m_Drop && m_Drop.HasFired(), "drop_helper");
		if (!m_Drop) { Finish(); return; }
		vector spawnOffset = m_Drop.GetEffectsModuleConfig().GetLocalSpawnOffset();
		Check(Math.AbsFloat(spawnOffset[1] - CUSTOM_DEPLOY_HEIGHT) < 0.001, "custom_deploy_offset_applied");
		m_DropId = m_Drop.GetOwner().GetID();
		Check(!m_Drop.Fire(0, 0, 255), "cannot_refire_or_recolor_drop");
		Check(!m_Drop.GetOwner().GetChildren(), "native_one_second_start_delay");
		TW_MortarFlareDropComponent cancelled = TW_MortarFlareDropComponent.Drop("200 1 128", -10, 64, 999);
		Check(cancelled != null, "cancelled_drop_created");
		if (cancelled) m_Cancelled = cancelled.GetOwner();
		GetGame().GetCallqueue().CallLater(CancelBeforeLaunch, 100, false);
		TriggerSmoke("{C643000000000003}Prefabs/Weapons/TW_Smoke_M18_ColorSelectable.et");
		TriggerSmoke("{C643000000000004}Prefabs/Weapons/TW_Smoke_RDG2_ColorSelectable.et");
		LaunchRound("{C643000000000035}Prefabs/Weapons/Parts/TW_Ammo_Flare_M127A1.et", "150 10 128", 0x0000FF);
		LaunchRound("{C643000000000036}Prefabs/Weapons/Parts/TW_Ammo_Flare_RSP30.et", "170 10 128", 0x00FF00);
		GetGame().GetCallqueue().CallLater(CheckDeploymentHeight, 1500, false);
		GetGame().GetCallqueue().CallLater(CheckDeployment, 4000, false);
		GetGame().GetCallqueue().CallLater(CheckCleanup, 66000, false);
	}

	protected void CheckDeploymentHeight()
	{
		IEntity flare = m_Drop.GetFlare();
		Check(flare != null, "custom_height_flare_deployed");
		if (!flare) return;
		float expectedY = m_Target[1] + CUSTOM_DEPLOY_HEIGHT;
		float actualY = flare.GetOrigin()[1];
		Check(actualY >= expectedY - 8 && actualY <= expectedY + 2, "custom_height_above_target");
	}

	protected void CancelBeforeLaunch()
	{
		if (m_Cancelled) RplComponent.DeleteRplEntity(m_Cancelled, false);
	}

	protected void TriggerSmoke(ResourceName prefab)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = "110 2 128";
		IEntity grenade = GetGame().SpawnEntityPrefab(Resource.Load(prefab), GetOwner().GetWorld(), params);
		Check(grenade != null, "existing_smoke_spawned");
		if (!grenade) return;
		m_SmokeGrenades.Insert(grenade);
		TW_ColorSelectableSmokeGrenadeComponent picker = TW_ColorSelectableSmokeGrenadeComponent.Cast(grenade.FindComponent(TW_ColorSelectableSmokeGrenadeComponent));
		Check(picker.ApplyRememberedColor(0, 30, 30), "existing_smoke_cyan_selected");
		TimerTriggerComponent timer = TimerTriggerComponent.Cast(grenade.FindComponent(TimerTriggerComponent));
		timer.OnUserTrigger(grenade);
	}

	protected void LaunchRound(ResourceName resourceName, vector position, int color)
	{
		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		Math3D.MatrixIdentity4(params.Transform);
		params.Transform[3] = position;
		IEntity round = GetGame().SpawnEntityPrefab(Resource.Load(resourceName), GetOwner().GetWorld(), params);
		Check(round != null, "handheld_round_spawned");
		if (!round) return;
		TW_FlareProjectileColorComponent selected = TW_FlareProjectileColorComponent.Cast(round.FindComponent(TW_FlareProjectileColorComponent));
		Check(selected && selected.ConfigureColor(color), "rocket_color_before_launch");
		Check(!selected.ConfigureColor(0xFFFFFF), "rocket_color_locked");
		ProjectileMoveComponent move = ProjectileMoveComponent.Cast(round.FindComponent(ProjectileMoveComponent));
		move.Launch(vector.Up, vector.Zero, 1, round, null, null, null, null);
	}

	protected void CheckDeployment()
	{
		Check(TW_FlareEffectComponent.TW_Instances.Count() == 3, "two_native_submunitions_and_one_drop");
		array<int> colors = {};
		foreach (IEntity owner : TW_FlareEffectComponent.TW_Instances)
		{
			if (!owner) { Check(false, "flare_alive"); continue; }
			m_FlareIds.Insert(owner.GetID());
			TW_FlareEffectComponent flare = TW_FlareEffectComponent.Cast(owner.FindComponent(TW_FlareEffectComponent));
			colors.Insert(flare.GetPackedColor());
			PrintFormat("TW_FLARE deployed color=%1 position=%2", flare.GetPackedColor(), owner.GetOrigin());
			Check(!flare.ConfigureColor(0xFFFFFF), "deployed_color_locked");
			Check(flare.IsOn() && flare.TW_LightCount() == 1, "native_light_created");
			for (int i = 0; i < 40; i++) flare.EOnFixedFrame(owner, 0.05);
			Check(flare.TW_Intensity() >= 5.949 && flare.TW_Intensity() <= 8.051, "native_flicker_intensity_bounds");
			int packed = flare.GetPackedColor();
			int red = (packed >> 16) & 255;
			int green = (packed >> 8) & 255;
			int blue = packed & 255;
			vector expected = Vector(red / 255.0, green / 255.0, blue / 255.0);
			Check(flare.TW_Color() == expected, "color_retained_through_native_flicker");
			float expectedBoost = 3;
			if (packed == 0x00FF00) expectedBoost = 1.39821;
			Check(vector.Distance(flare.TW_LightColor(), expected * expectedBoost) < 0.0001, "brightness_boost_retained_through_native_flicker");
		}
		int pendingColor;
		Check(!TW_FlareDeploymentColor.TryGetColor(pendingColor), "deployment_color_context_cleared");
		Check(colors.Contains(0xFF0000) && colors.Contains(0x0000FF) && colors.Contains(0x00FF00), "independent_colors_survive_native_deployment");
		foreach (IEntity grenade : m_SmokeGrenades)
		{
			TW_ColorSelectableSmokeGrenadeComponent picker = TW_ColorSelectableSmokeGrenadeComponent.Cast(grenade.FindComponent(TW_ColorSelectableSmokeGrenadeComponent));
			TW_ChromaticSmokeEmitterComponent smoke = TW_ChromaticSmokeEmitterComponent.Cast(grenade.FindComponent(TW_ChromaticSmokeEmitterComponent));
			Check(picker.HasSmokeStarted() && smoke.IsEmissionRequested() && smoke.GetRequestedRGB01() == "0 1 1", "existing_smoke_native_trigger_uses_selected_color");
			Check(!picker.ApplyRememberedColor(30, 0, 0), "existing_smoke_locks_after_trigger");
			RplComponent.DeleteRplEntity(grenade, false);
		}
		if (m_Failed) Finish();
	}

	protected void CheckCleanup()
	{
		foreach (EntityID id : m_FlareIds)
			Check(!GetOwner().GetWorld().FindEntityByID(id), "native_flare_cleanup");
		Check(!GetOwner().GetWorld().FindEntityByID(m_DropId), "native_drop_cleanup");
		Finish();
	}

	override protected void RemoveCallbacks()
	{
		GetGame().GetCallqueue().Remove(CancelBeforeLaunch);
		GetGame().GetCallqueue().Remove(CheckDeploymentHeight);
		GetGame().GetCallqueue().Remove(CheckDeployment);
		GetGame().GetCallqueue().Remove(CheckCleanup);
	}

	override protected void Cleanup()
	{
		if (m_Drop) RplComponent.DeleteRplEntity(m_Drop.GetOwner(), false);
		if (m_Cancelled) RplComponent.DeleteRplEntity(m_Cancelled, false);
		foreach (IEntity grenade : m_SmokeGrenades)
			if (grenade) RplComponent.DeleteRplEntity(grenade, false);
		foreach (IEntity flare : TW_FlareEffectComponent.TW_Instances)
			if (flare) RplComponent.DeleteRplEntity(flare, false);
		TW_FlareEffectComponent.TW_Instances.Clear();
	}
}
