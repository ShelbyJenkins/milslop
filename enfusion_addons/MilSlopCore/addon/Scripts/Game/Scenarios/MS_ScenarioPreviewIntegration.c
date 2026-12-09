// Reuse preview's idle host, spawning and camera path for base-world play.
modded class MS_ScenarioHostComponent
{
	protected ref MS_ScenarioWorkbenchPreview m_WorkbenchPreview;

	override void OnGameModeStart()
	{
		if (!MS_WorldRootEntity.IsGameplaySuppressed())
		{
			super.OnGameModeStart();
			return;
		}
		if (MS_WorldRootEntity.IsBaseWorldOnlyRequested() && !m_bIsProxy)
		{
			string reason;
			if (!MS_ScenarioContentOriginals.Retire(GetOwner().GetWorld(), m_aRetiredContentArenaIds,
				m_aRetiredContentWarmupIds, reason))
			{
				RejectHostConfiguration(reason);
				return;
			}
			Replication.BumpMe();
		}
		MS_OnRetiredArenaContent();
		m_WorkbenchPreview = new MS_ScenarioWorkbenchPreview();
		m_WorkbenchPreview.Start(GetOwner());
	}

	override void OnGameEnd()
	{
		StopWorkbenchPreview();
		super.OnGameEnd();
	}

	override void OnDelete(IEntity owner)
	{
		StopWorkbenchPreview();
		super.OnDelete(owner);
	}

	protected void StopWorkbenchPreview()
	{
		if (m_WorkbenchPreview)
			m_WorkbenchPreview.Stop();
		m_WorkbenchPreview = null;
	}
}

[BaseContainerProps(category: "Respawn")]
modded class MS_SpawnLogic
{
	override protected void DoSpawn_S(int playerId)
	{
		if (!MS_WorldRootEntity.IsGameplaySuppressed())
			super.DoSpawn_S(playerId);
	}
}

modded class MS_TransitionSplashComponent
{
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (MS_WorldRootEntity.IsGameplaySuppressed())
		{
			// A preview has no character or match phase for the splash to await.
			Stop();
			return;
		}
		super.EOnFrame(owner, timeSlice);
	}
}

modded class SCR_ContentBrowserEditorComponent
{
	override void EOnEditorInit()
	{
		super.EOnEditorInit();
		if (!MS_WorldRootEntity.IsBaseWorldOnlyRequested())
			return;

		SCR_EditorContentBrowserSaveStateData state = GetContentBrowserTabState(0);
		if (!state)
			return;
		// A saved search can restrict results while the filter panel shows none.
		array<EEditableEntityLabel> labels = {};
		state.SetLabels(labels, true);
		state.SetSearchString(string.Empty);
		SetBrowserState(0);
	}
}

#ifdef WORKBENCH
// Stopping Workbench Play can delete individual faction delegates before the
// native editor teardown. Mirror that cleanup with a null guard in every mode.
modded class SCR_HighlightedEditorComponent
{
	override void EOnEditorCloseServer()
	{
		if (m_DelegateFactionManager)
		{
			map<Faction, SCR_EditableFactionComponent> delegates = new map<Faction, SCR_EditableFactionComponent>();
			m_DelegateFactionManager.GetFactionDelegates(delegates);
			foreach (Faction faction, SCR_EditableFactionComponent delegate : delegates)
			{
				if (!delegate)
					continue;
				delegate.GetOnSpawnPointCountChanged().Remove(OnFactionSpawnPointsUpdated);
				delegate.GetOnTaskCountChanged().Remove(OnFactionTasksUpdated);
			}
		}
		m_HighlightedEntities.Clear();
	}
}

// Native chromatic aberration normally installs its material on character
// possession and suspends it in Game Master. Preview has no character.
modded class SCR_RegenerationScreenEffect
{
	static void MS_EnablePreviewCameraEffect(BaseWorld world, int cameraId, bool bindMaterial)
	{
		if (bindMaterial)
			world.SetCameraPostProcessEffect(cameraId, CHROM_ABER_PRIORITY,
				PostProcessEffectType.ChromAber, CHROMATIC_ABERIATION_EMAT);
		s_bEnabled = true;
		RV_ApplyComposedChromAberPower();
	}
}

modded class RV_RuleChromaticAberrationComponent
{
	protected int m_iMS_PreviewEffectCamera = -1;

	override protected void ApplyEffects(float power)
	{
		super.ApplyEffects(power);
		if (!MS_WorldRootEntity.IsWorkbenchPreviewRequested() || !m_Owner)
			return;
		BaseWorld world = m_Owner.GetWorld();
		if (!world || world.GetCurrentCameraId() < 0)
			return;
		int cameraId = world.GetCurrentCameraId();
		SCR_RegenerationScreenEffect.MS_EnablePreviewCameraEffect(world, cameraId,
			m_iMS_PreviewEffectCamera != cameraId);
		m_iMS_PreviewEffectCamera = cameraId;
	}
}

// Only local visual consumers receive a camera subject. Authority membership,
// damage, vehicle rules and the normal player's subject remain untouched.
modded class RV_ZoneMembershipComponent
{
	override protected RV_LocalBoundaryObservation BuildLocalObservation(float nowMs)
	{
		if (!MS_WorldRootEntity.IsWorkbenchPreviewRequested())
			return super.BuildLocalObservation(nowMs);

		RV_LocalBoundaryObservation observation = new RV_LocalBoundaryObservation();
		CameraManager cameras = GetGame().GetCameraManager();
		IEntity camera;
		if (cameras)
			camera = cameras.CurrentCamera();
		RV_BoundaryQuery query;
		RV_BoundaryPositionSample sample = new RV_BoundaryPositionSample();
		if (!camera || !AcquireBoundaryQuery(query)
			|| !query.SamplePositionInto(camera.GetOrigin(), sample))
		{
			observation.ConfigureUnavailable(RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE, m_iSnapshotSerial);
			return observation;
		}
		RV_ZoneMembershipMetrics.IncrementLocalSubjectResolutions();
		RV_ZoneMembershipMetrics.IncrementPlayerSamples();
		ECharacterLifeState lifeState;
		observation.ConfigureIdentity(-1, null, camera, lifeState, false);
		observation.ConfigureReady(sample, query.GetSnapshotSerial());
		return observation;
	}
}
#endif
